#include "coordinated_goal_admission.hpp"

#include <mira/coordinated_goal_recovery.hpp>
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

    Result<void> before_prepare(const OperationContext &operation) const {
        const auto current = admission_principal(operation);
        if (!current)
            return current.error();
        // Check coordinator access before assigning an identity. No recorder is invoked here.
        const auto admission = coordinator.make_task_admission_recorder(
            current.value(), session, operation.operation, operation);
        if (!admission)
            return admission.error();
        return {};
    }

    Result<bool> start_task(const GoalDispatchTaskStarter &start, std::string_view title,
                            const OperationContext &operation) const {
        if (operation.session != session)
            return false;
        const auto task = runtime.task_snapshot(operation.task);
        if (!task) {
            if (task.error().code == ErrorCode::NotFound)
                return false;
            return task.error();
        }
        if (task.value().session_id != session ||
            task.value().admission_operation != operation.operation)
            return dispatch_error(ErrorCode::InvalidState, "goal start task binding disagrees");
        if (task.value().state != TaskState::Idle)
            return false;
        auto execution = operation;
        execution.task_epoch = task.value().epoch;
        const auto accepted = [&]() -> Result<bool> {
            try {
                if (const auto allowed = before_prepare(execution); !allowed)
                    return allowed.error();
                if (const auto ready = active(execution); !ready)
                    return ready.error();
                return start(title, execution);
            } catch (...) {
                return dispatch_error(ErrorCode::ExecutionUncertain,
                                      "task handoff threw; execution is unconfirmed");
            }
        }();
        if (accepted && accepted.value())
            return true;

        // The durable receipt stays bound to this attempt. Never turn a failed
        // start into completion evidence or ask the scanner to launch it again.
        auto reason = accepted ? dispatch_error(ErrorCode::Unavailable, "task start declined")
                               : accepted.error();
        const auto command = runtime.reject_task_start(execution.task, reason);
        if (!command)
            return command.error();
        // As for admission, the Runtime command lane is independent of this scan.
        // Even after scan cancellation consume the settlement, with a bounded wait.
        const auto settled = command.value().outcome(1s);
        if (settled && (settled.value().status == SettlementStatus::Applied ||
                        settled.value().status == SettlementStatus::NoOp))
            return reason;
        if (settled && settled.value().error)
            return *settled.value().error;
        return dispatch_error(ErrorCode::ExecutionUncertain,
                              "task start rejection settlement unconfirmed");
    }

    Result<GoalDispatchSubmission> submit(const std::string &title,
                                          const OperationContext &operation) const {
        const auto current = admission_principal(operation);
        if (!current)
            return current.error();
        return storage::submit_coordinated_goal_task(runtime, coordinator, session, current.value(),
                                                     {title, {}, operation.operation}, operation);
    }

    Result<std::optional<GoalDispatchSubmission>>
    reconcile(const OperationContext &operation) const {
        const auto current = principal(operation);
        if (!current)
            return current.error();
        const auto found =
            coordinator.lookup_task_admission(current.value(), operation.operation, operation);
        if (!found)
            return found.error();
        if (!found.value())
            return std::optional<GoalDispatchSubmission>{};
        const auto &receipt = *found.value();
        return std::optional{submission(receipt.session, receipt.task, receipt.admitted_at)};
    }

    Result<void> confirm_admission(const GoalDispatchSubmission &expected,
                                   const OperationContext &operation) const {
        const auto admitted = reconcile(operation);
        if (!admitted)
            return admitted.error();
        if (admitted.value() != expected)
            return dispatch_error(ErrorCode::InvalidState,
                                  "goal recovery needs the original durable admission");
        return {};
    }

    template <typename Key, typename Find, typename Verify, typename Publish>
    Result<bool> recover_completion(const Key &key, const GoalDispatchSubmission &expected,
                                    const OperationContext &operation, const Find &find,
                                    const Verify &verify, Publish publish) const {
        const auto live = runtime.task_snapshot(expected.task);
        if (live)
            return false;
        if (live.error().code != ErrorCode::NotFound)
            return live.error();
        if (const auto admitted = confirm_admission(expected, operation); !admitted)
            return admitted.error();
        const auto source = find(key, expected, operation);
        if (!source)
            return source.error();
        if (!source.value())
            return false;
        const auto published =
            publish(*source.value(),
                    [&](const auto &dispatch, const EventEnvelope &event,
                        const OperationContext &context) -> Result<WallTimePoint> {
                        auto completed = verify(dispatch, event, context);
                        if (!completed)
                            return completed.error();
                        if (const auto admitted = confirm_admission(expected, context); !admitted)
                            return admitted.error();
                        return completed;
                    });
        if (!published)
            return published.error();
        return true;
    }

    Result<bool> recover_interrupted(SqliteGoalStore &store, IEventStore &events,
                                     const CoordinatedGoalAutomaticRecovery &recovery,
                                     const GoalDispatchTaskStarter &start,
                                     const GoalDispatchKey &key,
                                     const GoalDispatchSubmission &expected,
                                     const OperationContext &operation) const {
        const auto live = runtime.task_snapshot(expected.task);
        if (live)
            return false;
        if (live.error().code != ErrorCode::NotFound)
            return live.error();
        const auto target = runtime.session_snapshot(session);
        if (!target)
            return target.error();
        if (target.value().state != SessionState::Autonomous)
            return false;
        const auto goal = store.read(key.goal);
        if (!goal)
            return goal.error();
        if (!goal.value() || goal.value()->revision != key.revision ||
            goal.value()->state != GoalState::Pending || !goal.value()->definition ||
            (goal.value()->definition->expires_at &&
             *goal.value()->definition->expires_at <= Timestamp::now().wall))
            return false;
        if (const auto current = admission_principal(operation); !current)
            return current.error();

        const CoordinatedGoalRecoveryHost services{store,
                                                   runtime,
                                                   coordinator,
                                                   events,
                                                   *recovery.checkpoints,
                                                   *recovery.environment,
                                                   recovery.verification_components};
        if (start) {
            auto reissued = storage::redeliver_unstarted_dispatch(
                services, key, session, authorize, operation, recovery.can_restart_evaluation);
            if (!reissued)
                return reissued.error();
            if (reissued.value()) {
                const auto &binding = *reissued.value();
                auto handoff = operation;
                handoff.operation = binding.key.operation;
                handoff.session = binding.submission->session;
                handoff.task = binding.submission->task;
                return start(goal.value()->definition->title, handoff);
            }
        }
        if (recovery.can_restart_evaluation)
            return false;
        auto redelivered = storage::redeliver_unstarted_goal(services, key, session, authorize,
                                                             operation, recovery.policy);
        if (!redelivered)
            return redelivered.error();
        if (redelivered.value())
            return start_continuation(recovery.start_continuation, *redelivered.value(), operation);

        const auto verified =
            verify_coordinated_goal_recovery(services, recovery.runtime, key, authorize,
                                             recovery.verify, operation, recovery.policy);
        if (!verified)
            return verified.error();
        if (!storage::has_current_verification(verified.value().recovery))
            return false;

        const auto continued = continue_coordinated_goal_recovery(services, key, session, authorize,
                                                                  operation, recovery.policy);
        if (!continued)
            return continued.error();
        return start_continuation(recovery.start_continuation, continued.value(), operation);
    }

    Result<bool> close_occurrence(SqliteGoalStore &store,
                                  const GoalOccurrenceDispatchReceipt &receipt,
                                  const OperationContext &source) const {
        if (const auto allowed = confirm_admission(*receipt.submission, source); !allowed)
            return allowed.error();
        return store.update_occurrence_recovery(receipt);
    }

    Result<bool> reconcile_occurrence_completion(
        SqliteGoalStore &store, IEventStore &events, const GoalOccurrenceDispatchReceipt &receipt,
        const OperationContext &operation, const GoalOccurrenceCompletionSourceFinder &find,
        const GoalOccurrenceCompletionVerifier &verify) const {
        const auto completed = store.read_occurrence_completion(receipt.key, events, operation);
        if (!completed)
            return completed.error();
        if (!completed.value()) {
            if (!find)
                return false;
            const auto published =
                recover_completion(receipt.key, *receipt.submission, operation, find, verify,
                                   [&](const auto &source, const auto &verifier) {
                                       return store.record_occurrence_completion(
                                           receipt.key, events, source, verifier, operation);
                                   });
            if (!published || !published.value())
                return published;
        }
        return close_occurrence(store, receipt, operation);
    }

    Result<bool> recover_started_occurrence(const CoordinatedGoalRecoveryHost &services,
                                            const CoordinatedGoalAutomaticRecovery &recovery,
                                            const GoalOccurrenceDispatchReceipt &receipt,
                                            const OperationContext &source) const {
        if (!recovery.verify_occurrence || !recovery.start_occurrence_continuation ||
            receipt.submission->session == session)
            return false;
        const auto live = runtime.task_snapshot(receipt.submission->task);
        if (live)
            return false;
        if (live.error().code != ErrorCode::NotFound)
            return live.error();
        const auto target = runtime.session_snapshot(session);
        if (!target)
            return target.error();
        if (target.value().state != SessionState::Autonomous)
            return false;
        if (const auto current = admission_principal(source); !current)
            return current.error();
        const auto verified = verify_coordinated_occurrence_recovery(
            services, recovery.runtime, receipt.key, authorize, recovery.verify_occurrence, source,
            recovery.policy);
        if (!verified)
            return verified.error();
        if (verified.value().recovery.action == RecoveryAction::AlreadyTerminal) {
            const auto closed = close_occurrence(services.goals, receipt, source);
            if (!closed)
                return closed.error();
            return false;
        }
        if (!storage::has_current_verification(verified.value().recovery))
            return false;
        const auto continued = continue_coordinated_occurrence_recovery(
            services, receipt.key, session, authorize, source, recovery.policy);
        if (!continued)
            return continued.error();
        return start_continuation(recovery.start_occurrence_continuation, continued.value(),
                                  source);
    }

    Result<bool> recover_occurrence(SqliteGoalStore &store, IEventStore &events,
                                    const CoordinatedGoalAutomaticRecovery &recovery,
                                    const GoalDispatchTaskStarter &start,
                                    const RecurringGoalDispatchTaskStarter &start_occurrence,
                                    const GoalOccurrenceDispatchReceipt &receipt,
                                    const OperationContext &source) const {
        const CoordinatedGoalRecoveryHost services{store,
                                                   runtime,
                                                   coordinator,
                                                   events,
                                                   *recovery.checkpoints,
                                                   *recovery.environment,
                                                   recovery.verification_components};
        const auto &original = *receipt.submission;
        const auto history = storage::has_goal_task_history(events, original);
        if (!history)
            return history.error();
        if (history.value())
            return recover_started_occurrence(services, recovery, receipt, source);
        if (original.session == session)
            return false;
        const auto live = runtime.task_snapshot(original.task);
        if (live)
            return false;
        if (live.error().code != ErrorCode::NotFound)
            return live.error();
        const auto target = runtime.session_snapshot(session);
        if (!target)
            return target.error();
        if (target.value().state != SessionState::Autonomous)
            return false;
        if (receipt.continuation_source) {
            if (!recovery.start_occurrence_continuation)
                return false;
            const auto continued = storage::redeliver_unstarted_occurrence(
                services, receipt.key, session, authorize, source, recovery.policy);
            if (!continued)
                return continued.error();
            if (!continued.value())
                return false;
            return start_continuation(recovery.start_occurrence_continuation, *continued.value(),
                                      source);
        }
        if (!start && !start_occurrence)
            return false;
        if (const auto allowed = confirm_admission(original, source); !allowed)
            return allowed.error();
        const auto &key = receipt.key.occurrence;
        const auto plan = store.read_plan(key.plan);
        if (!plan)
            return plan.error();
        if (!plan.value() || plan.value()->state != RecurringPlanState::Active ||
            plan.value()->revision != key.plan_revision || !plan.value()->definition)
            return false;
        const auto &title = plan.value()->definition->title;

        auto next = source;
        next.operation = storage::goal_successor_operation(
            "mira.goal.occurrence.redelivery.v1:", source.operation, session);
        next.session = session;
        next.task = {};
        next.task_epoch = 0;
        if (const auto allowed = admission_principal(next); !allowed)
            return allowed.error();
        const auto existing = reconcile(next);
        if (!existing)
            return existing.error();
        auto admitted = existing.value() ? Result<GoalDispatchSubmission>{*existing.value()}
                                         : submit(title, next);
        if (!admitted)
            return admitted.error();
        if (admitted.value().session != session)
            return dispatch_error(ErrorCode::InvalidState,
                                  "occurrence redelivery session disagrees");
        if (const auto allowed = confirm_admission(original, source); !allowed)
            return allowed.error();
        const auto latest = storage::has_goal_task_history(events, original);
        if (!latest)
            return latest.error();
        if (latest.value())
            return dispatch_error(ErrorCode::InvalidState, "occurrence started during redelivery");
        if (const auto ready = active(next); !ready)
            return ready.error();
        const GoalOccurrenceDispatchReceipt replacement{
            {key, next.operation}, receipt.prepared_at, admitted.value()};
        const auto saved = store.update_occurrence_recovery(receipt, replacement);
        if (!saved)
            return saved.error();
        if (!saved.value())
            return false;
        next.task = admitted.value().task;
        if (start_occurrence)
            return start_occurrence(title, replacement, next);
        return start(title, next);
    }

    template <typename Start, typename Continuation>
    Result<bool> start_continuation(const Start &start, const Continuation &continued,
                                    const OperationContext &source) const {
        const auto &binding = continued.dispatch;
        auto handoff = source;
        handoff.operation = binding.key.operation;
        handoff.session = binding.submission->session;
        handoff.task = binding.submission->task;
        return start_task(
            [&](std::string_view, const OperationContext &context) -> Result<bool> {
                const auto accepted = start(continued, context);
                if (!accepted)
                    return accepted.error();
                return true;
            },
            {}, handoff);
    }
};
} // namespace

Result<GoalDispatchSubmission>
storage::submit_coordinated_goal_task(MiraRuntime &runtime, InteractionCoordinator &coordinator,
                                      SessionId session, const PrincipalContext &principal,
                                      TaskSpec spec, const OperationContext &operation) {
    auto admission = coordinator.make_task_admission_recorder(principal, session,
                                                              operation.operation, operation);
    if (!admission)
        return admission.error();
    auto completion =
        coordinator.make_task_completion_recorder(principal, session, operation.operation);
    if (!completion)
        return completion.error();
    if (const auto ready = active(operation); !ready)
        return ready.error();
    const auto job = runtime.submit_task(session, std::move(spec), std::move(admission).value(),
                                         std::move(completion).value());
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
            return dispatch_error(ErrorCode::ExecutionUncertain, "task admission not confirmed");
        }
        if (outcome.error().code != ErrorCode::DeadlineExceeded)
            return outcome.error();
        if (const auto ready = active(operation); !ready)
            return ready.error();
    }
}

Result<std::unique_ptr<GoalDispatchPoller>> start_coordinated_goal_dispatch(
    kairo::Executor &executor, std::shared_ptr<SqliteGoalStore> store, GoalOwner owner,
    MiraRuntime &runtime, InteractionCoordinator &coordinator, SessionId session,
    std::shared_ptr<IEventStore> events, GoalDispatchPrincipalProvider authorize,
    CoordinatedGoalDispatchOptions limits) {
    const bool scan_one_shot = !limits.recover_recurring_only;
    const bool scan_occurrences = limits.dispatch_recurring || limits.recover_recurring_only;
    if (!events || !authorize || session.is_nil() ||
        (scan_one_shot && static_cast<bool>(limits.find_completion_source) !=
                              static_cast<bool>(limits.verify_completion_source)) ||
        static_cast<bool>(limits.find_occurrence_completion_source) !=
            static_cast<bool>(limits.verify_occurrence_completion_source) ||
        (!scan_occurrences && limits.find_occurrence_completion_source))
        return dispatch_error(ErrorCode::InvalidArgument,
                              "invalid coordinated goal dispatch configuration");
    if (const auto &recovery = limits.recover_interrupted;
        recovery &&
        (recovery->runtime.is_nil() || !recovery->checkpoints || !recovery->environment ||
         (scan_one_shot && (recovery->can_restart_evaluation
                                ? !limits.start_task
                                : (!recovery->verify || !recovery->start_continuation)))))
        return dispatch_error(
            ErrorCode::InvalidArgument,
            "interrupted goal recovery needs stores, verification and start callbacks");
    const auto host = std::make_shared<DispatchHost>(
        DispatchHost{owner, runtime, coordinator, session, std::move(authorize)});
    GoalDispatchPollerOptions options{.interval = limits.interval,
                                      .scan_timeout = limits.scan_timeout,
                                      .page_size = limits.page_size,
                                      .completion_events = scan_one_shot ? events : nullptr,
                                      .one_shot_kind = limits.one_shot_kind};
    if (scan_one_shot && limits.find_completion_source) {
        options.publish_completion =
            [host, store, events, find = std::move(limits.find_completion_source),
             verify = std::move(limits.verify_completion_source)](
                const GoalDispatchKey &key, const GoalDispatchSubmission &expected,
                const OperationContext &operation) {
                return host->recover_completion(key, expected, operation, find, verify,
                                                [&](const auto &source, const auto &verifier) {
                                                    return store->record_dispatch_completion(
                                                        key, *events, source, verifier, operation);
                                                });
            };
    }
    // Once Mira owns its task-agent runtime, scheduled work must enter the same
    // internal activation boundary as every other task source. The old starter
    // callbacks remain usable only for fixtures that intentionally do not configure
    // a task-agent runtime; they are not selected in a production Mira runtime.
    if (runtime.task_agent_runtime_configured()) {
        const auto activate = std::make_shared<const GoalDispatchTaskStarter>(
            [host](std::string_view, const OperationContext &operation) -> Result<bool> {
                auto request = TaskAgentActivationRequest{
                    operation.task, TaskAgentTrigger::Scheduled, operation};
                const auto started = host->runtime.activate_task_agent(std::move(request));
                if (!started)
                    return started.error();
                return true;
            });
        options.start_task = [host, activate](std::string_view title,
                                              const OperationContext &operation) {
            return host->start_task(*activate, title, operation);
        };
        if (scan_occurrences) {
            options.start_occurrence = [host, activate](
                std::string_view title, const GoalOccurrenceDispatchReceipt &,
                const OperationContext &operation) {
                return host->start_task(*activate, title, operation);
            };
        }
    } else if (limits.start_task || (scan_occurrences && limits.start_occurrence)) {
        // This branch is retained for the low-level poller seam only. Mira's
        // configured production runtime never enters it: scheduled activation
        // is routed through MiraRuntime::activate_task_agent() above.
        if (limits.start_task) {
            const auto start =
                std::make_shared<const GoalDispatchTaskStarter>(std::move(limits.start_task));
            options.start_task = [host, start](std::string_view title,
                                               const OperationContext &operation) {
                return host->start_task(*start, title, operation);
            };
        }
        if (scan_occurrences && limits.start_occurrence) {
            const auto recurring = std::make_shared<const RecurringGoalDispatchTaskStarter>(
                std::move(limits.start_occurrence));
            options.start_occurrence = [host, recurring](
                std::string_view title, const GoalOccurrenceDispatchReceipt &receipt,
                const OperationContext &operation) {
                return host->start_task(
                    [&](std::string_view goal, const OperationContext &context) {
                        return (*recurring)(goal, receipt, context);
                    },
                    title, operation);
            };
        }
    }
    if (scan_one_shot && limits.recover_interrupted) {
        options.recover_interrupted =
            [host, store, events, start = options.start_task,
             recovery = *limits.recover_interrupted](const GoalDispatchKey &key,
                                                     const GoalDispatchSubmission &expected,
                                                     const OperationContext &operation) {
                return host->recover_interrupted(*store, *events, recovery, start, key, expected,
                                                 operation);
            };
    }
    if (scan_occurrences && limits.recover_interrupted &&
        (options.start_task || options.start_occurrence ||
         limits.recover_interrupted->start_occurrence_continuation)) {
        options.recover_occurrence =
            [host, store, events, start = options.start_task,
             start_occurrence = options.start_occurrence, recovery = limits.recover_interrupted](
                const GoalOccurrenceDispatchReceipt &receipt, const OperationContext &operation) {
                return host->recover_occurrence(*store, *events, *recovery, start, start_occurrence,
                                                receipt, operation);
            };
    }
    if (limits.recover_recurring_only || options.recover_occurrence ||
        limits.find_occurrence_completion_source) {
        options.reconcile_occurrence_completion =
            [host, store, events, find = std::move(limits.find_occurrence_completion_source),
             verify = std::move(limits.verify_occurrence_completion_source)](
                const GoalOccurrenceDispatchReceipt &receipt, const OperationContext &operation) {
                return host->reconcile_occurrence_completion(*store, *events, receipt, operation,
                                                             find, verify);
            };
    }
    if (limits.recover_recurring_only)
        return GoalDispatchPoller::start(executor, std::move(store), owner, {}, std::move(options));

    const auto before_prepare = [host](const auto &, const OperationContext &operation) {
        return host->before_prepare(operation);
    };
    const auto reconcile = [host](const auto &, const OperationContext &operation) {
        return host->reconcile(operation);
    };
    options.before_prepare = before_prepare;
    options.reconcile_submission = reconcile;
    RecurringGoalDispatchSubmitter recurring;
    if (limits.dispatch_recurring) {
        options.before_prepare_occurrence = before_prepare;
        options.reconcile_recurring_submission = reconcile;
        recurring = [host](const RecurringPlanRecord &plan, const GoalOccurrenceDispatchKey &key,
                           const OperationContext &operation) -> Result<GoalDispatchSubmission> {
            const auto &occurrence = key.occurrence;
            if (!plan.definition || plan.key != occurrence.plan ||
                plan.revision != occurrence.plan_revision ||
                plan.next_at != occurrence.scheduled_at || key.operation != operation.operation)
                return dispatch_error(ErrorCode::InvalidArgument,
                                      "recurring goal dispatch binding disagrees");
            return host->submit(plan.definition->title, operation);
        };
    }
    return GoalDispatchPoller::start(
        executor, std::move(store), owner,
        [host](const GoalRecord &goal, const GoalDispatchKey &key,
               const OperationContext &operation) -> Result<GoalDispatchSubmission> {
            if (!goal.definition || goal.key != key.goal || goal.revision != key.revision ||
                key.operation != operation.operation)
                return dispatch_error(ErrorCode::InvalidArgument,
                                      "goal dispatch binding disagrees");
            return host->submit(goal.definition->title, operation);
        },
        std::move(options), std::move(recurring));
}

} // namespace mira
