#pragma once

#include <mira/core_contracts.hpp>
#include <mira/event_store.hpp>
#include <mira/task_checkpoint.hpp>

#include <cstdint>
#include <vector>

namespace mira {

struct OperationContext;

// ---------------------------------------------------------------------------
// Crash recovery planning (M4-08)
// ---------------------------------------------------------------------------

enum class RecoveryAction : std::uint8_t {
    ResumeObserving, // Default non-terminal resume state.
    ResumeVerifying, // Dispatch started or completed without verification.
    AlreadyTerminal, // The durable log already settled the task; never revive.
    NoState,         // No checkpoint and no events for the task.
};

[[nodiscard]] std::string recovery_action_name(RecoveryAction action);

struct RecoveryOutcome final {
    RecoveryAction action = RecoveryAction::NoState;
    // Effective projection: newest compatible checkpoint plus replayed
    // increments up to the durable sequence.
    std::optional<TaskCheckpoint> checkpoint;
    std::uint64_t durable_sequence = 0;
    std::uint64_t task_epoch = 0;
    std::uint64_t environment_epoch = 0;
    ReducerStats stats;
};

struct RecoveryPolicy final {
    // All scanned session events count, including events of other tasks.
    std::uint64_t max_events_scanned = 1'000'000;
};

// Plans recovery for one task from the durable EventStore and CheckpointStore.
// Pure and synchronous: hosts invoke it from an Executor-managed operation at
// process start (design Context/Memory §12.3).
class RecoveryPlanner final {
  public:
    RecoveryPlanner(IEventStore &events, ICheckpointStore &checkpoints,
                    RecoveryPolicy policy = RecoveryPolicy{});

    [[nodiscard]] Result<RecoveryOutcome> plan(TaskId task, SessionId session,
                                               const Timestamp &now) const;

    // Cooperative checks before/after each bounded read and checkpoint lookup.
    // The storage adapter still owns interruption of its synchronous I/O.
    [[nodiscard]] Result<RecoveryOutcome> plan(TaskId task, SessionId session, const Timestamp &now,
                                               const OperationContext &) const;

  private:
    [[nodiscard]] Result<std::vector<EventEnvelope>>
    read_task_events(TaskId task, SessionId session, const OperationContext *) const;
    [[nodiscard]] Result<RecoveryOutcome> plan_impl(TaskId, SessionId, const Timestamp &,
                                                    const OperationContext *) const;

    IEventStore &events_;
    ICheckpointStore &checkpoints_;
    RecoveryPolicy policy_;
    CheckpointBuilder builder_;
};

} // namespace mira
