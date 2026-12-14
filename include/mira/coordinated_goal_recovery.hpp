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
    RequiredComponents verification_components{};
};

struct CoordinatedGoalRecoveryReport final {
    GoalDispatchReceipt dispatch;
    RecoveryOutcome recovery;
    // Fresh verification observation for a nonterminal task with history.
    std::optional<Observation> observation;
};

// Confirms the outcome of the pending verification and all listed effects
// against the fresh observation. False leaves them pending.
using CoordinatedGoalRecoveryVerifier =
    std::function<Result<bool>(const CoordinatedGoalRecoveryReport &, const OperationContext &)>;

// Run from an Executor-managed host operation with a deadline. The host stops
// the old producer and binds the environment and stores of the original task.
// This evaluation grants no execution permission and resolves no side effects.
[[nodiscard]] Result<CoordinatedGoalRecoveryReport>
evaluate_coordinated_goal_recovery(const CoordinatedGoalRecoveryHost &, const GoalDispatchKey &,
                                   const GoalDispatchPrincipalProvider &, const OperationContext &,
                                   RecoveryPolicy = {});

struct CoordinatedOccurrenceRecoveryReport final {
    GoalOccurrenceDispatchReceipt dispatch;
    RecoveryOutcome recovery;
    std::optional<Observation> observation;
};

// Same host and execution requirements as one-shot recovery. The dispatch
// must belong to the current active plan revision, even if startup recovery
// has already closed the occurrence. This call only evaluates recovery.
[[nodiscard]] Result<CoordinatedOccurrenceRecoveryReport> evaluate_coordinated_occurrence_recovery(
    const CoordinatedGoalRecoveryHost &, const GoalOccurrenceDispatchKey &,
    const GoalDispatchPrincipalProvider &, const OperationContext &, RecoveryPolicy = {});

// Runs a fresh recovery evaluation. A satisfied verdict is committed to the
// original task stream with the host event writer's runtime ID. The returned
// checkpoint reports accepted evidence in recovery_verification_sequence.
[[nodiscard]] Result<CoordinatedGoalRecoveryReport>
verify_coordinated_goal_recovery(const CoordinatedGoalRecoveryHost &, RuntimeId,
                                 const GoalDispatchKey &, const GoalDispatchPrincipalProvider &,
                                 const CoordinatedGoalRecoveryVerifier &, const OperationContext &,
                                 RecoveryPolicy = {});

// Confirms the pending verification and all listed effects against the fresh
// observation. False leaves them pending.
using CoordinatedOccurrenceRecoveryVerifier = std::function<Result<bool>(
    const CoordinatedOccurrenceRecoveryReport &, const OperationContext &)>;

// Uses the original occurrence task stream and the current writer's runtime
// ID. The accepted witness is in the returned checkpoint, as for one-shot goals.
[[nodiscard]] Result<CoordinatedOccurrenceRecoveryReport> verify_coordinated_occurrence_recovery(
    const CoordinatedGoalRecoveryHost &, RuntimeId, const GoalOccurrenceDispatchKey &,
    const GoalDispatchPrincipalProvider &, const CoordinatedOccurrenceRecoveryVerifier &,
    const OperationContext &, RecoveryPolicy = {});

struct CoordinatedGoalContinuation final {
    GoalDispatchReceipt dispatch;
    TaskCheckpoint source_checkpoint;
};

// The callback receives the switched dispatch and context for the successor.
// The host owns the execution loop and handles any failure reported to the poller.
// A new Runtime can redeliver a successor with no task events. The host must
// retire the old producer and journal effects in that task stream before execution.
struct CoordinatedOccurrenceContinuation;

// Classifies the durable prefix of a lost one-shot task. A true verdict allows
// a fresh execution only if the prefix proves no external effect could have
// started. The coordinator checks twice around admission and separately checks
// the original identity and current authorization.
using GoalEvaluationRestartCheck =
    std::function<Result<bool>(const GoalDispatchReceipt &, const OperationContext &)>;

struct CoordinatedGoalAutomaticRecovery final {
    RuntimeId runtime;
    std::shared_ptr<ICheckpointStore> checkpoints;
    std::shared_ptr<IEnvironment> environment;
    RequiredComponents verification_components{};
    CoordinatedGoalRecoveryVerifier verify;
    std::function<Result<void>(const CoordinatedGoalContinuation &, const OperationContext &)>
        start_continuation;
    RecoveryPolicy policy{};
    // Optional handoff for a new or reissued recurring continuation with its source checkpoint.
    std::function<Result<void>(const CoordinatedOccurrenceContinuation &, const OperationContext &)>
        start_occurrence_continuation = {};
    // Optional verifier for recurring tasks lost after recording execution history.
    // Used with start_occurrence_continuation. A false result keeps the current binding.
    CoordinatedOccurrenceRecoveryVerifier verify_occurrence = {};
    // When set, one-shot recovery uses restart through start_task. The host
    // classifies tasks with events. A false verdict retains the original binding.
    GoalEvaluationRestartCheck can_restart_evaluation = {};
};

// Admit or reconcile a fresh task in the target session after durable verification.
// The host serializes recovery for the goal and starts execution after this returns.
[[nodiscard]] Result<CoordinatedGoalContinuation>
continue_coordinated_goal_recovery(const CoordinatedGoalRecoveryHost &, const GoalDispatchKey &,
                                   SessionId target, const GoalDispatchPrincipalProvider &,
                                   const OperationContext &, RecoveryPolicy = {});

struct CoordinatedOccurrenceContinuation final {
    GoalOccurrenceDispatchReceipt dispatch;
    TaskCheckpoint source_checkpoint;
};

// The host stops the old producer and serializes recovery for the occurrence.
// Execute the successor only after the returned dispatch has been committed.
[[nodiscard]] Result<CoordinatedOccurrenceContinuation> continue_coordinated_occurrence_recovery(
    const CoordinatedGoalRecoveryHost &, const GoalOccurrenceDispatchKey &, SessionId target,
    const GoalDispatchPrincipalProvider &, const OperationContext &, RecoveryPolicy = {});

} // namespace mira
