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
    auto memory = MemoryRecoveryHost::start(
        executor, coordinator, workflow, events, world_memory, skills, std::move(config.record),
        std::move(config.skill), std::move(config.world), std::move(config.additional_world));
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

Result<std::unique_ptr<DurableMemoryRecoveryHost>> DurableMemoryRecoveryHost::start_with_dispatch(
    kairo::Executor &executor, InteractionCoordinator &coordinator, WorkflowRuntime &workflow,
    std::shared_ptr<IEventStore> events, IMemory &world_memory,
    const SkillPublicationRegistry &skills, std::shared_ptr<SqliteGoalStore> goals,
    DurableMemoryRecoveryConfig config, DurableGoalDispatchConfig dispatch) {
    if (!events || !goals ||
        (!dispatch.options.recover_recurring_only && !dispatch.options.start_task)) {
        Error error;
        error.code = ErrorCode::InvalidArgument;
        error.domain = "mira.durable_memory_recovery_host";
        error.safe_message = "durable goal dispatch needs stores and a task starter for due work";
        return error;
    }
    const auto owner = config.commitment.binding.owner;
    auto recovery = start(executor, coordinator, workflow, *events, world_memory, skills, *goals,
                          std::move(config));
    if (!recovery)
        return recovery.error();
    auto poller = start_coordinated_goal_dispatch(
        executor, goals, owner, dispatch.runtime, coordinator, dispatch.session, events,
        std::move(dispatch.authorize), std::move(dispatch.options));
    if (!poller)
        return poller.error(); // Recovery consumers drain before the store parameters are released.
    recovery.value()->events_ = std::move(events);
    recovery.value()->goals_ = std::move(goals);
    recovery.value()->dispatch_ = std::move(poller).value();
    return recovery;
}

DurableMemoryRecoveryStatus DurableMemoryRecoveryHost::status() const {
    return {memory_->status(), commitment_->status(),
            dispatch_ ? std::optional{dispatch_->status()} : std::nullopt};
}

Result<void> DurableMemoryRecoveryHost::close(std::chrono::milliseconds timeout_per_path) {
    const auto dispatch = dispatch_ ? dispatch_->close() : Result<void>{};
    const auto commitment = commitment_->close(timeout_per_path);
    auto memory = memory_->close(timeout_per_path);
    if (!dispatch)
        return dispatch.error();
    if (!commitment)
        return commitment.error();
    return memory;
}

} // namespace mira
