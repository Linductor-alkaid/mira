#pragma once

#include <mira/goal_dispatch_poller.hpp>
#include <mira/runtime.hpp>

namespace mira {

struct CoordinatedGoalRecoveryHost;
struct CoordinatedGoalContinuation;
struct RecoveryPolicy;

namespace storage {

Result<GoalDispatchSubmission> submit_coordinated_goal_task(MiraRuntime &, InteractionCoordinator &,
                                                            SessionId, const PrincipalContext &,
                                                            TaskSpec, const OperationContext &);

Result<std::optional<CoordinatedGoalContinuation>>
redeliver_unstarted_goal(const CoordinatedGoalRecoveryHost &, const GoalDispatchKey &, SessionId,
                         const GoalDispatchPrincipalProvider &, const OperationContext &,
                         RecoveryPolicy);

Result<std::optional<GoalDispatchReceipt>>
redeliver_unstarted_dispatch(const CoordinatedGoalRecoveryHost &, const GoalDispatchKey &,
                             SessionId, const GoalDispatchPrincipalProvider &,
                             const OperationContext &);

} // namespace storage
} // namespace mira
