#include "commitment_delivery_events.hpp"
#include "dialog_social.hpp"
#include <mira/coordinated_goal_recovery.hpp>
#include <mira/goal_commitment_recording.hpp>
#include <mira/managed_conversation.hpp>
#include <mira/runtime.hpp>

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

using mira::detail::kDelivered;
using mira::detail::kEvaluationStarted;

Result<bool> can_restart_evaluation(IEventStore &events, const GoalDispatchReceipt &dispatch,
                                    const OperationContext &) {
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
    // This loop's only tool selects text in memory. All other event types need
    // their own evidence before the task can run again.
    for (std::size_t i = 1; i < history.size(); ++i) {
        const auto &type = history[i].payload.type;
        if (type != "UserMessageInjected" && type != "ConversationSystemPromptSelected" &&
            type != "AssistantSpeech" && type != "ToolExecuted" && type != "ConversationSettled")
            return false;
    }
    return true;
}

Result<std::optional<GoalDispatchCompletionSource>>
find_delivery(IEventStore &events, const GoalDispatchSubmission &submitted) {
    EventSliceQuery query;
    query.session_id = submitted.session;
    query.task_id = submitted.task;
    query.event_type = kDelivered;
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
    if (event.payload.type != kDelivered || event.payload.classification != EventClass::Critical ||
        event.payload.data != operation.to_string())
        return dispatch_error(ErrorCode::DataLoss, "commitment delivery receipt disagrees");
    return event.timestamp.wall;
}

} // namespace

struct ManagedConversation::CommitmentService final {
    ConversationRoute route;
    SessionId session;
    std::shared_ptr<SqliteGoalStore> store;
    std::atomic_size_t declined{0};
    std::unique_ptr<GoalDispatchPoller> poller;
};

ManagedConversation::ManagedConversation(ManagedConversationServices services,
                                         ConversationChannel channel)
    : executor_(services.executor), runtime_(services.runtime), coordinator_(services.coordinator),
      gateway_(services.gateway), events_(std::move(services.events)),
      runtime_id_(services.runtime_id), agent_id_(services.agent_id),
      model_profile_(services.model_profile), channel_(std::move(channel)),
      history_index_(std::move(services.history_index)), social_(std::move(services.social)) {}

ManagedConversation::~ManagedConversation() { (void)close(); }

Result<std::unique_ptr<ManagedConversation>>
ManagedConversation::start(ManagedConversationServices services, ConversationChannel channel,
                           std::optional<ManagedCommitmentBinding> commitment) {
    if (!services.events || services.runtime_id.is_nil() || services.agent_id.is_nil() ||
        !channel.authorize || !channel.send ||
        (services.social && !dialog_social::valid_reporter(services.social->reporter)))
        return dispatch_error(ErrorCode::InvalidArgument, "invalid managed conversation services");
    auto conversation = std::unique_ptr<ManagedConversation>(
        new ManagedConversation(std::move(services), std::move(channel)));
    if (commitment) {
        auto started = conversation->start_commitments(std::move(*commitment));
        if (!started)
            return started.error();
    }
    return conversation;
}

Result<ManagedConversationShutdown> ManagedConversation::close() {
    const std::lock_guard lock(admission_);
    if (shutdown_)
        return *shutdown_;
    ManagedConversationShutdown receipt;
    std::optional<Error> error;
    if (commitments_) {
        auto &service = *commitments_;
        Result<void> stopped;
        std::optional<Error> dispatch_failure;
        if (service.poller) {
            stopped = service.poller->close();
            const auto status = service.poller->status();
            receipt = {status.submitted,       status.started,   status.fulfilled,
                       status.failures,        status.continued, status.completed_occurrences,
                       service.declined.load()};
            dispatch_failure = status.last_error;
        }
        const auto closed = service.store->close();
        commitments_.reset();
        if (!stopped)
            error = stopped.error();
        else if (!closed)
            error = closed.error();
        else
            error = std::move(dispatch_failure);
    }
    const auto closed = close_owned_services();
    if (error)
        return *(shutdown_ = std::move(*error));
    if (!closed)
        return *(shutdown_ = closed.error());
    shutdown_ = receipt;
    return receipt;
}

Result<void> ManagedConversation::start_commitments(ManagedCommitmentBinding binding) {
    const auto &route = binding.route;
    if (&binding.gateway == &gateway_ || !binding.checkpoints || !binding.environment ||
        binding.session.is_nil() || binding.data_directory.empty() || route.channel.empty() ||
        route.channel.size() > 128 || route.destination.empty() ||
        route.destination.size() > 1024 || route.principal.tenant_id.is_nil() ||
        route.principal.user_id.is_nil())
        return dispatch_error(ErrorCode::InvalidArgument, "invalid managed commitment binding");
    const auto &principal = route.principal;
    const GoalOwner owner{principal.tenant_id, principal.user_id};
    // SQLite goals.db has one exclusive owner. Keep the store private and enable
    // only the operations used by the configured receive and dispatch paths.
    auto opened = SqliteGoalStore::open_authorized(
        executor_, {.path = binding.data_directory / "goals.db"},
        [owner, agent = agent_id_](const GoalStoreAccess &access) {
            if (access.operation == GoalStoreOperation::ReadDelegationState ||
                access.operation == GoalStoreOperation::SettleDelegation)
                return access.owner == owner && access.id == agent;
            return access.owner == owner &&
                   (access.operation == GoalStoreOperation::Create ||
                    access.operation == GoalStoreOperation::List || allowed(access, owner));
        });
    if (!opened)
        return opened.error();
    if (auto state = delegation_snapshot(*opened.value(), agent_id_, owner); !state)
        return state.error();
    auto service = std::make_unique<CommitmentService>();
    service->store = std::move(opened).value();
    service->route = route;
    service->session = binding.session;
    CoordinatedGoalDispatchOptions options;
    options.scan_timeout = 60s;
    options.page_size = 1;
    options.dispatch_recurring = true;
    options.one_shot_kind = GoalKind::Commitment;
    options.start_task = [this, service = service.get(), &gateway = binding.gateway,
                          route](std::string_view title, const OperationContext &operation) {
        const auto result = run_due_follow_up(route, title, operation, gateway);
        if (result && result.value()) {
            const auto task = runtime_.task_snapshot(operation.task);
            if (task && task.value().state == TaskState::Cancelled && !operation.cancelled())
                ++service->declined;
        }
        return result;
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
    recovery->checkpoints = std::move(binding.checkpoints);
    recovery->environment = std::move(binding.environment);
    recovery->can_restart_evaluation = [events = events_](const GoalDispatchReceipt &dispatch,
                                                          const OperationContext &operation) {
        return can_restart_evaluation(*events, dispatch, operation);
    };
    options.recover_interrupted = std::move(recovery);
    auto poller = start_coordinated_goal_dispatch(
        executor_, service->store, owner, runtime_, coordinator_, binding.session, events_,
        [this, route](const OperationContext &) -> Result<PrincipalContext> {
            if (!authorized(route))
                return dispatch_error(ErrorCode::PermissionDenied,
                                      "commitment route authorization denied");
            return route.principal;
        },
        std::move(options));
    if (!poller)
        return poller.error();
    service->poller = std::move(poller).value();
    commitments_ = std::move(service);
    return {};
}

SqliteGoalStore *ManagedConversation::commitment_records(const ConversationRoute &route,
                                                         std::optional<SessionId> session) const {
    if (!commitments_ || (session && commitments_->session != *session))
        return nullptr;
    const auto &bound = commitments_->route;
    if (route.channel != bound.channel || route.destination != bound.destination ||
        route.principal.tenant_id != bound.principal.tenant_id ||
        route.principal.user_id != bound.principal.user_id ||
        route.principal.host_id != bound.principal.host_id ||
        route.principal.identity_version != bound.principal.identity_version)
        return nullptr;
    return commitments_->store.get();
}

} // namespace mira
