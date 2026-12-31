#pragma once

#include <mira/managed_conversation.hpp>
#include <mira/runtime.hpp>
#include <mira/sqlite_goal_store.hpp>
#include <mira/sqlite_memory_store.hpp>
#include <mira/sqlite_social_directory.hpp>

#include <map>
#include <mutex>
#include <set>
#include <chrono>

namespace mira {

[[nodiscard]] Result<ArtifactDescriptor> store_original(FileArtifactStore &, std::string_view);
[[nodiscard]] std::string route_digest(const HostRoute &route);
[[nodiscard]] Error service_error(ErrorCode code, std::string message);

// Rebuilt from one snapshot of the role log, not a second durable queue.
struct PendingWork final {
    struct Publication {
        std::string route_digest;
        std::optional<TaskId> task;
        std::optional<GoalVersion> goal{};
    };
    std::map<GoalVersion, GoalDelivery> deliveries;
    std::map<GoalVersion, TaskId> prior_tasks;
    void resolve(const Publication &publication, bool delivered) {
        if (!publication.goal)
            return;
        if (delivered)
            deliveries.at(*publication.goal).delivered = true;
        else
            deliveries.erase(*publication.goal);
    }
    std::vector<ExternalAgentMessage> inputs;
    std::map<OperationId, Publication> publications;
    std::set<EventId> unrecorded_publications; // definite tool or lookup receipts
};

inline constexpr auto accepted_type = "MiraExternalInputAccepted";
inline constexpr auto forgotten_input = "mira.input.forgotten";

// The loop records immediate results; only a later lookup has its own receipt.
struct PublicationResult {
    OperationId operation;
    bool delivered;
};
[[nodiscard]] std::optional<PublicationResult> resolved_publication(const EventPayload &);
struct InjectedInput {
    EventId receipt;
    ArtifactDescriptor original;
    std::string account;
    JsonValue message;
};

[[nodiscard]] Result<ArtifactDescriptor> intake_reference(const EventEnvelope &, RuntimeId);
[[nodiscard]] Result<std::optional<InjectedInput>> injected_input(const FileEventStore &, RuntimeId,
                                                                const EventEnvelope &);
[[nodiscard]] Result<std::vector<EventId>> erase_memory_payloads(FileEventStore &,
                                                                 FileArtifactStore &,
                                                                 std::span<const EventId>,
                                                                 InputRevisitFence &,
                                                                 const MemoryEventCleanup &);
[[nodiscard]] Result<bool> publication_reclaimable(const FileEventStore &, MemoryId,
                                                    std::span<const EventId>,
                                                    const std::function<bool()> &);
[[nodiscard]] Result<std::vector<EventId>> withdrawal_sources(FileEventStore &, RuntimeId,
                                                               const MemoryRecord &);
[[nodiscard]] Result<void> validate_memory_source(FileEventStore &, FileArtifactStore &, EventId);
[[nodiscard]] Result<void> remember_publication(FileEventStore &, const FileArtifactStore &,
                                                IMemory &, EventId receipt);

// A failed write must not hold up unrelated receipts. The journal keeps each missing ack.
[[nodiscard]] Result<void> remember_publications(FileEventStore &events,
                                                 const FileArtifactStore &artifacts,
                                                 IMemory &memory, const auto &receipts) {
    Result<void> result;
    for (auto receipt : receipts) {
        auto saved = remember_publication(events, artifacts, memory, receipt);
        if (!saved && result)
            result = saved.error();
    }
    return result;
}

// Volatile index of accepted originals not yet shown. Rebuilt from pending_work
// on open. Never hold this mutex across storage, platform or model calls.
struct PublicationOrder final {
    std::mutex mutex;
    std::map<std::string, std::string> unseen; // original digest -> authenticated source
    std::set<std::string> active_sources;
};

// Private to the managed service. Destroy the borrowing Runtime before closing
// storage: the commitment service borrows goals, and memory borrows artifacts.
struct ServiceStorage final {
    RuntimeId runtime_id;
    PrincipalContext principal;
    std::unique_ptr<SqliteGoalStore> goals;
    std::shared_ptr<FileArtifactStore> artifacts;
    std::shared_ptr<SqliteMemoryStore> memory;
    std::shared_ptr<FileEventStore> events;
    std::shared_ptr<SqliteSocialDirectory> social;
    std::shared_ptr<InputRevisitFence> revisit_fence;
    std::unique_ptr<std::timed_mutex> intake = std::make_unique<std::timed_mutex>();

    std::shared_ptr<PublicationOrder> order = std::make_shared<PublicationOrder>();
    [[nodiscard]] Result<std::vector<WorkView>> progress(const ServiceConfig &, const HostRoute &,
                                                         Id128, const HostWait &) const;
    [[nodiscard]] Result<HistoryPage> history(const ServiceConfig &, const HostRoute &,
                                              std::string_view, const HostWait &) const;
    [[nodiscard]] static Result<ServiceStorage> open(const ServiceConfig &config);
    [[nodiscard]] AgentRoleRuntimeConfig role_config() const;
    [[nodiscard]] TaskAgentRuntimeConfig task_config() const;
    [[nodiscard]] MemoryAgentRuntimeConfig memory_config() const;
    [[nodiscard]] Result<PendingWork> pending_work();
    // Erases only completed, unselected intake originals past the configured
    // natural-retention age. It never creates a second queue or memory store.
    // The timer owns the optional rotation cursor and drains before storage closes.
    [[nodiscard]] Result<std::size_t>
    expire_unselected_inputs(std::chrono::milliseconds retention,
                             const OperationContext &operation = {},
                             SessionSequence *after = nullptr);
    [[nodiscard]] IntakeReceipt receive(const ServiceConfig &config, MiraRuntime &runtime,
                                        const InboundMessage &message, const HostWait &wait);
    [[nodiscard]] Result<IntakeReceipt>
    inspect(const ServiceConfig &config, const InputReference &input, const HostWait &wait) const;
    [[nodiscard]] Result<void> close();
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
