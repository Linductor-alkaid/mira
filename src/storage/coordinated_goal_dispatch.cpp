#include <mira/goal_dispatch_poller.hpp>

#include <mira/interaction_coordinator.hpp>

#include <utility>

namespace mira {
namespace {
using namespace std::chrono_literals;

Error dispatch_error(ErrorCode code, const char *message) {
    Error error;
    error.code = code;
    error.domain = "mira.coordinated_goal_dispatch";
    error.safe_message = message;
    return error;
}

Result<void> active(const OperationContext &operation) {
    if (operation.cancelled())
        return dispatch_error(ErrorCode::Cancelled, "coordinated dispatch was cancelled");
    if (operation.expired(Timestamp::now()))
        return dispatch_error(ErrorCode::DeadlineExceeded, "coordinated dispatch expired");
    return {};
}

GoalDispatchSubmission submission(SessionId session, TaskId task, WallTimePoint admitted_at) {
    return {session, task, std::chrono::floor<std::chrono::milliseconds>(admitted_at)};
}

struct DispatchHost final {
    GoalOwner owner;
    MiraRuntime &runtime;
    InteractionCoordinator &coordinator;
    SessionId session;
    GoalDispatchPrincipalProvider authorize;

    Result<PrincipalContext> principal(const OperationContext &operation) const {
        if (const auto ready = active(operation); !ready)
            return ready.error();
        auto current = authorize(operation);
        if (!current)
            return current.error();
        if (current.value().tenant_id != owner.tenant || current.value().user_id != owner.user)
            return dispatch_error(ErrorCode::PermissionDenied, "goal dispatch owner disagrees");
        return current;
    }

    Result<PrincipalContext> admission_principal(const OperationContext &operation) const {
        auto current = principal(operation);
        if (!current)
            return current.error();
        const auto target = runtime.session_snapshot(session);
        if (!target)
            return target.error();
        if (target.value().principal.tenant_id != owner.tenant ||
            target.value().principal.user_id != owner.user)
            return dispatch_error(ErrorCode::PermissionDenied, "goal session owner disagrees");
        if (target.value().state != SessionState::Autonomous)
            return dispatch_error(ErrorCode::InvalidState, "goal session is not autonomous");
        return current;
    }

    Result<GoalDispatchSubmission> submit(const GoalRecord &goal, const GoalDispatchKey &key,
                                          const OperationContext &operation) const {
        if (!goal.definition || goal.key != key.goal || goal.revision != key.revision ||
            key.operation != operation.operation)
            return dispatch_error(ErrorCode::InvalidArgument, "goal dispatch binding disagrees");
        const auto current = admission_principal(operation);
        if (!current)
            return current.error();
        auto admission = coordinator.make_task_admission_recorder(current.value(), session,
                                                                  key.operation, operation);
        if (!admission)
            return admission.error();
        auto completion =
            coordinator.make_task_completion_recorder(current.value(), session, key.operation);
        if (!completion)
            return completion.error();
        if (const auto ready = active(operation); !ready)
            return ready.error();
        const auto job =
            runtime.submit_task(session, {goal.definition->title, {}, key.operation},
                                std::move(admission).value(), std::move(completion).value());
        if (!job)
            return job.error();
        while (true) {
            // The Runtime owns its command lane independently of this poller's Executor.
            const auto outcome = job.value().command.outcome(10ms);
            if (outcome) {
                const auto &applied = outcome.value();
                if (applied.status == SettlementStatus::Applied && applied.task)
                    return submission(session, applied.task->id, applied.task->updated_at.wall);
                if (applied.error)
                    return *applied.error;
                return dispatch_error(ErrorCode::ExecutionUncertain,
                                      "task admission not confirmed");
            }
            if (outcome.error().code != ErrorCode::DeadlineExceeded)
                return outcome.error();
            if (const auto ready = active(operation); !ready)
                return ready.error();
        }
    }

    Result<std::optional<GoalDispatchSubmission>>
    reconcile(const GoalDispatchKey &key, const OperationContext &operation) const {
        const auto current = principal(operation);
        if (!current)
            return current.error();
        const auto found =
            coordinator.lookup_task_admission(current.value(), key.operation, operation);
        if (!found)
            return found.error();
        if (!found.value())
            return std::optional<GoalDispatchSubmission>{};
        const auto &receipt = *found.value();
        return std::optional{submission(receipt.session, receipt.task, receipt.admitted_at)};
    }
};
} // namespace

Result<std::unique_ptr<GoalDispatchPoller>> start_coordinated_goal_dispatch(
    kairo::Executor &executor, std::shared_ptr<SqliteGoalStore> store, GoalOwner owner,
    MiraRuntime &runtime, InteractionCoordinator &coordinator, SessionId session,
    std::shared_ptr<IEventStore> events, GoalDispatchPrincipalProvider authorize,
    CoordinatedGoalDispatchOptions limits) {
    if (!events || !authorize || session.is_nil())
        return dispatch_error(ErrorCode::InvalidArgument,
                              "invalid coordinated goal dispatch configuration");
    const auto host = std::make_shared<DispatchHost>(
        DispatchHost{owner, runtime, coordinator, session, std::move(authorize)});
    GoalDispatchPollerOptions options{.interval = limits.interval,
                                      .scan_timeout = limits.scan_timeout,
                                      .page_size = limits.page_size,
                                      .completion_events = std::move(events)};
    options.before_prepare = [host](const GoalRecord &,
                                    const OperationContext &operation) -> Result<void> {
        const auto current = host->admission_principal(operation);
        if (!current)
            return current.error();
        // Check coordinator access before preparing an identity. No recorder is invoked here.
        const auto admission = host->coordinator.make_task_admission_recorder(
            current.value(), host->session, operation.operation, operation);
        if (!admission)
            return admission.error();
        return {};
    };
    options.reconcile_submission = [host](const auto &key, const auto &operation) {
        return host->reconcile(key, operation);
    };
    return GoalDispatchPoller::start(
        executor, std::move(store), owner,
        [host](const auto &goal, const auto &key, const auto &operation) {
            return host->submit(goal, key, operation);
        },
        std::move(options));
}

} // namespace mira
