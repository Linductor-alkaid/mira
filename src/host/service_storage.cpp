#include "service_storage.hpp"

#include <mira/sqlite_commitment_service.hpp>

#include <kairo/executor.hpp>

namespace mira {
namespace {
Error storage_error(ErrorCode code, const char *message) {
    Error error;
    error.code = code;
    error.domain = "mira.service";
    error.safe_message = message;
    return error;
}
} // namespace

Result<ServiceStorage> ServiceStorage::open(const ServiceConfig &config) {
    if (config.data_directory.empty() || config.agent_id.is_nil() || !config.memory_bytes)
        return storage_error(ErrorCode::InvalidArgument,
                             "service storage requires a directory, agent ID and memory budget");
    const auto status = config.executor.get_completion_status();
    if (!status.is_initialized || !status.is_running)
        return storage_error(ErrorCode::InvalidState,
                             "service storage requires a running Executor");

    const auto root = config.data_directory / config.agent_id.to_string();
    SqliteMemoryStoreOptions memory_options;
    memory_options.path = root / "memory.db";
    memory_options.max_storage_bytes = config.memory_bytes;
    if (auto valid = memory_options.validate(); !valid)
        return valid.error();
    std::error_code ec;
    std::filesystem::create_directories(root, ec);
    if (ec)
        return storage_error(ErrorCode::Unavailable, "cannot create service storage directory");

    // Take the existing exclusive SQLite owner before recovering any shared file.
    SqliteGoalStoreOptions goal_options;
    goal_options.path = root / "goals.db";
    auto goals = SqliteGoalStore::open(config.executor, std::move(goal_options));
    if (!goals)
        return goals.error();
    auto artifacts = std::make_shared<FileArtifactStore>(root / "artifacts");
    if (auto ready = artifacts->recover_for_write(); !ready)
        return ready.error();
    auto memory =
        SqliteMemoryStore::open(config.executor, std::move(memory_options), artifacts.get());
    if (!memory)
        return memory.error();
    // The log is indexed in memory. Bound its bytes, not the number of events.
    auto events = std::make_shared<FileEventStore>(root / "events", 0, config.memory_bytes);
    // flush also recovers the log and rejects a read-only recovery result.
    if (auto ready = events->flush(Durability::ProcessCrash); !ready)
        return ready.error();

    // These are storage scopes, not a route, authenticated person or grant.
    PrincipalContext principal;
    principal.tenant_id = TenantId{config.agent_id};
    principal.user_id = UserId{config.agent_id};
    principal.identity_version = 1;
    return ServiceStorage{RuntimeId{config.agent_id}, std::move(principal),
                          std::move(goals).value(),   std::move(artifacts),
                          std::move(memory).value(),  std::move(events)};
}

AgentRoleRuntimeConfig ServiceStorage::role_config() const {
    AgentRoleRuntimeConfig config(events);
    config.commitments = SqliteCommitmentService::for_deployment(*goals);
    return config;
}

TaskAgentRuntimeConfig ServiceStorage::task_config() const {
    TaskAgentRuntimeConfig config;
    config.events = events;
    config.artifacts = artifacts;
    return config;
}

MemoryAgentRuntimeConfig ServiceStorage::memory_config() const {
    MemoryAgentRuntimeConfig config;
    config.events = events;
    config.memory = memory;
    config.service.durable_record_pages = true;
    return config;
}

Result<void> ServiceStorage::close() {
    if (!goals)
        return {};
    if (auto flushed = events->flush(Durability::ProcessCrash); !flushed)
        return flushed.error();
    if (auto closed = memory->close(); !closed)
        return closed.error();
    if (auto closed = goals->close(); !closed)
        return closed.error();
    // StoreChannel::close drains the worker; the stores own the SQLite handles.
    events.reset();
    memory.reset();
    artifacts.reset();
    goals.reset();
    return {};
}

} // namespace mira
