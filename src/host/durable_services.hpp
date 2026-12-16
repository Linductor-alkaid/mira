#pragma once

#include <mira/interaction_coordinator.hpp>
#include <mira/managed_conversation.hpp>
#include <mira/memory_agent.hpp>
#include <mira/model_gateway.hpp>
#include <mira/sqlite_conversation_index.hpp>
#include <mira/sqlite_memory_store.hpp>
#include <mira/sqlite_social_directory.hpp>
#include <mira/state_store.hpp>

namespace mira::host_detail {

struct SessionBinding {
    ConversationRoute route;
    SessionId session;
    // Recovery requires a fresh dispatch lease after every restart.
    SessionId dispatch{};
    std::unique_ptr<ModelGateway> due_gateway{};
};

Result<SessionId> conversation_session(const std::filesystem::path &, const PrincipalContext &,
                                       bool require_existing = false);
Result<void> retire_session(const std::filesystem::path &, const PrincipalContext &, SessionId);

// Shared by ManagedConversation and offline maintenance. The external executor
// outlives this owner. Resuming erasure does not reopen a deleted session.
struct DurableServices {
    RuntimeId runtime_id = RuntimeId::generate();
    MiraRuntime runtime;
    AgentPersonaCatalog personas;
    std::unique_ptr<ModelGateway> gateway;
    std::vector<SessionBinding> bindings;
    std::shared_ptr<FileEventStore> events;
    std::shared_ptr<SqliteMemoryStore> memory;
    std::unique_ptr<SqliteSocialDirectory> social;
    std::shared_ptr<SqliteCheckpointStore> checkpoints;
    std::shared_ptr<SqliteConversationIndex> index;
    std::shared_ptr<MemoryAgentService> service;
    std::unique_ptr<InteractionCoordinator> coordinator;
    bool closed = false;

    ~DurableServices();
    Result<void> initialize(kairo::Executor &, const std::filesystem::path &,
                            const std::shared_ptr<IEnvironment> &, bool dispatch_only = false);
    Result<void> close();
    Result<void> bind_persona(TenantId, AgentPersonaConfiguration);
};

std::unique_ptr<ModelGateway> make_gateway(kairo::Executor &, std::shared_ptr<IModelProvider>,
                                           std::chrono::minutes);
} // namespace mira::host_detail

namespace mira {
struct ManagedConversation::OwnedServices final : host_detail::DurableServices {
    std::optional<ManagedToolBinding> tools;
    std::shared_ptr<IEnvironment> environment;
};
} // namespace mira
