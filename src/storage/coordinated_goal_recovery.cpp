#include <mira/coordinated_goal_recovery.hpp>

#include <mira/interaction_coordinator.hpp>

#include <utility>

namespace mira {
namespace {
Error recovery_error(ErrorCode code, const char *message) {
    Error error;
    error.code = code;
    error.domain = "mira.coordinated_goal_recovery";
    error.safe_message = message;
    return error;
}

Result<void> active(const OperationContext &operation) {
    if (operation.cancelled())
        return recovery_error(ErrorCode::Cancelled, "goal recovery was cancelled");
    if (operation.expired(Timestamp::now()))
        return recovery_error(ErrorCode::DeadlineExceeded, "goal recovery expired");
    return {};
}

Result<GoalDispatchReceipt> current_dispatch(const CoordinatedGoalRecoveryHost &host,
                                             const GoalDispatchKey &key) {
    const auto goal = host.goals.read(key.goal);
    if (!goal)
        return goal.error();
    if (!goal.value() || goal.value()->revision != key.revision ||
        goal.value()->state != GoalState::Pending || !goal.value()->definition ||
        (goal.value()->definition->expires_at &&
         *goal.value()->definition->expires_at <= Timestamp::now().wall))
        return recovery_error(ErrorCode::InvalidState, "goal is outside its recovery window");
    const auto dispatch = host.goals.read_dispatch(key.goal);
    if (!dispatch)
        return dispatch.error();
    if (!dispatch.value() || dispatch.value()->key != key || !dispatch.value()->submission)
        return recovery_error(ErrorCode::InvalidState, "goal recovery needs a submitted dispatch");
    return *dispatch.value();
}

Result<void> confirm_recovery(const CoordinatedGoalRecoveryHost &host,
                              const GoalDispatchReceipt &dispatch,
                              const GoalDispatchPrincipalProvider &authorize,
                              const OperationContext &operation) {
    if (auto ready = active(operation); !ready)
        return ready.error();
    const auto principal = authorize(operation);
    if (!principal)
        return principal.error();
    const auto &owner = dispatch.key.goal.owner;
    if (principal.value().tenant_id != owner.tenant || principal.value().user_id != owner.user)
        return recovery_error(ErrorCode::PermissionDenied, "goal recovery owner disagrees");
    const auto admission = host.coordinator.lookup_task_admission(
        principal.value(), dispatch.key.operation, operation);
    if (!admission)
        return admission.error();
    const auto &submission = *dispatch.submission;
    if (!admission.value() || admission.value()->session != submission.session ||
        admission.value()->task != submission.task ||
        std::chrono::floor<std::chrono::milliseconds>(admission.value()->admitted_at) !=
            submission.submitted_at)
        return recovery_error(ErrorCode::InvalidState,
                              "goal recovery needs the original admission");
    const auto live = host.runtime.task_snapshot(submission.task);
    if (live)
        return recovery_error(ErrorCode::InvalidState, "goal task is still present in Runtime");
    if (live.error().code != ErrorCode::NotFound)
        return live.error();
    EventSliceQuery query;
    query.session_id = submission.session;
    query.task_id = submission.task;
    query.event_type = kVerifiedTaskCompletionEvent;
    query.limit = 1;
    query.scan_limit = 4096;
    query.byte_limit = 1024;
    const auto page = host.events.read_slice(query);
    if (!page)
        return page.error();
    if (!page.value().events.empty())
        return recovery_error(ErrorCode::InvalidState, "goal task already has completion evidence");
    if (page.value().has_more)
        return recovery_error(ErrorCode::ResourceExhausted,
                              "goal completion search exceeds its bound");
    return active(operation);
}
} // namespace

Result<CoordinatedGoalRecoveryReport>
evaluate_coordinated_goal_recovery(const CoordinatedGoalRecoveryHost &host,
                                   const GoalDispatchKey &key,
                                   const GoalDispatchPrincipalProvider &authorize,
                                   const OperationContext &operation, RecoveryPolicy policy) try {
    if (!authorize || !operation.deadline)
        return recovery_error(ErrorCode::InvalidArgument,
                              "goal recovery needs authorization and a deadline");
    if (auto ready = active(operation); !ready)
        return ready.error();
    auto dispatch = current_dispatch(host, key);
    if (!dispatch)
        return dispatch.error();
    const auto submission = *dispatch.value().submission;
    auto read = operation;
    read.session = submission.session;
    read.task = submission.task;
    read.operation = key.operation;
    if (auto confirmed = confirm_recovery(host, dispatch.value(), authorize, read); !confirmed)
        return confirmed.error();

    RecoveryPlanner planner(host.events, host.checkpoints, policy);
    auto planned = planner.plan(read.task, read.session, Timestamp::now(), read);
    if (!planned)
        return planned.error();
    if (planned.value().stats.malformed != 0)
        return recovery_error(ErrorCode::DataLoss, "goal recovery history is malformed");
    CoordinatedGoalRecoveryReport report{
        std::move(dispatch).value(), std::move(planned).value(), {}};
    if (report.recovery.action != RecoveryAction::NoState &&
        report.recovery.action != RecoveryAction::AlreadyTerminal) {
        read.task_epoch = report.recovery.task_epoch;
        auto observation_context = read;
        observation_context.operation = OperationId::generate();
        observation_context.started_at = Timestamp::now();
        ObservationRequest request;
        request.mode = ObservationMode::Verification;
        request.max_age = std::chrono::milliseconds{0};
        auto observed = host.environment.observe(request, observation_context);
        if (auto ready = active(read); !ready)
            return ready.error();
        if (!observed)
            return observed.error();
        if (observed.value().id.is_nil())
            return recovery_error(ErrorCode::DataLoss, "goal recovery observation has no identity");
        const auto current = planner.plan(read.task, read.session, Timestamp::now(), read);
        if (!current)
            return current.error();
        if (current.value().durable_sequence != report.recovery.durable_sequence ||
            !current.value().checkpoint || !report.recovery.checkpoint ||
            current.value().checkpoint->projection_digest() !=
                report.recovery.checkpoint->projection_digest())
            return recovery_error(ErrorCode::InvalidState, "goal task changed during observation");
        report.observation = std::move(observed).value();
    }
    const auto current = current_dispatch(host, key);
    if (!current)
        return current.error();
    if (current.value() != report.dispatch)
        return recovery_error(ErrorCode::InvalidState, "goal dispatch changed during recovery");
    if (auto confirmed = confirm_recovery(host, report.dispatch, authorize, read); !confirmed)
        return confirmed.error();
    return report;
} catch (...) {
    return recovery_error(ErrorCode::Internal, "goal recovery evaluation failed");
}

} // namespace mira
