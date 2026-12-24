#pragma once

#include <mira/agent_role.hpp>
#include <mira/core_contracts.hpp>
#include <mira/event_store.hpp>
#include <mira/task_agent_runtime.hpp>

#include <chrono>
#include <cstddef>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace kairo {
class Executor;
}

namespace mira {

class MiraRuntime;

// The first internal role-wiring boundary. It owns role-local handoff records;
// it does not expose a public conversation service and it does not create a
// second loop or scheduler. Model execution remains the shared
// AgentLoop/ConversationLoop concern and is attached by later role slices.
struct AgentRoleRuntimeConfig final {
    std::shared_ptr<IEventStore> events;
};

struct ExternalAgentMessage final {
    std::string input_id;
    std::string content;
};

struct ExternalAgentReceipt final {
    std::string input_id;
    AgentRole role = AgentRole::Outward;
    std::uint64_t outward_sequence = 0;
    bool offered_to_decision = false;
};

struct DecisionAgentSignal final {
    std::string input_id;
    std::string summary;
};

struct AgentRoleContextSnapshot final {
    AgentRole role = AgentRole::Outward;
    std::size_t message_count = 0;
    std::vector<std::string> message_ids;
};

// Mira-owned coordination boundary for the four roles. The outward role owns
// the single cross-source time sequence. The decision role receives explicit
// signals, the task role is entered only through MiraRuntime's task activation
// boundary, and the memory role receives explicit record candidates outside the
// message path. These contexts are intentionally not shared.
class AgentRoleRuntime final {
  public:
    AgentRoleRuntime(MiraRuntime &runtime, kairo::Executor &executor, RuntimeId runtime_id,
                     AgentRoleRuntimeConfig config);
    ~AgentRoleRuntime();
    AgentRoleRuntime(const AgentRoleRuntime &) = delete;
    AgentRoleRuntime &operator=(const AgentRoleRuntime &) = delete;

    // External input enters the outward role only. The returned receipt proves
    // admission into the outward timeline, not a reply, task creation or an
    // external side effect.
    [[nodiscard]] Result<ExternalAgentReceipt>
    accept_external(ExternalAgentMessage message, const OperationContext &context = {});

    // The outward role uses this explicit handoff when it decides that the
    // decision role needs to know something. It does not imply that the
    // decision role will create a task.
    [[nodiscard]] Result<void> offer_to_decision(DecisionAgentSignal signal,
                                                 const OperationContext &context = {});

    // Only an internal decision/autonomy caller may use this route. It carries
    // no public-message semantics and funnels into the existing single task
    // activation owner with Decision provenance.
    [[nodiscard]] Result<TaskAgentActivation>
    dispatch_decision_task(TaskAgentActivationRequest request);

    // Memory work is explicit and off the primary outward/decision path. This
    // records the role handoff evidence; it does not make memory acceptance a
    // prerequisite for external admission in this slice.
    [[nodiscard]] Result<void> offer_to_memory(AgentRole source, std::string record_id,
                                               std::string summary,
                                               const OperationContext &context = {});

    [[nodiscard]] AgentRoleContextSnapshot context_snapshot(AgentRole role) const;
    [[nodiscard]] Result<void> close(std::chrono::milliseconds timeout);

  private:
    struct Entry final {
        std::string id;
        AgentRole source = AgentRole::Outward;
        std::string summary;
        std::uint64_t sequence = 0;
    };

    [[nodiscard]] Result<void> append_event(std::string type, JsonValue payload,
                                            const OperationContext &context,
                                            std::optional<TaskId> task = std::nullopt);
    [[nodiscard]] Result<void> append_entry(AgentRole role, Entry entry);

    MiraRuntime &runtime_;
    kairo::Executor &executor_;
    RuntimeId runtime_id_;
    SessionId event_session_;
    std::shared_ptr<IEventStore> events_;
    mutable std::mutex mutex_;
    std::vector<Entry> outward_context_;
    std::vector<Entry> decision_context_;
    std::vector<Entry> task_context_;
    std::vector<Entry> memory_context_;
    std::uint64_t outward_sequence_ = 0;
    std::uint64_t handoff_sequence_ = 0;
    bool closed_ = false;
};

} // namespace mira
