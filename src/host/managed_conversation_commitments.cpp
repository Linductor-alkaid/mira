#include "commitment_delivery_events.hpp"
#include "dialog_social.hpp"
#include "durable_services.hpp"
#include <algorithm>
#include <mira/coordinated_goal_recovery.hpp>
#include <mira/goal_commitment_recording.hpp>
#include <mira/json.hpp>
#include <mira/runtime.hpp>
#include <mira/turn_engine.hpp>

#include <atomic>

namespace mira {
namespace {
using namespace std::chrono_literals;

bool allowed(const GoalStoreAccess &access, const GoalOwner &owner) {
    if (access.owner != owner)
        return false;
    if (access.resource == GoalStoreResource::RecurringPlan) {
        switch (access.operation) {
        case GoalStoreOperation::Read:
        case GoalStoreOperation::ReadDue:
        case GoalStoreOperation::PrepareDispatch:
        case GoalStoreOperation::ReadDispatch:
        case GoalStoreOperation::RecordDispatchSubmission:
        case GoalStoreOperation::RecordDispatchCompletion:
        case GoalStoreOperation::ReadOccurrenceRecovery:
        case GoalStoreOperation::UpdateOccurrenceRecovery:
            return true;
        default:
            return false;
        }
    }
    switch (access.operation) {
    case GoalStoreOperation::Read:
    case GoalStoreOperation::ReadDispatchDue:
    case GoalStoreOperation::PrepareDispatch:
    case GoalStoreOperation::ReadDispatch:
    case GoalStoreOperation::RecordDispatchSubmission:
    case GoalStoreOperation::ReadPendingFulfillments:
    case GoalStoreOperation::RecordDispatchCompletion:
    case GoalStoreOperation::Settle:
        return true;
    default:
        return false;
    }
}

Error dispatch_error(ErrorCode code, std::string message) {
    Error error;
    error.code = code;
    error.safe_message = std::move(message);
    return error;
}

} // namespace

Result<bool> detail::can_restart_evaluation(IEventStore &events,
                                            const GoalDispatchReceipt &dispatch) {
    if (!dispatch.submission)
        return false;
    const auto &submitted = *dispatch.submission;
    EventSliceQuery query;
    query.session_id = submitted.session;
    query.task_id = submitted.task;
    query.limit = 128;
    query.scan_limit = 4096;
    const auto page = events.read_slice(query);
    if (!page)
        return page.error();
    const auto &history = page.value().events;
    if (page.value().has_more || history.empty() ||
        history.front().payload.type != kEvaluationStarted ||
        history.front().payload.data != dispatch.key.operation.to_string())
        return false;
    // ToolEffectIntent (including a crash before ToolExecuted), publication and
    // unknown events all require reconciliation, never a fresh execution.
    for (std::size_t i = 1; i < history.size(); ++i) {
        const auto &type = history[i].payload.type;
        if (type == "ToolExecuted") {
            const auto data = parse_json(history[i].payload.data);
            const auto *record = data ? data.value().find("detail") : nullptr;
            const auto *effects = record ? record->find("has_side_effects") : nullptr;
            if (!effects || effects->as_boolean() != false)
                return false;
            continue;
        }
        if (type != "UserMessageInjected" && type != "ConversationSystemPromptSelected" &&
            type != "AssistantSpeech" && type != "ConversationSettled")
            return false;
    }
    return true;
}

namespace {
Result<std::optional<GoalDispatchCompletionSource>>
find_delivery(IEventStore &events, const GoalDispatchSubmission &submitted) {
    EventSliceQuery query;
    query.session_id = submitted.session;
    query.task_id = submitted.task;
    query.event_type = detail::kDelivered;
    query.limit = 2;
    query.scan_limit = 4096;
    const auto page = events.read_slice(query);
    if (!page)
        return page.error();
    const auto &receipts = page.value().events;
    if (page.value().has_more || receipts.size() > 1)
        return dispatch_error(ErrorCode::DataLoss, "could not identify a unique delivery receipt");
    if (receipts.empty())
        return std::optional<GoalDispatchCompletionSource>{};
    const auto &event = receipts.front();
    return std::optional{
        GoalDispatchCompletionSource{event.runtime_id, event.session_sequence, event.event_id}};
}

Result<WallTimePoint> verify_delivery(OperationId operation, const EventEnvelope &event) {
    if (event.payload.type != detail::kDelivered ||
        event.payload.classification != EventClass::Critical ||
        event.payload.data != operation.to_string())
        return dispatch_error(ErrorCode::DataLoss, "commitment delivery receipt disagrees");
    return event.timestamp.wall;
}

} // namespace

struct TurnEngine::CommitmentService final {
    std::shared_ptr<SqliteGoalStore> store;
    std::atomic_size_t declined{0};
    std::vector<std::unique_ptr<GoalDispatchPoller>> pollers;
};

TurnEngine::TurnEngine(TurnEngineServices services, ConversationChannel channel)
    : executor_(services.executor), runtime_(services.runtime), coordinator_(services.coordinator),
      gateway_(services.gateway), events_(std::move(services.events)),
      runtime_id_(services.runtime_id), agent_id_(services.agent_id),
      model_profile_(services.model_profile), channel_(std::move(channel)),
      history_index_(std::move(services.history_index)), social_(std::move(services.social)) {}

TurnEngine::~TurnEngine() { (void)close(); }

Result<std::unique_ptr<TurnEngine>> TurnEngine::start(TurnEngineServices services,
                                                      ConversationChannel channel) {
    if (!services.events || services.runtime_id.is_nil() || services.agent_id.is_nil() ||
        !channel.authorize || !channel.send ||
        (services.social && !dialog_social::valid_reporter(services.social->reporter)))
        return dispatch_error(ErrorCode::InvalidArgument, "invalid managed conversation services");
    auto conversation =
        std::unique_ptr<TurnEngine>(new TurnEngine(std::move(services), std::move(channel)));
    return conversation;
}

Result<TurnEngineShutdown> TurnEngine::close() {
    const std::lock_guard lock(admission_);
    if (shutdown_)
        return *shutdown_;
    TurnEngineShutdown receipt;
    std::optional<Error> error;
    if (commitments_) {
        auto &service = *commitments_;
        for (auto &poller : service.pollers) {
            const auto stopped = poller->close();
            const auto status = poller->status();
            receipt.submitted += status.submitted;
            receipt.started += status.started;
            receipt.fulfilled += status.fulfilled;
            receipt.failures += status.failures;
            receipt.continued += status.continued;
            receipt.completed_occurrences += status.completed_occurrences;
            if (!error)
                error = stopped ? status.last_error : std::optional{stopped.error()};
        }
        receipt.declined = service.declined.load();
        const auto closed = service.store->close();
        commitments_.reset();
        if (!closed && !error)
            error = closed.error();
    }
    const auto closed = close_owned_services();
    if (error)
        return *(shutdown_ = std::move(*error));
    if (!closed)
        return *(shutdown_ = closed.error());
    shutdown_ = receipt;
    return receipt;
}

Result<void> TurnEngine::start_commitments(const std::filesystem::path &root) {
    std::vector<GoalOwner> owners;
    for (const auto &binding : owned_->bindings)
        owners.push_back({binding.route.principal.tenant_id, binding.route.principal.user_id});
    auto opened = SqliteGoalStore::open_authorized(
        executor_, {.path = root / "goals.db"},
        [owners, agent = agent_id_](const GoalStoreAccess &access) {
            const auto owner = std::ranges::find(owners, access.owner);
            if (owner == owners.end())
                return false;
            if (access.operation == GoalStoreOperation::ReadDelegationState ||
                access.operation == GoalStoreOperation::SettleDelegation)
                return access.id == agent;
            return access.operation == GoalStoreOperation::Create ||
                   access.operation == GoalStoreOperation::List || allowed(access, *owner);
        });
    if (!opened)
        return opened.error();
    auto service = std::make_unique<CommitmentService>();
    service->store = std::move(opened).value();
    service->pollers.reserve(owners.size());
    commitments_ = std::move(service);
    for (const auto &owner : owners)
        if (auto state = delegation_snapshot(*commitments_->store, agent_id_, owner); !state)
            return state.error();
    for (const auto &binding : owned_->bindings) {
        auto started = start_dispatch(binding.route, binding.dispatch, *binding.due_gateway);
        if (!started)
            return started.error();
    }
    return {};
}

Result<void> TurnEngine::start_dispatch(const ConversationRoute &route, SessionId session,
                                        ModelGateway &gateway) {
    const GoalOwner owner{route.principal.tenant_id, route.principal.user_id};
    CoordinatedGoalDispatchOptions options;
    options.scan_timeout = 60s;
    options.page_size = 1;
    options.dispatch_recurring = true;
    options.one_shot_kind = GoalKind::Commitment;
    options.start_task = [this, service = commitments_.get(), &gateway,
                          route](std::string_view title, const OperationContext &operation)
                              -> Result<bool> {
        const auto result = run_admitted_task(route, title, operation, gateway);
        if (result && result.value().status == ManagedTaskStatus::Cancelled &&
            !operation.cancelled())
            ++service->declined;
        if (!result)
            return result.error();
        // The generic dispatch boundary reports that the admitted task was
        // consumed. A terminal task failure is not a reason to pretend it was
        // skipped; Mira has already settled the task before returning here.
        return true;
    };
    const auto locate = [events = events_](const auto &, const GoalDispatchSubmission &submission,
                                           const OperationContext &) {
        return find_delivery(*events, submission);
    };
    const auto verify = [](const auto &receipt, const EventEnvelope &event,
                           const OperationContext &) {
        return verify_delivery(receipt.key.operation, event);
    };
    options.find_completion_source = locate;
    options.verify_completion_source = verify;
    options.find_occurrence_completion_source = locate;
    options.verify_occurrence_completion_source = verify;
    auto recovery = std::make_shared<CoordinatedGoalAutomaticRecovery>();
    recovery->runtime = runtime_id_;
    recovery->checkpoints = owned_->checkpoints;
    recovery->environment = owned_->environment;
    recovery->can_restart_evaluation = [events = events_](const GoalDispatchReceipt &dispatch,
                                                          const OperationContext &) {
        return detail::can_restart_evaluation(*events, dispatch);
    };
    options.recover_interrupted = std::move(recovery);
    auto poller = start_coordinated_goal_dispatch(
        executor_, commitments_->store, owner, runtime_, coordinator_, session, events_,
        [this, route](const OperationContext &) -> Result<PrincipalContext> {
            if (!authorized(route))
                return dispatch_error(ErrorCode::PermissionDenied,
                                      "commitment route authorization denied");
            return route.principal;
        },
        std::move(options));
    if (!poller)
        return poller.error();
    commitments_->pollers.push_back(std::move(poller).value());
    return {};
}

SqliteGoalStore *TurnEngine::commitment_records(const ConversationRoute &route,
                                                std::optional<SessionId> session) const {
    if (!commitments_)
        return nullptr;
    for (const auto &binding : owned_->bindings)
        if (binding.route.principal.user_id == route.principal.user_id &&
            binding.route.principal.tenant_id == route.principal.tenant_id &&
            (!session || binding.session == *session))
            return commitments_->store.get();
    return nullptr;
}

} // namespace mira
