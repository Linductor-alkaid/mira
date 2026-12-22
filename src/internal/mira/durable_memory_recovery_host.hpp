#pragma once

#include <mira/goal_commitment_recording.hpp>
#include <mira/goal_dispatch_poller.hpp>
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
    std::vector<WorldFactHostRecoveryConfig> additional_world{};
};

struct DurableGoalDispatchConfig final {
    MiraRuntime &runtime;
    SessionId session;
    GoalDispatchPrincipalProvider authorize;
    CoordinatedGoalDispatchOptions options{};
};

struct DurableMemoryRecoveryStatus final {
    MemoryRecoveryHostStatus memory;
    GoalCommitmentPollerStatus commitment;
    std::optional<GoalDispatchPollerStatus> dispatch;
};

// Owns recovery consumers and optional due-goal dispatch using one event
// store and Executor. Borrowed dependencies must outlive the owner. Use one
// commitment consumer per binding.
class DurableMemoryRecoveryHost final {
  public:
    [[nodiscard]] static Result<std::unique_ptr<DurableMemoryRecoveryHost>>
    start(kairo::Executor &executor, InteractionCoordinator &coordinator, WorkflowRuntime &workflow,
          IEventStore &events, IMemory &world_memory, const SkillPublicationRegistry &skills,
          SqliteGoalStore &goals, DurableMemoryRecoveryConfig config);

    // Bind an open session and use the same event store as the coordinator.
    // Due work requires a task starter. Execution requires an autonomous session.
    // Dispatch uses the commitment owner.
    [[nodiscard]] static Result<std::unique_ptr<DurableMemoryRecoveryHost>>
    start_with_dispatch(kairo::Executor &executor, InteractionCoordinator &coordinator,
                        WorkflowRuntime &workflow, std::shared_ptr<IEventStore> events,
                        IMemory &world_memory, const SkillPublicationRegistry &skills,
                        std::shared_ptr<SqliteGoalStore> goals, DurableMemoryRecoveryConfig config,
                        DurableGoalDispatchConfig dispatch);

    [[nodiscard]] DurableMemoryRecoveryStatus status() const;
    // Close from the external owner. Dispatch drains first and waits for its
    // callbacks to exit. timeout_per_path applies to each recovery consumer.
    // Every path is attempted. Keep dependencies alive until all paths drain.
    [[nodiscard]] Result<void>
    close(std::chrono::milliseconds timeout_per_path = std::chrono::seconds{5});

  private:
    DurableMemoryRecoveryHost(std::unique_ptr<MemoryRecoveryHost> memory,
                              std::unique_ptr<GoalCommitmentPoller> commitment);
    // Retain shared stores through destruction of every consumer.
    std::shared_ptr<IEventStore> events_;
    std::shared_ptr<SqliteGoalStore> goals_;
    std::unique_ptr<MemoryRecoveryHost> memory_;
    std::unique_ptr<GoalCommitmentPoller> commitment_;
    std::unique_ptr<GoalDispatchPoller> dispatch_;
};

} // namespace mira
