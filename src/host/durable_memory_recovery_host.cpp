#include <mira/durable_memory_recovery_host.hpp>

#include <utility>

namespace mira {

DurableMemoryRecoveryHost::DurableMemoryRecoveryHost(
    std::unique_ptr<MemoryRecoveryHost> memory, std::unique_ptr<GoalCommitmentPoller> commitment)
    : memory_(std::move(memory)), commitment_(std::move(commitment)) {}

Result<std::unique_ptr<DurableMemoryRecoveryHost>>
DurableMemoryRecoveryHost::start(kairo::Executor &executor, InteractionCoordinator &coordinator,
                                 WorkflowRuntime &workflow, IEventStore &events,
                                 IMemory &world_memory, const SkillPublicationRegistry &skills,
                                 SqliteGoalStore &goals, DurableMemoryRecoveryConfig config) {
    auto memory = MemoryRecoveryHost::start(executor, coordinator, workflow, events, world_memory,
                                            skills, std::move(config.record),
                                            std::move(config.skill), std::move(config.world));
    if (!memory)
        return memory.error();
    auto &source = config.commitment;
    auto commitment = GoalCommitmentPoller::start_discovering(
        executor, goals, events, source.binding, std::move(source.authorize),
        std::move(source.classify), std::move(source.observe), source.options);
    if (!commitment)
        return commitment.error(); // The already started consumers drain on destruction.
    return std::unique_ptr<DurableMemoryRecoveryHost>{
        new DurableMemoryRecoveryHost(std::move(memory).value(), std::move(commitment).value())};
}

DurableMemoryRecoveryStatus DurableMemoryRecoveryHost::status() const {
    return {memory_->status(), commitment_->status()};
}

Result<void> DurableMemoryRecoveryHost::close(std::chrono::milliseconds timeout_per_path) {
    const auto commitment = commitment_->close(timeout_per_path);
    auto memory = memory_->close(timeout_per_path);
    if (!commitment)
        return commitment.error();
    return memory;
}

} // namespace mira
