#include "host_work.hpp"
#include <mira/conversation_loop.hpp>

#include <algorithm>
#include <charconv>

namespace mira::host {
namespace {
Error failure(ErrorCode code, const char *message) {
    Error error;
    error.code = code;
    error.domain = "mira.conversation.work";
    error.safe_message = message;
    return error;
}
// Project the gateway's actual reservation onto the original. This service
// has no price source: absent prices and actual charges must stay null.
std::string usage_record(const BudgetReservation &reservation, const Hash &source,
                         const char *status, const ModelUsage &usage = {},
                         const std::optional<std::string> &resolved = {}) {
    auto count = [](const std::optional<std::uint64_t> &value) {
        return value ? JsonValue(std::to_string(*value)) : JsonValue{};
    };
    return to_json_string(JsonValue::Object{
        {"request", reservation.request_id.to_string()},
        {"profile_digest", source.to_string()},
        {"resolved_digest",
         resolved ? JsonValue(digest_string(*resolved).to_string()) : JsonValue{}},
        {"status", status},
        {"reserved_input", count(reservation.input_tokens)},
        {"reserved_output", count(reservation.output_tokens)},
        {"reserved_requests", count(reservation.requests)},
        {"reserved_cost_micros", JsonValue{}},
        {"cost_micros", JsonValue{}},
        {"input", count(usage.input_tokens)},
        {"output", count(usage.output_tokens)},
        {"cached", count(usage.cached_input_tokens)},
        {"reasoning", count(usage.reasoning_tokens)},
        {"quality", static_cast<std::int64_t>(usage.quality)}});
}

// The loop assigns its own operation and the gateway assigns the wire request.
// Bind at that boundary, not to an earlier speculative ID. Even a loop fallback
// cannot issue a second call with this work's permission.
class Attempt final : public IModelProvider {
  public:
    Attempt(const ServiceConfig &config, SqliteIntake &store, const IntakeWork &item,
            const HostRoute &route, const BudgetLedger &ledger,
            std::shared_ptr<IModelProvider> provider)
        : config_(config), store_(store), item_(item), route_(route), ledger_(ledger),
          provider_(std::move(provider)) {}
    const ModelProfile &profile() const override { return provider_->profile(); }
    const TransportTrace &last_trace() const override { return trace_; }
    Result<ModelResponse> infer(const ModelRequest &request, const OperationContext &context,
                                const ProviderInferOptions &options) override {
        if (!operation.is_nil() || error || context.cancelled_or_expired(Timestamp::now()))
            return failure(ErrorCode::Cancelled, "model attempt not admitted");
        trace_.request_id = request.request_id;
        trace_.confirmed_unwritten = true;
        const auto *reservation = ledger_.pending(request.task_id, request.request_id);
        if (!reservation || reservation->priced)
            return failure(ErrorCode::InvalidState, "unexpected model reservation");
        const auto source = profile().profile_digest();
        usage = usage_record(*reservation, source, "pending");
        auto recorded =
            store_.transition(item_, TaskState::Reasoning, request.operation_id, {}, usage);
        if (!recorded) {
            if (recorded.error().code == ErrorCode::Cancelled)
                return recorded.error(); // already held before preparation
            error = recorded.error();
            return *error;
        }
        operation = request.operation_id;
        Offer offer{*this, request, context, source};
        auto response = provider_->accept(offer, context, options);
        if (!dispatched)
            return failure(ErrorCode::Cancelled, "model request not taken");
        if (response && response.value().operation_id == operation &&
            response.value().request_id == request.request_id &&
            response.value().profile_id == request.profile_id) {
            usage = usage_record(*reservation, source, "responded", response.value().usage,
                                 response.value().resolved_model);
            matched = true;
            complete = response.value().status == ModelCompletionStatus::Completed;
        } else if (response) {
            return failure(ErrorCode::ExecutionUncertain, "unmatched model response");
        } else {
            trace_ = provider_->last_trace();
            if (trace_.request_id == request.request_id &&
                classify_provider_stage(trace_, response.error()) ==
                    RequestStage::PreWriteFailure) {
                usage = usage_record(*reservation, source, "unsent");
                unsent = true;
            }
        }
        return response;
    }
    OperationId operation;
    bool dispatched = false;
    bool unsent = false;
    bool matched = false;
    bool complete = false;
    std::string usage;
    std::optional<Error> error;

  private:
    // The adapter receives no request until it takes responsibility. Even a
    // rejected take consumes this offer: no retry after a change of authority.
    class Offer final : public ModelOffer {
      public:
        Offer(Attempt &owner, const ModelRequest &request, const OperationContext &context,
              Hash source)
            : owner_(owner), request_(request), context_(context), source_(source) {}
        const ModelRequest *take() override {
            if (tried_)
                return nullptr;
            tried_ = true;
            if (context_.cancelled_or_expired(Timestamp::now()) ||
                !permitted(owner_.config_, owner_.route_, HostAccess::Infer) ||
                owner_.profile().profile_digest() != source_ ||
                context_.cancelled_or_expired(Timestamp::now()) ||
                !owner_.store_.take(request_.operation_id))
                return nullptr;
            owner_.dispatched = true;
            owner_.trace_.confirmed_unwritten = false;
            return &request_;
        }

      private:
        Attempt &owner_;
        const ModelRequest &request_;
        const OperationContext &context_;
        Hash source_;
        bool tried_ = false;
    };
    const ServiceConfig &config_;
    SqliteIntake &store_;
    const IntakeWork &item_;
    const HostRoute &route_;
    const BudgetLedger &ledger_;
    TransportTrace trace_;
    std::shared_ptr<IModelProvider> provider_;
};

// Rebuild only the original reservation. Do not estimate against today's model
// or create another budget entry for an attempt that already exists.
struct PendingAttempt {
    BudgetReservation reservation;
    Hash source;
};
std::optional<PendingAttempt> pending_attempt(const std::string &record) {
    auto parsed = parse_json(record);
    if (!parsed)
        return {};
    auto field = [&](const char *key) -> std::string_view {
        const auto *value = parsed.value().find(key);
        return value && value->as_string() ? std::string_view(*value->as_string())
                                           : std::string_view{};
    };
    auto count = [&](const char *key, std::uint64_t &out) {
        const auto text = field(key);
        if (text.empty())
            return false;
        const auto end = text.data() + text.size();
        const auto result = std::from_chars(text.data(), end, out);
        return result.ec == std::errc{} && result.ptr == end;
    };
    BudgetReservation reservation;
    const auto request = ModelRequestId::parse(field("request"));
    const auto source = digest_from_hex(field("profile_digest"));
    if (!request || request->is_nil() || !source ||
        !count("reserved_input", reservation.input_tokens) ||
        !count("reserved_output", reservation.output_tokens))
        return {};
    reservation.request_id = *request;
    reservation.requests = 1;
    if (usage_record(reservation, *source, "pending") != record)
        return {};
    return PendingAttempt{reservation, *source};
}

Result<void> reconcile(const ServiceConfig &config, SqliteIntake &store, const IntakeWork &item,
                       const HostRoute &route, kairo::StopToken stop) {
    const auto pending = pending_attempt(item.usage);
    if (!pending)
        return failure(ErrorCode::DataLoss, "invalid pending model attempt");
    if (!permitted(config, route, HostAccess::ReconcileModel) || stop.stop_requested())
        return {};
    const auto request = pending->reservation.request_id;
    ModelAttemptReceipt receipt;
    try {
        auto supplied = config.create_model();
        if (!supplied || !supplied.value())
            return {};
        auto &provider = *supplied.value();
        const auto &profile = provider.profile();
        if (profile.profile_digest() != pending->source)
            return {};
        const auto timeout =
            std::min(ConversationLoopConfig{}.model_call_deadline, profile.deadlines.total);
        OperationContext context{SessionId::generate(),
                                 TaskId{item.work},
                                 StepId::generate(),
                                 item.operation,
                                 1,
                                 Timestamp::now(),
                                 std::chrono::steady_clock::now() + timeout,
                                 [stop] { return stop.stop_requested(); }};
        if (!permitted(config, route, HostAccess::ReconcileModel) ||
            context.cancelled_or_expired(Timestamp::now()))
            return {};
        receipt = provider.lookup_attempt(request, context);
        if (context.cancelled_or_expired(Timestamp::now()) ||
            provider.profile().profile_digest() != pending->source)
            return {};
    } catch (...) {
        // A failed lookup leaves the original operation visible as Recovering.
        return {};
    }
    if (receipt.request_id != request || receipt.operation_id != item.operation ||
        receipt.profile_digest != pending->source)
        return {};
    const auto &usage = receipt.usage;
    const bool unsent = receipt.state == ModelAttemptState::Unsent;
    if (unsent) {
        if (receipt.resolved_model || usage.quality != UsageQuality::Missing ||
            usage.input_tokens || usage.output_tokens || usage.cached_input_tokens ||
            usage.reasoning_tokens)
            return {};
    } else if (receipt.state != ModelAttemptState::Responded ||
               usage.quality > UsageQuality::Missing ||
               (usage.input_tokens && usage.cached_input_tokens > usage.input_tokens) ||
               (usage.output_tokens && usage.reasoning_tokens > usage.output_tokens)) {
        return {};
    }
    // The original turn is gone. Terminal evidence resolves only the handoff;
    // it cannot revive the answer, grant another attempt or settle a price.
    return store.transition(item, TaskState::Failed, item.operation, {},
                            usage_record(pending->reservation, pending->source,
                                         unsent ? "unsent" : "responded", usage,
                                         receipt.resolved_model));
}

Result<void> process(const ServiceConfig &config, SqliteIntake &store, const IntakeWork &item,
                     kairo::StopToken stop) {
    auto input = unpack(item);
    if (!input)
        return input.error();
    const auto &route = input.value().route;
    if (item.state == TaskState::Recovering || item.state == TaskState::Reasoning)
        return reconcile(config, store, item, route, stop);
    std::optional<ModelGateway> gateway;
    std::shared_ptr<Attempt> attempt;
    std::string draft;
    try {
        if (!item.held && permitted(config, route, HostAccess::Infer) && !stop.stop_requested()) {
            auto supplied = config.create_model();
            if (supplied && supplied.value()) {
                auto profile = std::make_shared<ModelProfile>(supplied.value()->profile());
                ModelRouter router;
                router.register_profile(profile);
                ModelGatewayConfig limits;
                limits.retry_budget.max_attempts = 1;
                gateway.emplace(config.executor, std::move(router), nullptr, PriceTable{}, limits);
                attempt = std::make_shared<Attempt>(config, store, item, route, gateway->ledger(),
                                                    std::move(supplied.value()));
                gateway->register_provider(attempt);
                ConversationLoopConfig bounds;
                bounds.model_call_deadline =
                    std::min(bounds.model_call_deadline, profile->deadlines.total);
                bounds.max_turns = 1;
                bounds.max_recoveries = bounds.max_output_continuations =
                    bounds.max_tool_executions = 0;
                bounds.allow_segmented_reading = false;
                ConversationLoop loop(*gateway, bounds);
                AgentLoopSpec spec{TaskId{item.work}, SessionId::generate(), 1, input.value().text,
                                   profile->id};
                OperationContext context{spec.session_id,
                                         spec.task_id,
                                         StepId::generate(),
                                         OperationId::generate(),
                                         spec.task_epoch,
                                         Timestamp::now(),
                                         std::chrono::steady_clock::now() +
                                             bounds.model_call_deadline,
                                         [stop] { return stop.stop_requested(); }};
                auto result = loop.run(spec, context);
                if (attempt->complete && result &&
                    result.value().outcome == ConversationOutcome::Answered &&
                    !context.cancelled_or_expired(Timestamp::now()) &&
                    result.value().answer.size() <= 65536)
                    draft = std::move(result.value().answer);
            }
        }
    } catch (...) {
        // Factory/profile failures are pre-dispatch. Once handed off we need a
        // matching response, never an exception string or a guessed retry.
        draft.clear();
    }
    if (attempt && attempt->error)
        return *attempt->error;
    if (!attempt || !attempt->dispatched) {
        const auto operation = attempt ? attempt->operation : OperationId{};
        if (operation.is_nil() && item.state == TaskState::Paused)
            return {};
        return store.transition(item, TaskState::Paused, operation);
    }
    if (!attempt->matched && !attempt->unsent)
        return store.transition(item, TaskState::Recovering, attempt->operation, {},
                                std::move(attempt->usage));
    const auto state = draft.empty() ? TaskState::Failed : TaskState::Verifying;
    return store.transition(item, state, attempt->operation, std::move(draft),
                            std::move(attempt->usage));
}

class WorkReader final : public kairo::IBlockingIoWorker {
  public:
    WorkReader(const ServiceConfig &config, SqliteIntake &store, std::shared_ptr<WorkSignal> signal)
        : config_(config), store_(store), signal_(std::move(signal)) {}
    void wakeup() noexcept override { signal_->notify(); }
    void run(kairo::StopToken stop) override {
        auto &signal = *signal_;
        std::optional<Error> error;
        try {
            std::unique_lock lock(signal.mutex);
            signal.worker = std::this_thread::get_id();
            std::int64_t cursor = 0;
            while (!stop.stop_requested() && !error) {
                signal.cv.wait(lock, [&] { return signal.ready || stop.stop_requested(); });
                signal.ready = false;
                lock.unlock();
                while (!stop.stop_requested()) {
                    auto next = store_.next(cursor);
                    if (!next) {
                        error = next.error();
                        break;
                    }
                    if (!next.value() || stop.stop_requested())
                        break;
                    const auto &item = *next.value();
                    auto advanced = process(config_, store_, item, stop);
                    if (!advanced) {
                        error = advanced.error();
                        break;
                    }
                    cursor = item.sequence;
                }
                lock.lock();
            }
        } catch (...) {
            error = failure(ErrorCode::Internal, "conversation worker failed");
        }
        {
            std::lock_guard lock(signal.mutex);
            signal.failure = std::move(error);
            signal.done = true;
        }
        signal.cv.notify_all();
    }

  private:
    const ServiceConfig &config_;
    SqliteIntake &store_;
    std::shared_ptr<WorkSignal> signal_;
};
} // namespace

bool permitted(const ServiceConfig &config, const HostRoute &route, HostAccess access) {
    try {
        return std::ranges::find(config.routes, route) != config.routes.end() &&
               config.channel.authorized(route, access);
    } catch (...) {
        return false;
    }
}
Result<WorkInput> unpack(const IntakeWork &item) {
    const auto parsed = parse_json(item.original);
    const auto *input = parsed ? parsed.value().find("input") : nullptr;
    const auto *text = parsed ? parsed.value().find("text") : nullptr;
    auto field = [input](const char *key) -> const std::string * {
        const auto *value = input ? input->find(key) : nullptr;
        return value ? value->as_string() : nullptr;
    };
    auto *source = field("source");
    auto *channel = field("channel");
    auto *destination = field("destination");
    if (!source || !channel || !destination || !text || !text->as_string())
        return failure(ErrorCode::DataLoss, "invalid work binding");
    return WorkInput{{*source, *channel, *destination}, *text->as_string()};
}
void WorkSignal::notify() noexcept {
    std::lock_guard lock(mutex);
    ready = true;
    cv.notify_one();
}
kairo::WorkerHandle start_work(const ServiceConfig &config, SqliteIntake &store,
                               std::shared_ptr<WorkSignal> signal) {
    kairo::BlockingWorkerSpec spec;
    spec.name = "mira-work-" + Id128::generate().to_string();
    spec.config.thread_name = "mira-work";
    spec.worker = std::make_unique<WorkReader>(config, store, std::move(signal));
    return config.executor.start_worker(std::move(spec));
}
} // namespace mira::host
