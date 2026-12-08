#pragma once

#include <mira/goal_commitment_recording.hpp>
#include <mira/memory_recovery_host.hpp>

namespace mira {

struct GoalCommitmentHostRecoveryConfig final {
    GoalCommitmentBinding binding;
    GoalCommitmentAuthorizer authorize;
    GoalCommitmentClassifier classify;
    GoalCommitmentObserver observe{};
    GoalCommitmentPollerOptions options{};
};

struct DurableMemoryRecoveryConfig final {
    SettledRecordRecoveryConfig record;
    SkillHintHostRecoveryConfig skill;
    WorldFactHostRecoveryConfig world;
    GoalCommitmentHostRecoveryConfig commitment;
};

struct DurableMemoryRecoveryStatus final {
    MemoryRecoveryHostStatus memory;
    GoalCommitmentPollerStatus commitment;
};

// Owns four recovery consumers using one event store and Executor. Borrowed
// dependencies must outlive the owner. Use one commitment consumer per binding.
class DurableMemoryRecoveryHost final {
  public:
    [[nodiscard]] static Result<std::unique_ptr<DurableMemoryRecoveryHost>>
    start(kairo::Executor &executor, InteractionCoordinator &coordinator, WorkflowRuntime &workflow,
          IEventStore &events, IMemory &world_memory, const SkillPublicationRegistry &skills,
          SqliteGoalStore &goals, DurableMemoryRecoveryConfig config);

    [[nodiscard]] DurableMemoryRecoveryStatus status() const;
    // Close from the external owner. Every path is attempted even if an earlier
    // one times out. Keep dependencies alive and retry until all paths drain.
    [[nodiscard]] Result<void>
    close(std::chrono::milliseconds timeout_per_path = std::chrono::seconds{5});

  private:
    DurableMemoryRecoveryHost(std::unique_ptr<MemoryRecoveryHost> memory,
                              std::unique_ptr<GoalCommitmentPoller> commitment);
    std::unique_ptr<MemoryRecoveryHost> memory_;
    std::unique_ptr<GoalCommitmentPoller> commitment_;
};

} // namespace mira
