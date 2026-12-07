#include <mira/memory_recovery_host.hpp>

#include <utility>

namespace mira {

Result<std::unique_ptr<MemoryRecoveryHost>>
MemoryRecoveryHost::start(kairo::Executor &executor, InteractionCoordinator &coordinator,
                          WorkflowRuntime &workflow, IEventStore &events, IMemory &world_memory,
                          const SkillPublicationRegistry &skills,
                          SettledRecordRecoveryConfig record, SkillHintHostRecoveryConfig skill,
                          WorldFactHostRecoveryConfig world) {
    auto host = std::unique_ptr<MemoryRecoveryHost>{new MemoryRecoveryHost};
    auto record_poller = SettledMemoryRecoveryPoller::start(
        executor, coordinator, record.owner, std::move(record.authorize), std::move(record.observe),
        record.options);
    if (!record_poller)
        return record_poller.error();
    host->record_ = std::move(record_poller).value();

    auto skill_poller = SkillHintRecoveryPoller::start(
        executor, workflow, events, skills, std::move(skill.authorize), std::move(skill.provide),
        std::move(skill.observe), skill.options);
    if (!skill_poller)
        return skill_poller.error();
    host->skill_ = std::move(skill_poller).value();

    auto world_poller = [&]() -> Result<std::unique_ptr<WorldFactRecoveryPoller>> {
        if (world.discover_sessions && world.session.is_nil())
            return WorldFactRecoveryPoller::start_discovering(
                executor, world_memory, events, std::move(world.binding),
                std::move(world.authorize), std::move(world.acquire), std::move(world.observe),
                world.options);
        if (world.discover_sessions) {
            Error error;
            error.code = ErrorCode::InvalidArgument;
            error.domain = "mira.world_fact.recovery";
            error.safe_message = "world fact discovery must not specify a session";
            return error;
        }
        return WorldFactRecoveryPoller::start(executor, world_memory, events, world.session,
                                              std::move(world.binding), std::move(world.authorize),
                                              std::move(world.acquire), std::move(world.observe),
                                              world.options);
    }();
    if (!world_poller)
        return world_poller.error();
    host->world_ = std::move(world_poller).value();
    return host;
}

MemoryRecoveryHostStatus MemoryRecoveryHost::status() const {
    return {record_->status(), skill_->status(), world_->status()};
}

Result<void> MemoryRecoveryHost::close(std::chrono::milliseconds timeout_per_path) {
    const auto world = world_->close(timeout_per_path);
    const auto skill = skill_->close(timeout_per_path);
    auto record = record_->close(timeout_per_path);
    if (!world)
        return world.error();
    if (!skill)
        return skill.error();
    return record;
}

} // namespace mira
