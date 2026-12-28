#pragma once

#include <mira/managed_conversation.hpp>
#include <mira/runtime.hpp>
#include <mira/sqlite_goal_store.hpp>
#include <mira/sqlite_memory_store.hpp>

#include <map>
#include <mutex>

namespace mira {

[[nodiscard]] Error service_error(ErrorCode code, std::string message);

// Private to the managed service. Destroy the borrowing Runtime before closing
// storage: the commitment service borrows goals, and memory borrows artifacts.
struct ServiceStorage final {
    RuntimeId runtime_id;
    PrincipalContext principal;
    std::unique_ptr<SqliteGoalStore> goals;
    std::shared_ptr<FileArtifactStore> artifacts;
    std::shared_ptr<SqliteMemoryStore> memory;
    std::shared_ptr<FileEventStore> events;
    std::size_t pending_limit;
    // Derived from the deployment log under the intake lock, never a second queue.
    struct PendingInput {
        SessionSequence order;
        EventId id;
        ArtifactDescriptor original;
    };
    SessionSequence scanned_through = 0;
    std::map<std::string, PendingInput> pending{};
    std::unique_ptr<std::timed_mutex> intake = std::make_unique<std::timed_mutex>();

    [[nodiscard]] static Result<ServiceStorage> open(const ServiceConfig &config);
    [[nodiscard]] AgentRoleRuntimeConfig role_config() const;
    [[nodiscard]] TaskAgentRuntimeConfig task_config() const;
    [[nodiscard]] MemoryAgentRuntimeConfig memory_config() const;
    [[nodiscard]] Result<std::vector<ExternalAgentMessage>> unstarted_inputs();
    [[nodiscard]] IntakeReceipt receive(const ServiceConfig &config, MiraRuntime &runtime,
                                        const InboundMessage &message, const HostWait &wait);
    [[nodiscard]] Result<void> close();

  private:
    [[nodiscard]] Result<void> refresh_pending();
};

// One deployment binding. Configure memory and tasks before resuming role schedules.
struct ServiceAgents final {
    AgentRoleRuntimeConfig roles;
    TaskAgentRuntimeConfig tasks;
    MemoryAgentRuntimeConfig memory;
    std::vector<ExternalAgentMessage> unstarted;

    [[nodiscard]] static Result<ServiceAgents> assemble(const ServiceConfig &config,
                                                        ServiceStorage &storage);
    [[nodiscard]] Result<void> configure(MiraRuntime &runtime) &&;
};

} // namespace mira
