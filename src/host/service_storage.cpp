#include "service_storage.hpp"

#include <mira/sqlite_commitment_service.hpp>

#include <kairo/executor.hpp>

#include <algorithm>

namespace mira {
namespace {
Error service_error(ErrorCode code, std::string message) {
    Error error;
    error.code = code;
    error.domain = "mira.service";
    error.safe_message = std::move(message);
    return error;
}
} // namespace

Result<ServiceStorage> ServiceStorage::open(const ServiceConfig &config) {
    if (config.data_directory.empty() || config.agent_id.is_nil() || !config.memory_bytes)
        return service_error(ErrorCode::InvalidArgument,
                             "service storage requires a directory, agent ID and memory budget");
    const auto status = config.executor.get_completion_status();
    if (!status.is_initialized || !status.is_running)
        return service_error(ErrorCode::InvalidState,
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
        return service_error(ErrorCode::Unavailable, "cannot create service storage directory");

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

Result<ServiceAgents> ServiceAgents::assemble(const ServiceConfig &config,
                                              const ServiceStorage &storage) {
    if (!config.create_model)
        return service_error(ErrorCode::InvalidArgument, "service requires a model factory");
    auto factory = std::make_shared<const ModelProviderFactory>(config.create_model);
    ModelProviderFactory create = [factory]() -> Result<std::shared_ptr<IModelProvider>> {
        try {
            auto provider = (*factory)();
            if (!provider)
                return provider.error();
            if (!provider.value() || provider.value().use_count() != 1)
                return service_error(ErrorCode::InvalidArgument,
                                     "model factory must return a fresh provider");
            return provider;
        } catch (...) {
            return service_error(ErrorCode::Unavailable, "model factory failed");
        }
    };
    auto initial = create();
    if (!initial)
        return initial.error();
    auto profile = std::make_shared<const ModelProfile>(initial.value()->profile());
    if (auto valid = profile->validate(); !valid)
        return valid.error();
    RouteQuery needs;
    needs.needs_tools = true;
    needs.required_tools = 1;
    needs.needs_strict_schema = true;
    if (auto missing = profile_mismatches(*profile, needs); !missing.empty())
        return service_error(ErrorCode::UnsupportedCapability, missing.front());

    ServiceAgents agents{storage.role_config(), storage.task_config(), storage.memory_config()};
    auto &loop = agents.roles.loop;
    loop.router.register_profile(profile);
    agents.tasks.router = loop.router;
    loop.profile = agents.tasks.profile = profile->id;
    loop.create_provider = agents.tasks.create_provider = create;
    loop.tools = agents.tasks.tools = std::make_shared<BuiltinToolRegistry>();
    auto &memory = agents.memory.model.emplace();
    memory.model = *profile;
    memory.create_provider = std::move(create);
    memory.max_output_tokens =
        std::min(memory.max_output_tokens, profile->capabilities.limits.max_output_tokens);
    return agents;
}

Result<void> ServiceAgents::configure(MiraRuntime &runtime) && {
    if (auto ready = runtime.configure_memory_agent_service(std::move(memory)); !ready)
        return ready.error();
    if (auto ready = runtime.configure_task_agent_runtime(std::move(tasks)); !ready)
        return ready.error();
    return runtime.configure_agent_role_runtime(std::move(roles));
}

} // namespace mira
