#pragma once

#include <mira/coordinated_goal_recovery.hpp>
#include <mira/runtime.hpp>

namespace mira {

struct CoordinatedGoalRecoveryHost;
struct CoordinatedGoalContinuation;
struct CoordinatedOccurrenceContinuation;
struct RecoveryPolicy;
struct RecoveryOutcome;

namespace storage {

bool has_current_verification(const RecoveryOutcome &);
OperationId goal_successor_operation(std::string_view domain, OperationId, SessionId);
Result<bool> has_goal_task_history(IEventStore &, const GoalDispatchSubmission &);

Result<GoalDispatchSubmission> submit_coordinated_goal_task(MiraRuntime &, InteractionCoordinator &,
                                                            SessionId, const PrincipalContext &,
                                                            TaskSpec, const OperationContext &);

Result<std::optional<CoordinatedGoalContinuation>>
redeliver_unstarted_goal(const CoordinatedGoalRecoveryHost &, const GoalDispatchKey &, SessionId,
                         const GoalDispatchPrincipalProvider &, const OperationContext &,
                         RecoveryPolicy);

Result<std::optional<CoordinatedOccurrenceContinuation>> redeliver_unstarted_occurrence(
    const CoordinatedGoalRecoveryHost &, const GoalOccurrenceDispatchKey &, SessionId,
    const GoalDispatchPrincipalProvider &, const OperationContext &, RecoveryPolicy);

Result<std::optional<GoalDispatchReceipt>>
redeliver_unstarted_dispatch(const CoordinatedGoalRecoveryHost &, const GoalDispatchKey &,
                             SessionId, const GoalDispatchPrincipalProvider &,
                             const OperationContext &, const GoalEvaluationRestartCheck &);

} // namespace storage
} // namespace mira
