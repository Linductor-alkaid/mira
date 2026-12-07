#pragma once

#include <mira/environment.hpp>
#include <mira/goal_dispatch_poller.hpp>
#include <mira/task_recovery.hpp>

namespace mira {

struct CoordinatedGoalRecoveryHost final {
    SqliteGoalStore &goals;
    MiraRuntime &runtime;
    InteractionCoordinator &coordinator;
    IEventStore &events;
    ICheckpointStore &checkpoints;
    IEnvironment &environment;
};

struct CoordinatedGoalRecoveryReport final {
    GoalDispatchReceipt dispatch;
    RecoveryOutcome recovery;
    // Fresh verification observation for a nonterminal task with history.
    std::optional<Observation> observation;
};

// Run from an Executor-managed host operation with a deadline. The host stops
// the old producer and binds the environment and stores of the original task.
// This evaluation grants no execution permission and resolves no side effects.
[[nodiscard]] Result<CoordinatedGoalRecoveryReport>
evaluate_coordinated_goal_recovery(const CoordinatedGoalRecoveryHost &, const GoalDispatchKey &,
                                   const GoalDispatchPrincipalProvider &, const OperationContext &,
                                   RecoveryPolicy = {});

} // namespace mira
