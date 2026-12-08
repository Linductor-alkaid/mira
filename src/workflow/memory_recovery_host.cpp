#include <mira/memory_recovery_host.hpp>

#include <utility>

namespace mira {
namespace {

Error world_config_error(const char *message) {
    Error error;
    error.code = ErrorCode::InvalidArgument;
    error.domain = "mira.world_fact.recovery";
    error.safe_message = message;
    return error;
}

bool overlaps(const WorldFactHostRecoveryConfig &left, const WorldFactHostRecoveryConfig &right) {
    const auto &a = left.binding;
    const auto &b = right.binding;
    return a.verified_scope == b.verified_scope && a.verified_key == b.verified_key &&
           a.world_scope == b.world_scope && a.property == b.property &&
           (a.runtime == b.runtime || a.runtime.is_nil() || b.runtime.is_nil()) &&
           (left.discover_sessions || right.discover_sessions || left.session == right.session);
}

} // namespace

Result<std::unique_ptr<MemoryRecoveryHost>> MemoryRecoveryHost::start(
    kairo::Executor &executor, InteractionCoordinator &coordinator, WorkflowRuntime &workflow,
    IEventStore &events, IMemory &world_memory, const SkillPublicationRegistry &skills,
    SettledRecordRecoveryConfig record, SkillHintHostRecoveryConfig skill,
    WorldFactHostRecoveryConfig world, std::vector<WorldFactHostRecoveryConfig> additional_world) {
    additional_world.insert(additional_world.begin(), std::move(world));
    for (auto mapping = additional_world.cbegin(); mapping != additional_world.cend(); ++mapping) {
        if (mapping->discover_sessions != mapping->session.is_nil())
            return world_config_error("world fact recovery needs discovery or a concrete session");
        for (auto previous = additional_world.cbegin(); previous != mapping; ++previous)
            if (overlaps(*previous, *mapping))
                return world_config_error("world fact recovery mappings overlap");
    }

    auto host = std::unique_ptr<MemoryRecoveryHost>{new MemoryRecoveryHost};
    host->world_.reserve(additional_world.size());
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

    for (auto &mapping : additional_world) {
        auto poller =
            mapping.discover_sessions
                ? WorldFactRecoveryPoller::start_discovering(
                      executor, world_memory, events, std::move(mapping.binding),
                      std::move(mapping.authorize), std::move(mapping.acquire),
                      std::move(mapping.observe), mapping.options)
                : WorldFactRecoveryPoller::start(
                      executor, world_memory, events, mapping.session, std::move(mapping.binding),
                      std::move(mapping.authorize), std::move(mapping.acquire),
                      std::move(mapping.observe), mapping.options);
        if (!poller)
            return poller.error();
        host->world_.push_back(std::move(poller).value());
    }
    return host;
}

MemoryRecoveryHostStatus MemoryRecoveryHost::status() const {
    MemoryRecoveryHostStatus result{record_->status(), skill_->status(), world_.front()->status()};
    result.additional_world.reserve(world_.size() - 1);
    for (std::size_t index = 1; index < world_.size(); ++index)
        result.additional_world.push_back(world_[index]->status());
    return result;
}

Result<void> MemoryRecoveryHost::close(std::chrono::milliseconds timeout_per_path) {
    Result<void> first_error;
    const auto keep_error = [&](Result<void> result) {
        if (first_error && !result)
            first_error = std::move(result);
    };
    for (auto mapping = world_.rbegin(); mapping != world_.rend(); ++mapping)
        keep_error((*mapping)->close(timeout_per_path));
    keep_error(skill_->close(timeout_per_path));
    keep_error(record_->close(timeout_per_path));
    return first_error;
}

} // namespace mira
