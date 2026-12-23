#include "host_work.hpp"
#include <mira/basic_tools.hpp>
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

// The loop assigns operations and the gateway assigns wire requests. Only a
// completed command can grant one further attempt, with its own reservation.
class Attempt final : public IModelProvider {
  public:
    Attempt(const ServiceConfig &config, SqliteIntake &store, const IntakeWork &item,
            const HostRoute &route, const BudgetLedger &ledger,
            std::shared_ptr<IModelProvider> provider)
        : config_(config), store_(store), item_(item), route_(route), ledger_(ledger),
          provider_(std::move(provider)) {}
    Result<CommandOutput> execute(std::string_view command, std::string_view cwd,
                                  const OperationContext &context) {
        if (error || stage != Stage::First || !complete ||
            context.cancelled_or_expired(Timestamp::now()))
            return failure(ErrorCode::Cancelled, "command not admitted");
        const auto args =
            digest_string(to_json_string(JsonValue::Array{std::string(command), std::string(cwd)}))
                .to_string();
        auto evidence = [&](const char *status, const CommandExit *receipt = nullptr) {
            JsonValue::Object record{
                {"tool", "exec"}, {"arguments_digest", args}, {"status", status}};
            if (receipt) {
                record.emplace_back("exit_code", receipt->exit_code);
                record.emplace_back("output_digest", digest_string(receipt->output).to_string());
                record.emplace_back("truncated", receipt->truncated);
            }
            return to_json_string(record);
        };
        auto prepared = prepare(Stage::Command, context.operation, evidence);
        if (!prepared)
            return prepared.error();
        PlatformOffer offer(*this, {command, cwd}, context);
        auto reply = config_.execute_command(route_, offer, context);
        if (handoff != Handoff::Pending || !reply || reply.value().operation != operation)
            return failure(ErrorCode::Cancelled, "command has no matching receipt");
        auto &receipt = reply.value();
        if (receipt.output.size() > BasicToolOperations::max_output_bytes ||
            !parse_json(to_json_string(receipt.output)))
            return failure(ErrorCode::Cancelled, "invalid command receipt");
        usage = evidence("exited", &receipt);
        handoff = Handoff::Settled;
        return CommandOutput{receipt.exit_code, std::move(receipt.output), receipt.truncated};
    }
    const ModelProfile &profile() const override { return provider_->profile(); }
    const TransportTrace &last_trace() const override { return trace_; }
    Result<ModelResponse> infer(const ModelRequest &request, const OperationContext &context,
                                const ProviderInferOptions &options) override {
        const bool feedback = stage == Stage::Command && handoff == Handoff::Settled;
        if ((!operation.is_nil() && !feedback) || error ||
            context.cancelled_or_expired(Timestamp::now()))
            return failure(ErrorCode::Cancelled, "model attempt not admitted");
        trace_ = {};
        trace_.request_id = request.request_id;
        trace_.confirmed_unwritten = true;
        const auto *reservation = ledger_.pending(request.task_id, request.request_id);
        if (!reservation || reservation->priced)
            return failure(ErrorCode::InvalidState, "unexpected model reservation");
        const auto source = profile().profile_digest();
        if (feedback && source != original_source_)
            return failure(ErrorCode::Cancelled, "model source changed before feedback");
        original_source_ = source;
        auto recorded =
            prepare(feedback ? Stage::Feedback : Stage::First, request.operation_id,
                    [&](const char *status) { return usage_record(*reservation, source, status); });
        if (!recorded)
            return recorded.error();
        Offer offer{*this, request, context, source};
        auto response = provider_->accept(offer, context, options);
        if (handoff == Handoff::NotTaken)
            return failure(ErrorCode::Cancelled, "model request not taken");
        if (response && response.value().operation_id == operation &&
            response.value().request_id == request.request_id &&
            response.value().profile_id == request.profile_id) {
            usage = usage_record(*reservation, source, "responded", response.value().usage,
                                 response.value().resolved_model);
            handoff = Handoff::Settled;
            complete = response.value().status == ModelCompletionStatus::Completed;
        } else if (response) {
            return failure(ErrorCode::ExecutionUncertain, "unmatched model response");
        } else {
            trace_ = provider_->last_trace();
            if (trace_.request_id == request.request_id &&
                classify_provider_stage(trace_, response.error()) ==
                    RequestStage::PreWriteFailure) {
                usage = usage_record(*reservation, source, "unsent");
                handoff = Handoff::Settled;
            }
        }
        return response;
    }
    Result<void> finish(std::string draft) {
        if (error)
            return *error;
        if (handoff == Handoff::NotTaken && stage == Stage::First) {
            if (operation.is_nil() && item_.state == TaskState::Paused)
                return {};
            return store_.transition(item_, TaskState::Paused, operation);
        }
        if (handoff == Handoff::Pending)
            return store_.transition(item_, TaskState::Recovering, operation, {}, std::move(usage));
        // A refused later offer cannot turn the original into fresh work.
        if (handoff == Handoff::NotTaken)
            return store_.transition(item_, TaskState::Failed, operation, {}, std::move(refused_));
        const auto state = draft.empty() ? TaskState::Failed : TaskState::Verifying;
        return store_.transition(item_, state, operation, std::move(draft), std::move(usage));
    }
    bool complete = false;

  private:
    enum class Stage { First, Command, Feedback };
    Stage stage = Stage::First;
    enum class Handoff { NotTaken, Pending, Settled };
    Handoff handoff = Handoff::NotTaken;
    OperationId operation;
    std::string usage;
    std::optional<Error> error;
    Hash original_source_{};
    std::string refused_;
    Result<void> prepare(Stage next, OperationId id, const auto &record) {
        auto pending = record("pending");
        if (next != Stage::First)
            refused_ = record("not_taken");
        const auto state = next == Stage::Command ? TaskState::Acting : TaskState::Reasoning;
        auto recorded = store_.transition(item_, state, id, {}, pending, {operation, usage});
        if (!recorded) {
            if (recorded.error().code != ErrorCode::Cancelled)
                error = recorded.error();
            return recorded.error();
        }
        stage = next;
        operation = id;
        usage = std::move(pending);
        handoff = Handoff::NotTaken;
        complete = false;
        return {};
    }
    class PlatformOffer final : public CommandOffer {
      public:
        PlatformOffer(Attempt &owner, CommandRequest request, const OperationContext &context)
            : owner_(owner), request_(request), context_(context) {}
        const CommandRequest *take() override {
            if (tried_)
                return nullptr;
            tried_ = true;
            if (context_.cancelled_or_expired(Timestamp::now()) ||
                !permitted(owner_.config_, owner_.route_, HostAccess::ExecuteCommand) ||
                context_.cancelled_or_expired(Timestamp::now()) ||
                !owner_.store_.take(context_.operation))
                return nullptr;
            owner_.handoff = Handoff::Pending;
            return &request_;
        }

      private:
        Attempt &owner_;
        CommandRequest request_;
        const OperationContext &context_;
        bool tried_ = false;
    };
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
                (owner_.stage == Stage::Feedback &&
                 !permitted(owner_.config_, owner_.route_, HostAccess::ExecuteCommand)) ||
                owner_.profile().profile_digest() != source_ ||
                context_.cancelled_or_expired(Timestamp::now()) ||
                !owner_.store_.take(request_.operation_id))
                return nullptr;
            owner_.handoff = Handoff::Pending;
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
                const bool commands = config.execute_command &&
                                      profile->capabilities.function_tools.supported &&
                                      profile->capabilities.limits.max_tools_per_request > 0 &&
                                      permitted(config, route, HostAccess::ExecuteCommand);
                bounds.max_turns = commands ? 2 : 1;
                bounds.max_tool_executions = commands ? 1 : 0;
                bounds.max_recoveries = bounds.max_output_continuations = 0;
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
                if (commands) {
                    auto view = std::make_shared<BuiltinToolRegistry>();
                    BasicToolOperations ops;
                    ops.exec = [attempt](auto command, auto cwd, const auto &ctx) {
                        return attempt->execute(command, cwd, ctx);
                    };
                    auto bound = std::move(ops).bind(*view, context);
                    if (!bound)
                        return bound.error();
                    loop.set_tool_registry(std::move(view));
                }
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
    if (attempt)
        return attempt->finish(std::move(draft));
    if (item.state == TaskState::Paused)
        return {};
    return store.transition(item, TaskState::Paused);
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
