#include <mira/model_budget.hpp>

#include <algorithm>
#include <limits>
#include <string>
#include <utility>

namespace mira {
namespace {

[[nodiscard]] Error budget_error(std::string message) {
    Error error;
    error.code = ErrorCode::ResourceExhausted;
    error.domain = "mira.model";
    error.domain_code = static_cast<std::int32_t>(ModelDomainCode::ModelResourceExhausted);
    error.safe_message = std::move(message);
    return error;
}

using Count = std::uint64_t;
constexpr Count maximum = std::numeric_limits<Count>::max();
Count add(Count a, Count b) { return b > maximum - a ? maximum : a + b; }
Count multiply(Count a, Count b) { return a && b > maximum / a ? maximum : a * b; }

// Split both factors before multiplying. Round once per input/output group,
// even when the provider reports cached or reasoning tokens separately.
Count price_tokens(Count tokens, Count rate, Count subset = 0, Count subset_rate = 0) {
    constexpr Count unit = 1'000'000;
    Count remainder = 0;
    auto charge = [&](Count n, Count r) {
        remainder += (n % unit) * (r % unit);
        return add(multiply(n / unit, r), multiply(n % unit, r / unit));
    };
    const auto regular = charge(tokens - subset, rate);
    const auto special = charge(subset, subset_rate);
    return add(add(regular, special), (remainder + unit - 1) / unit);
}
void accumulate(BudgetReservation &sum, const BudgetReservation &value) {
    sum.input_tokens = add(sum.input_tokens, value.input_tokens);
    sum.output_tokens = add(sum.output_tokens, value.output_tokens);
    sum.requests = add(sum.requests, value.requests);
    sum.cost_micros = add(sum.cost_micros, value.cost_micros);
}
} // namespace

std::uint64_t estimate_cost(const PriceEntry &price, const BudgetEstimate &estimate) {
    return add(price_tokens(estimate.input_tokens, std::max(price.input_micros_per_mtok,
                                                            price.cached_input_micros_per_mtok)),
               price_tokens(estimate.output_tokens, std::max(price.output_micros_per_mtok,
                                                             price.reasoning_micros_per_mtok)));
}

void PriceTable::add(PriceEntry entry) {
    entries_.push_back(std::move(entry));
    ++version_;
}

std::optional<PriceEntry> PriceTable::lookup(const std::string &model, const std::string &currency,
                                             std::chrono::system_clock::time_point at) const {
    std::optional<PriceEntry> best;
    for (const auto &entry : entries_) {
        if (entry.model != model || entry.currency != currency || entry.effective_from > at) {
            continue;
        }
        if (!best.has_value() || entry.effective_from >= best->effective_from) {
            best = entry;
        }
    }
    return best;
}

std::uint64_t estimate_input_tokens(const ModelRequest &request) {
    std::uint64_t total = 0;
    for (const auto &item : request.input) {
        for (const auto &part : item.content) {
            if (const auto *text = std::get_if<TextPart>(&part)) {
                // Conservative upper bound: bytes / 3 (UTF-8 multi-byte text
                // dominates; framing overhead is absorbed by the margin).
                total += static_cast<std::uint64_t>(text->text.size() / 3) + 1;
            } else if (const auto *image = std::get_if<ImagePart>(&part)) {
                // Provisional vision estimate until a provider-verified count
                // exists: 1600 tokens per image, consistent with low-detail
                // tile accounting.
                static_cast<void>(image);
                total += 1'600;
            } else {
                total += 64;
            }
        }
    }
    for (const auto &tool : request.tools) {
        total +=
            static_cast<std::uint64_t>(to_json_string(tool.parameters_schema.root).size() / 3) + 32;
    }
    return total;
}

BudgetLedger::BudgetLedger(PriceTable prices) : prices_(std::move(prices)) {}

Result<BudgetReservation> BudgetLedger::reserve(const TaskId &task, const ModelBudget &budget,
                                                const BudgetEstimate &estimate) {
    auto &account = accounts_[task];
    if (account.closed) {
        return budget_error("task budget is closed");
    }
    if (budget.scope != ModelBudgetScope::Task && budget.scope != ModelBudgetScope::Request) {
        return budget_error("invalid budget scope");
    }
    if (budget.scope == ModelBudgetScope::Request &&
        (budget.max_requests != 1 || budget.max_output_tokens == 0 || estimate.requests != 1)) {
        return budget_error("request budget requires one infer and finite output tokens");
    }
    const auto currency = budget.currency.empty() ? "USD" : budget.currency;
    if ((!account.currency.empty() && account.currency != currency) ||
        (estimate.priced && estimate.currency != currency))
        return budget_error("currency differs from the task account");
    const bool cumulative = budget.scope == ModelBudgetScope::Task;
    if (budget.max_total_cost_micros &&
        (!estimate.priced ||
         (cumulative &&
          (account.unknown_price || std::ranges::any_of(account.active, [](const auto &pair) {
               return !pair.second.priced;
           })))))
        return budget_error("cannot enforce a cost limit without a price");
    // No quota: accounting still records holds, but admission need not scan them.
    const bool limited = budget.max_input_tokens || budget.max_output_tokens ||
                         budget.max_requests || budget.max_total_cost_micros;
    const auto held = cumulative && limited ? reserved(task) : BudgetReservation{};
    const auto spent = cumulative ? account.spent : BudgetReservation{};
    const auto fits = [](Count limit, Count used, Count pending, Count delta) {
        if (!limit)
            return true;
        return used <= limit && pending <= limit - used && delta <= limit - used - pending;
    };
    if (!fits(budget.max_input_tokens, spent.input_tokens, held.input_tokens,
              estimate.input_tokens) ||
        !fits(budget.max_output_tokens, spent.output_tokens, held.output_tokens,
              estimate.output_tokens) ||
        !fits(budget.max_requests, spent.requests, held.requests, estimate.requests) ||
        !fits(budget.max_total_cost_micros, spent.cost_micros, held.cost_micros,
              estimate.cost_micros))
        return budget_error("model reservation exceeds remaining budget");
    BudgetReservation delta{estimate.input_tokens, estimate.output_tokens,     estimate.requests,
                            estimate.cost_micros,  ModelRequestId::generate(), estimate.priced};
    account.currency = currency;
    account.active.emplace(delta.request_id, delta);
    return delta;
}

Result<BudgetSettlement> BudgetLedger::reconcile(const TaskId &task, ModelRequestId request,
                                                 const ModelUsage &usage,
                                                 const std::string &model) {
    const auto *entry = pending(task, request);
    if (!entry)
        return budget_error("model reservation is not active");
    auto &account = accounts_.at(task);
    const auto price = prices_.lookup(model, account.currency, std::chrono::system_clock::now());
    BudgetSettlement result;
    result.input_tokens = usage.input_tokens.value_or(0);
    result.output_tokens = usage.output_tokens.value_or(0);
    const auto cached = usage.cached_input_tokens.value_or(0);
    const auto reasoning = usage.reasoning_tokens.value_or(0);
    const bool invalid = cached > result.input_tokens || reasoning > result.output_tokens;
    const bool missing =
        usage.quality == UsageQuality::Missing || usage.quality == UsageQuality::Estimated;
    const bool partial = invalid || usage.quality == UsageQuality::Partial || !usage.input_tokens ||
                         !usage.output_tokens;
    if (missing)
        result.quality = ReconciliationQuality::MissingUsage;
    else if (!price)
        result.quality = ReconciliationQuality::UnknownPrice;
    else if (partial)
        result.quality = ReconciliationQuality::PartialUsage;
    result.reserved_remainder = result.quality != ReconciliationQuality::Reconciled;
    BudgetReservation paid;
    if (!missing && !invalid) {
        paid.requests = entry->requests;
        paid.input_tokens = result.input_tokens;
        paid.output_tokens = result.output_tokens;
        if (price) {
            const auto reasoning_rate = price->reasoning_micros_per_mtok
                                            ? price->reasoning_micros_per_mtok
                                            : price->output_micros_per_mtok;
            const auto input = price_tokens(paid.input_tokens, price->input_micros_per_mtok, cached,
                                            price->cached_input_micros_per_mtok);
            const auto output = price_tokens(paid.output_tokens, price->output_micros_per_mtok,
                                             reasoning, reasoning_rate);
            result.reconciled_cost_micros = paid.cost_micros = add(input, output);
        }
    }
    if (result.reserved_remainder) {
        // Only the unpaid portion of THIS estimate stays held. No subtraction
        // from saturated account totals, even for a usage overrun.
        const auto rest = [](Count estimate, Count known) {
            return estimate - std::min(estimate, known);
        };
        const bool hold_tokens = missing || partial;
        accumulate(account.unresolved,
                   {hold_tokens ? rest(entry->input_tokens, paid.input_tokens) : 0,
                    hold_tokens ? rest(entry->output_tokens, paid.output_tokens) : 0,
                    rest(entry->requests, paid.requests),
                    rest(entry->cost_micros, paid.cost_micros)});
        account.unknown_price |= !price || !entry->priced;
    }
    accumulate(account.spent, paid);
    account.active.erase(request);
    return result;
}

Result<void> BudgetLedger::release(const TaskId &task, ModelRequestId request) {
    const auto found = accounts_.find(task);
    if (found == accounts_.end() || !found->second.active.erase(request))
        return budget_error("model reservation is not active");
    return {};
}

const BudgetReservation *BudgetLedger::pending(const TaskId &task, ModelRequestId request) const {
    const auto account = accounts_.find(task);
    if (account == accounts_.end())
        return nullptr;
    const auto found = account->second.active.find(request);
    return found == account->second.active.end() ? nullptr : &found->second;
}

BudgetReservation BudgetLedger::reserved(const TaskId &task) const {
    const auto found = accounts_.find(task);
    if (found == accounts_.end())
        return {};
    auto held = found->second.unresolved;
    for (const auto &[id, amount] : found->second.active)
        accumulate(held, amount);
    return held;
}

std::uint64_t BudgetLedger::spent_micros(const TaskId &task) const {
    const auto found = accounts_.find(task);
    return found == accounts_.end() ? 0 : found->second.spent.cost_micros;
}

void BudgetLedger::close(const TaskId &task) { accounts_[task].closed = true; }
} // namespace mira
