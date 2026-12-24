#pragma once

#include <mira/agent_role.hpp>
#include <mira/artifact_store.hpp>
#include <mira/conversation_loop.hpp>
#include <mira/core_contracts.hpp>
#include <mira/event_store.hpp>
#include <mira/json.hpp>
#include <mira/model_gateway.hpp>
#include <mira/task_agent_runtime.hpp>

#include <kairo/stop_token.hpp>

#include <chrono>
#include <cstddef>
#include <future>
#include <memory>
#include <mutex>
#include <optional>
#include <thread>
#include <utility>
#include <string>
#include <vector>

namespace kairo {
class Executor;
class WorkerHandle;
}

namespace mira {

class MiraRuntime;

// Mira-owned internal role-wiring boundary. It owns role-local handoff records
// and optional explicit turns through the shared ConversationLoop implementation;
// it does not expose a public conversation service or create a second scheduler.
struct AgentRoleLoopConfig final {
    ModelRouter router;
    std::vector<std::shared_ptr<IModelProvider>> providers;
    std::shared_ptr<IArtifactSource> gateway_artifacts;
    PriceTable prices;
    ModelGatewayConfig gateway_config;
    ModelProfileId profile;
    std::shared_ptr<BuiltinToolRegistry> tools;
    ConversationLoopConfig conversation;
};

struct AgentRoleRuntimeConfig final {
    explicit AgentRoleRuntimeConfig(std::shared_ptr<IEventStore> event_store)
        : events(std::move(event_store)) {}

    std::shared_ptr<IEventStore> events;
    // Optional model wiring for the outward and decision roles. Both roles
    // use the same ConversationLoop implementation and the same gateway
    // service; admission still never starts a turn implicitly.
    std::optional<AgentRoleLoopConfig> loop;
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

    // Explicitly advances one role after its owner has decided that model
    // reasoning is needed. accept_external()/offer_to_decision() never call
    // these methods themselves.
    [[nodiscard]] Result<std::shared_future<Result<ConversationLoopResult>>>
    advance_outward(std::string input_id, const OperationContext &context = {});
    [[nodiscard]] Result<std::shared_future<Result<ConversationLoopResult>>>
    advance_decision(std::string input_id, const OperationContext &context = {});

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

    // Cancels currently running role turns without closing the role runtime.
    [[nodiscard]] Result<void> request_cancel();
    [[nodiscard]] Result<void> close(std::chrono::milliseconds timeout);

  private:
    struct Entry final {
        std::string id;
        AgentRole source = AgentRole::Outward;
        std::string content;
    };

    struct Turn final {
        AgentLoopSpec spec;
        OperationContext context;
        std::string input_id;
        std::string content;
        std::promise<Result<ConversationLoopResult>> promise;
    };

    struct ActiveRoleLoop final {
        std::unique_ptr<kairo::WorkerHandle> worker;
        std::optional<Turn> turn;
        std::thread::id worker_id;
    };

    [[nodiscard]] Result<void> append_event(std::string type, JsonValue payload,
                                            const OperationContext &context,
                                            std::optional<TaskId> task = std::nullopt);
    friend class SubagentCoordinator;
    [[nodiscard]] Result<void> offer_task_report(const OperationContext &context,
                                                 const Result<ConversationLoopResult> &result);
    [[nodiscard]] Result<void> record_decision_input(Entry entry, JsonValue::Object metadata,
                                                     const OperationContext &context);
    [[nodiscard]] Result<std::shared_future<Result<ConversationLoopResult>>>
    advance(AgentRole role, std::string input_id, const OperationContext &context);
    void run_turn(ActiveRoleLoop &active, kairo::StopToken stop);
    [[nodiscard]] const Entry *find_entry(AgentRole role, const std::string &input_id) const;

    MiraRuntime &runtime_;
    kairo::Executor &executor_;
    RuntimeId runtime_id_;
    SessionId event_session_;
    std::shared_ptr<IEventStore> events_;
    std::unique_ptr<ModelGateway> gateway_;
    ModelProfileId loop_profile_;
    ConversationLoopConfig conversation_;
    std::shared_ptr<BuiltinToolRegistry> tools_;
    SessionId outward_session_;
    TaskId outward_task_;
    TaskId decision_task_;
    ActiveRoleLoop outward_active_;
    ActiveRoleLoop decision_active_;
    mutable std::mutex mutex_;
    std::mutex close_mutex_;
    std::condition_variable close_cv_;
    std::vector<Entry> outward_context_;
    std::vector<Entry> decision_context_;
    std::vector<Entry> task_context_;
    std::vector<Entry> memory_context_;
    bool closed_ = false;
};

} // namespace mira
