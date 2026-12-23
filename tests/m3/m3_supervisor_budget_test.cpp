#include "support/m3_support.hpp"
#include "support/test.hpp"

#include <mira/model_budget.hpp>
#include <mira/model_provider.hpp>
#include <mira/model_supervisor.hpp>

#include <limits>
#include <string>

namespace {

using namespace mira;

int retry_table_covers_request_stages() {
    ProviderSupervisor supervisor;
    ProviderCircuit circuit;
    RetryBudget budget;
    budget.max_attempts = 3;

    const auto transport_failure = [](bool retryable) {
        Error error = make_model_error(ModelDomainCode::TransportFailed, "socket", retryable);
        return error;
    };
    const auto rate_limited = [] {
        Error error = make_model_error(ModelDomainCode::RateLimited, "429", true);
        return error;
    };
    const auto ambiguous = [] {
        Error error = make_model_error(ModelDomainCode::AmbiguousCompletion, "dropped", false);
        return error;
    };

    // Pre-write retryable failures are safe to resend immediately.
    auto prewrite = supervisor.evaluate(transport_failure(true), RequestStage::PreWriteFailure,
                                        budget, circuit);
    MIRA_CHECK(prewrite.action == RetryAction::RetryNow);

    // Pre-write non-retryable failures stop.
    auto fatal = supervisor.evaluate(transport_failure(false), RequestStage::PreWriteFailure,
                                     budget, circuit);
    MIRA_CHECK(fatal.action == RetryAction::GiveUp);

    // Post-write transport failures are ambiguous; no blind resend.
    auto postwrite = supervisor.evaluate(transport_failure(true), RequestStage::AwaitingResponse,
                                         budget, circuit);
    MIRA_CHECK(postwrite.action == RetryAction::GiveUp);

    // Explicitly ambiguous completions stop even with retries left.
    auto ambiguous_decision =
        supervisor.evaluate(ambiguous(), RequestStage::StreamBroken, budget, circuit);
    MIRA_CHECK(ambiguous_decision.action == RetryAction::GiveUp);

    // A 429 or 503 proves the server received a request, not that it was unsent.
    for (const auto &error :
         {rate_limited(), make_model_error(ModelDomainCode::ProviderOverloaded, "busy", true)})
        MIRA_CHECK(
            supervisor.evaluate(error, RequestStage::AwaitingResponse, budget, circuit).action ==
            RetryAction::GiveUp);
    RetryBudget exhausted;
    exhausted.attempts_used = exhausted.max_attempts;
    MIRA_CHECK(
        supervisor
            .evaluate(transport_failure(true), RequestStage::PreWriteFailure, exhausted, circuit)
            .action == RetryAction::GiveUp);

    // Open circuits reject everything.
    ProviderCircuit open;
    for (int index = 0; index < 3; ++index) {
        open.record_failure();
    }
    MIRA_CHECK(open.state() == CircuitState::OpenCircuit);
    MIRA_CHECK(!open.admits_requests());
    auto blocked = supervisor.evaluate(rate_limited(), RequestStage::PreWriteFailure, budget, open);
    MIRA_CHECK(blocked.action == RetryAction::GiveUp);
    return 0;
}

int deadline_failures_follow_the_stage_table() {
    ProviderSupervisor supervisor;
    ProviderCircuit circuit;
    RetryBudget budget;
    budget.max_attempts = 3;

    const auto deadline_failure = [](bool retryable) {
        Error error = make_model_error(ModelDomainCode::ModelDeadlineExceeded,
                                       "network stage deadline", retryable);
        return error;
    };

    // Pre-write deadline stalls (DNS/connect/TLS) are transient: the
    // retryable hint admits an immediate resend because no bytes left.
    auto prewrite =
        supervisor.evaluate(deadline_failure(true), RequestStage::PreWriteFailure, budget, circuit);
    MIRA_CHECK(prewrite.action == RetryAction::RetryNow);

    // Post-write stages stay conservative: request bytes already left the
    // process, so the retryable deadline hint alone must not trigger a
    // resend that could double-bill the request.
    for (const auto stage :
         {RequestStage::PartialWrite, RequestStage::AwaitingResponse, RequestStage::StreamBroken}) {
        const auto decision = supervisor.evaluate(deadline_failure(true), stage, budget, circuit);
        MIRA_CHECK(decision.action == RetryAction::GiveUp);
        MIRA_CHECK(decision.reason.find("request bytes left") != std::string::npos);
    }

    // Whole-operation and total-budget deadlines are not marked retryable
    // and are never admitted, not even before the write.
    const auto fatal = supervisor.evaluate(deadline_failure(false), RequestStage::PreWriteFailure,
                                           budget, circuit);
    MIRA_CHECK(fatal.action == RetryAction::GiveUp);
    MIRA_CHECK(fatal.reason.find("not marked retryable") != std::string::npos);
    return 0;
}

int circuit_state_machine() {
    CircuitConfig config;
    config.consecutive_failures_to_open = 2;
    ProviderCircuit circuit(config);
    MIRA_CHECK(circuit.state() == CircuitState::Unknown);
    MIRA_CHECK(circuit.admits_requests());

    circuit.record_failure();
    MIRA_CHECK(circuit.state() == CircuitState::Degraded);
    circuit.record_failure();
    MIRA_CHECK(circuit.state() == CircuitState::OpenCircuit);
    MIRA_CHECK(!circuit.admits_requests());

    config.consecutive_successes_to_close = 2;
    ProviderCircuit probing(config);
    const auto t = ProviderCircuit::Clock::time_point{};
    const auto stale = probing.begin_request(t);
    MIRA_CHECK(stale);
    probing.record_failure(t);
    probing.record_failure(t);
    MIRA_CHECK(!probing.begin_request(t + config.cooldown - std::chrono::milliseconds{1}));
    const auto failed = probing.begin_request(t + config.cooldown);
    MIRA_CHECK(failed && probing.state() == CircuitState::Probing);
    probing.finish_request(*stale, true);
    MIRA_CHECK(!probing.begin_request(t + config.cooldown));
    probing.finish_request(*failed, false, t + config.cooldown);
    MIRA_CHECK(!probing.begin_request(t + config.cooldown));
    const auto resumed = t + 2 * config.cooldown;
    const auto cancelled = probing.begin_request(resumed);
    MIRA_CHECK(cancelled);
    probing.finish_request(*cancelled, std::nullopt);
    const auto first = probing.begin_request(resumed);
    MIRA_CHECK(first);
    probing.finish_request(*first, true);
    MIRA_CHECK(probing.state() == CircuitState::Probing);
    const auto second = probing.begin_request(resumed);
    MIRA_CHECK(second);
    probing.finish_request(*first, false);
    MIRA_CHECK(!probing.begin_request(resumed));
    probing.finish_request(*second, true);
    MIRA_CHECK(probing.state() == CircuitState::Healthy);
    MIRA_CHECK(circuit_state_name(CircuitState::OpenCircuit) == "OpenCircuit");
    const auto failure = make_model_error(ModelDomainCode::TransportFailed, "connect", true);
    TransportTrace trace;
    MIRA_CHECK(classify_provider_stage(trace, failure) == RequestStage::AwaitingResponse);
    trace.confirmed_unwritten = true;
    MIRA_CHECK(classify_provider_stage(trace, failure) == RequestStage::PreWriteFailure);
    trace.write_started = true;
    MIRA_CHECK(classify_provider_stage(trace, failure) == RequestStage::PartialWrite);
    trace.write_completed = true;
    MIRA_CHECK(classify_provider_stage(trace, failure) == RequestStage::AwaitingResponse);
    trace.body_interrupted = true;
    MIRA_CHECK(classify_provider_stage(trace, failure) == RequestStage::StreamBroken);
    return 0;
}

[[nodiscard]] ModelUsage usage(std::optional<std::uint64_t> in, std::optional<std::uint64_t> out,
                               std::optional<std::uint64_t> cached, UsageQuality quality) {
    ModelUsage result;
    result.input_tokens = in;
    result.output_tokens = out;
    result.cached_input_tokens = cached;
    result.quality = quality;
    return result;
}

int budget_reservation_and_reconciliation() {
    const auto task = TaskId::generate();
    ModelBudget budget;
    budget.max_input_tokens = 1'000;
    budget.max_output_tokens = 200;
    budget.max_requests = 3;
    budget.max_total_cost_micros = 5'000;

    PriceTable prices;
    PriceEntry entry;
    entry.model = "test-model";
    entry.currency = "USD";
    entry.input_micros_per_mtok = 1'000'000; // 1 unit per token.
    entry.output_micros_per_mtok = 2'000'000;
    entry.cached_input_micros_per_mtok = 100'000;
    prices.add(entry);

    BudgetLedger ledger(prices);
    BudgetEstimate estimate;
    estimate.priced = true;
    estimate.input_tokens = 300;
    estimate.output_tokens = 60;
    estimate.requests = 1;
    estimate.cost_micros = 500;
    auto reserved = ledger.reserve(task, budget, estimate);
    MIRA_CHECK(reserved.has_value());

    // Over-budget reservations fail closed (request count here).
    MIRA_CHECK(ledger.reserve(task, budget, estimate).has_value());
    MIRA_CHECK(ledger.reserve(task, budget, estimate).has_value());
    auto over = ledger.reserve(task, budget, estimate);
    MIRA_CHECK(!over.has_value());

    // Provider-reported usage reconciles and releases the reservation.
    auto settled =
        ledger.reconcile(task, reserved.value().request_id,
                         usage(300, 50, 100, UsageQuality::ProviderReported), "test-model");
    MIRA_CHECK(settled.has_value());
    MIRA_CHECK(settled.value().quality == ReconciliationQuality::Reconciled);
    // cost = 300*1 + 50*2 - 100*(1 - 0.1) = 300 + 100 - 90 = 310 micros.
    MIRA_CHECK(settled.value().reconciled_cost_micros == 310);
    MIRA_CHECK(ledger.spent_micros(task) == 310);

    MIRA_CHECK(ledger.reserved(task).cost_micros == 1000);
    MIRA_CHECK(ledger.reserved(task).output_tokens == 120);
    MIRA_CHECK(!ledger.reserve(task, budget, estimate)); // spent request still counts
    MIRA_CHECK(!ledger.reconcile(task, reserved.value().request_id, {}, "test-model"));
    MIRA_CHECK(!ledger.release(task, reserved.value().request_id));
    // Missing usage keeps the reservation and flags an audit.
    const auto task2 = TaskId::generate();
    auto id2 = ledger.reserve(task2, budget, estimate).value().request_id;
    auto missing = ledger.reconcile(
        task2, id2, usage(std::nullopt, std::nullopt, std::nullopt, UsageQuality::Missing),
        "test-model");
    MIRA_CHECK(missing.value().quality == ReconciliationQuality::MissingUsage);
    MIRA_CHECK(missing.value().reserved_remainder);

    auto second = ledger.reserve(task2, budget, estimate);
    MIRA_CHECK(second && ledger.release(task2, second.value().request_id));
    MIRA_CHECK(ledger.reserved(task2).requests == 1);
    MIRA_CHECK(ledger.reserved(task2).cost_micros == 500);

    MIRA_CHECK(!ledger.release(task2, second.value().request_id));
    MIRA_CHECK(!ledger.release(task2, id2));
    auto overrun = ledger.reserve(task2, budget, estimate);
    MIRA_CHECK(overrun && ledger.reconcile(task2, overrun.value().request_id,
                                           usage(450, 80, 0, UsageQuality::Exact), "test-model"));
    MIRA_CHECK(ledger.reserved(task2).input_tokens == 300 &&
               ledger.reserved(task2).cost_micros == 500);
    MIRA_CHECK(!ledger.reserve(task2, budget, estimate)); // 450 + 300 + 300 > 1000
    auto money = budget;
    money.max_input_tokens = 0;
    money.max_total_cost_micros = 1609;
    MIRA_CHECK(!ledger.reserve(task2, money, estimate)); // 610 + 500 + 500
    money.max_total_cost_micros = 1610;
    MIRA_CHECK(ledger.reserve(task2, money, estimate));
    // Partial usage stays partially reserved.
    const auto task3 = TaskId::generate();
    auto id3 = ledger.reserve(task3, budget, estimate).value().request_id;
    auto partial = ledger.reconcile(
        task3, id3, usage(std::nullopt, 20, std::nullopt, UsageQuality::Partial), "test-model");
    MIRA_CHECK(partial.value().quality == ReconciliationQuality::PartialUsage);

    MIRA_CHECK(ledger.reserved(task3).cost_micros == 460 && ledger.spent_micros(task3) == 40);
    // Unknown price: usage known, cost unknown; never a fake zero.
    const auto task4 = TaskId::generate();
    auto id4 = ledger.reserve(task4, budget, estimate).value().request_id;
    auto unknown_price = ledger.reconcile(
        task4, id4, usage(10, 5, std::nullopt, UsageQuality::ProviderReported), "mystery-model");
    MIRA_CHECK(unknown_price.value().quality == ReconciliationQuality::UnknownPrice);
    MIRA_CHECK(unknown_price.value().reconciled_cost_micros == 0);

    MIRA_CHECK(!ledger.reserve(task4, budget, estimate));
    // Inconsistent counters (cached > input) degrade to partial.
    const auto task5 = TaskId::generate();
    auto id5 = ledger.reserve(task5, budget, estimate).value().request_id;
    auto inconsistent = ledger.reconcile(
        task5, id5, usage(10, 5, 999, UsageQuality::ProviderReported), "test-model");
    MIRA_CHECK(inconsistent.value().quality == ReconciliationQuality::PartialUsage);

    // Subsets must not introduce a second rounding charge.
    PriceEntry fraction = entry;
    fraction.input_micros_per_mtok = fraction.output_micros_per_mtok = 200'000;
    fraction.reasoning_micros_per_mtok = 100'000;
    prices.add(fraction);
    BudgetLedger small(prices);
    auto split = usage(2, 2, 1, UsageQuality::Exact);
    split.reasoning_tokens = 1;
    auto id = small.reserve(task, budget, estimate).value().request_id;
    MIRA_CHECK(small.reconcile(task, id, split, "test-model").value().reconciled_cost_micros == 2);
    BudgetEstimate extreme;
    extreme.input_tokens = std::numeric_limits<std::uint64_t>::max();
    MIRA_CHECK(estimate_cost(entry, extreme) == extreme.input_tokens);
    extreme.output_tokens = extreme.input_tokens;
    MIRA_CHECK(estimate_cost(entry, extreme) == extreme.input_tokens);
    // Price lookup honours effective windows and versions.
    PriceEntry newer = entry;
    newer.version = 2;
    newer.input_micros_per_mtok = 4'000'000;
    newer.effective_from = std::chrono::system_clock::now() + std::chrono::hours(1);
    prices.add(newer);
    MIRA_CHECK(prices.lookup("test-model", "USD", std::chrono::system_clock::now())->version == 1);
    MIRA_CHECK(prices.lookup("test-model", "EUR", std::chrono::system_clock::now()) ==
               std::nullopt);
    return 0;
}

int token_estimates_are_conservative() {
    ModelRequest request;
    request.contract_version = SchemaVersion{1, 0};
    request.request_id = ModelRequestId::generate();
    request.operation_id = OperationId::generate();
    request.task_id = TaskId::generate();
    request.profile_id = ModelProfileId::generate();
    ModelInputItem system_item;
    system_item.role = ModelRole::System;
    TextPart text;
    text.text = std::string(300, 'a');
    system_item.content.emplace_back(std::move(text));
    request.input = {std::move(system_item)};
    request.data_policy.store = false;
    const auto tokens = estimate_input_tokens(request);
    MIRA_CHECK(tokens >= 100); // 300 bytes / 3 = 100, plus framing margin.
    return 0;
}

int request_scoped_budget_and_overflow() {
    BudgetLedger ledger(PriceTable{});
    const auto task = TaskId::generate();
    ModelBudget budget;
    budget.scope = ModelBudgetScope::Request;
    budget.max_requests = 1;
    budget.max_input_tokens = 100;
    budget.max_output_tokens = 20;
    budget.max_total_cost_micros = 100;
    BudgetEstimate estimate;
    estimate.priced = true;
    estimate.input_tokens = 100;
    estimate.output_tokens = 20;
    estimate.cost_micros = 100;
    ModelRequestId last;
    for (int count = 0; count < 300; ++count) {
        const auto reserved = ledger.reserve(task, budget, estimate);
        MIRA_CHECK(reserved && reserved.value().requests == 1);
        MIRA_CHECK(reserved.value().output_tokens == 20);
        last = reserved.value().request_id;
    }
    MIRA_CHECK(ledger.reserved(task).requests == 300);
    const auto before = ledger.reserved(task);
    for (const int field : {0, 1, 2, 3}) {
        auto invalid = estimate;
        if (field == 0)
            ++invalid.input_tokens;
        if (field == 1)
            ++invalid.output_tokens;
        if (field == 2)
            ++invalid.requests;
        if (field == 3)
            ++invalid.cost_micros;
        MIRA_CHECK(!ledger.reserve(task, budget, invalid));
    }
    MIRA_CHECK(ledger.reserved(task).requests == before.requests);
    // A failed request releases only its own reservation, not old unknown holds.
    MIRA_CHECK(ledger.release(task, last));
    MIRA_CHECK(ledger.reserved(task).requests == 299);
    budget.scope = ModelBudgetScope::Task;
    MIRA_CHECK(!ledger.reserve(task, budget, estimate));
    ledger.close(task);
    budget.scope = ModelBudgetScope::Request;
    MIRA_CHECK(!ledger.reserve(task, budget, estimate));

    BudgetLedger huge(PriceTable{});
    ModelBudget unlimited;
    BudgetEstimate large;
    large.input_tokens = std::numeric_limits<std::uint64_t>::max();
    const auto huge_task = TaskId::generate();
    MIRA_CHECK(huge.reserve(huge_task, unlimited, large));
    // Accounting saturates, but only an explicit quota may reject more work.
    MIRA_CHECK(huge.reserve(huge_task, unlimited, large));
    auto limited = unlimited;
    limited.max_input_tokens = large.input_tokens;
    MIRA_CHECK(!huge.reserve(huge_task, limited, large));
    unlimited.scope = ModelBudgetScope::Request;
    unlimited.max_requests = 1;
    unlimited.max_output_tokens = 1;
    MIRA_CHECK(huge.reserve(huge_task, unlimited, large));
    MIRA_CHECK(huge.reserved(huge_task).input_tokens == std::numeric_limits<std::uint64_t>::max());
    return 0;
}

} // namespace

int main() {
    if (const int status = request_scoped_budget_and_overflow(); status != 0)
        return status;
    if (const int status = retry_table_covers_request_stages(); status != 0) {
        return status;
    }
    if (const int status = deadline_failures_follow_the_stage_table(); status != 0) {
        return status;
    }
    if (const int status = circuit_state_machine(); status != 0) {
        return status;
    }
    if (const int status = budget_reservation_and_reconciliation(); status != 0) {
        return status;
    }
    if (const int status = token_estimates_are_conservative(); status != 0) {
        return status;
    }
    return 0;
}
