#pragma once
#include <mira/basic_tools.hpp>

#include <mira/agent_role.hpp>
#include <mira/artifact_store.hpp>
#include <mira/commitment_service.hpp>
#include <mira/conversation_loop.hpp>
#include <mira/core_contracts.hpp>
#include <mira/context_retrieval.hpp>
#include <mira/model_context_admission.hpp>
#include <mira/event_store.hpp>
#include <mira/json.hpp>
#include <mira/model_gateway.hpp>
#include <mira/memory_agent.hpp>
#include <mira/task_agent_runtime.hpp>
#include <mira/detail/periodic_recovery_timer.hpp>

#include <kairo/stop_token.hpp>
#include <kairo/timer.hpp>

#include <chrono>
#include <functional>
#include <condition_variable>
#include <cstddef>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <map>
#include <future>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

namespace kairo {
class Executor;
class WorkerHandle;
}

namespace mira {

struct ExternalPublicationRequest final {
    std::string destination;
    std::string content;
    std::string source{};
    std::string channel{};
    std::optional<GoalVersion> goal{};
};

// The unified outward-publication tool delegates the actual side effect to a
// Mira, host-adapter, or already-admitted external/MCP implementation.
using ExternalPublisher = std::function<Result<JsonValue>(
    const ExternalPublicationRequest &, const OperationContext &)>;

// A deployment serializes the final input tombstone with durable revisit
// registration. Only a scan not overtaken by a registration may commit.
struct InputRevisitFence final {
    std::mutex mutex;
    std::uint64_t revision = 0;
};

struct AgentRoleLoopConfig final {
    std::shared_ptr<AgentModels> outward, decision;
    std::shared_ptr<IArtifactSource> gateway_artifacts;
    PriceTable prices;
    ModelGatewayConfig gateway_config;
    std::shared_ptr<BuiltinToolRegistry> tools;
    BasicToolAdapter basic_tools{};
    // Optional unified Mira context service. The role runtime owns the single
    // gateway seam; it never creates a host-side history or retrieval path.
    std::shared_ptr<IContextRetriever> context_retriever;
    RetrievalBudget context_retrieval_budget{};
    ConversationLoopConfig conversation;
    // A configured wall-clock span moves only already-settled role prefixes into
    // the memory Record path. Zero disables the scan until the deployment
    // chooses an explicit policy; this is not a forgetting or capacity timer.
    std::chrono::milliseconds memory_time_window{};
    std::chrono::milliseconds memory_time_scan_interval{};
    // Clear the active sources and record the outward run's publication receipts.
    std::function<Result<void>(const std::vector<EventId> &)> outward_settled{};
    // Only the Outward role receives the configured publish_external tool.
    ExternalPublisher external_publisher;
    // Both preview and explicit reading resolve the same acceptance in this deployment.
    std::function<Result<std::string>(EventId)> read_input;
    std::shared_ptr<InputRevisitFence> revisit_fence;
    // Restore the outward call echo, not a new send or a delivery lookup.
    std::function<Result<std::string>(OperationId)> read_publication;
    // Polled by the outward worker only, before starting a new run.
    std::function<bool()> originals_may_have_changed;
    // Resolve the authenticated external input to the social-memory scope(s)
    // already established by the host. Core receives scopes, never route names
    // or social-directory identities.
    std::function<Result<std::vector<MemoryScope>>(EventId)> external_memory_scopes;
};

struct GoalDelivery final {
    OperationId operation;
    bool delivered = false;
};

struct AgentRoleRuntimeConfig final {
    explicit AgentRoleRuntimeConfig(std::shared_ptr<IEventStore> event_store)
        : events(std::move(event_store)) {}

    std::shared_ptr<IEventStore> events;
    // Durable commitment state is supplied by the state/host layer. Core only
    // exposes the decision-role seam and never includes a storage backend.
    std::function<std::shared_ptr<ICommitmentService>(const PrincipalContext &)> commitments;
    std::map<std::string, GoalCalendarRule> time_zones;
    AgentRoleLoopConfig loop;
    std::map<GoalVersion, GoalDelivery> deliveries;
    std::map<GoalVersion, TaskId> prior_tasks;
};

[[nodiscard]] SessionId agent_role_session(RuntimeId runtime_id);

struct ExternalAgentMessage final {
    ExternalAgentMessage() = default;
    ExternalAgentMessage(std::string id, std::string content, JsonValue input = {},
                         JsonValue refers_to = {});
    std::string input_id;
    // Canonical original, before any model-facing preview.
    std::string encoded;
    // The managed service hands off a durable reference instead of a second body.
    std::uint64_t stored_bytes = 0;
};

struct ExternalAgentReceipt final {
    std::string input_id;
    std::uint64_t outward_sequence = 0;
};

// External input only wakes Outward. Internal messages use the same receiver,
// never an externally selectable role, conversation or turn ID.
class AgentRoleRuntime final : public std::enable_shared_from_this<AgentRoleRuntime> {
  public:
    AgentRoleRuntime(kairo::Executor &executor, RuntimeId runtime_id, AgentRoleRuntimeConfig config,
                     const PrincipalContext &principal);
    ~AgentRoleRuntime();
    AgentRoleRuntime(const AgentRoleRuntime &) = delete;
    AgentRoleRuntime &operator=(const AgentRoleRuntime &) = delete;

    [[nodiscard]] Result<void> initialize();
    void resume_schedules();

    // External input enters the outward role only. The returned receipt proves
    // admission into the outward timeline, not a reply, task creation or an
    // external side effect.
    [[nodiscard]] Result<ExternalAgentReceipt>
    accept_external(ExternalAgentMessage message, const OperationContext &context = {},
                    std::shared_ptr<TaskAgentRuntime> tasks = {});

    // Memory work is explicit and off the primary outward/decision path.
    void bind_task_runtime(std::shared_ptr<TaskAgentRuntime> tasks);
    [[nodiscard]] Result<void> send_from_task(std::string recipient, std::string content,
                                              std::optional<WallTimePoint> send_at,
                                              const OperationContext &caller);

    // Connects the single Runtime-owned memory service to the role event stream.
    // Each role gets one memory work identity; completed role rounds are recorded
    // through MemoryAgentService::Record.
    [[nodiscard]] Result<void> bind_memory_agent_service(
        std::shared_ptr<MemoryAgentService> memory_agent, PrincipalContext principal);

    // Cancels currently running role turns without closing the role runtime.
    [[nodiscard]] Result<void> request_cancel();
    [[nodiscard]] Result<void> close(std::chrono::milliseconds timeout);

  private:
    struct PendingMessage final {
        std::string id;
        AgentRole sender = AgentRole::Outward;
        std::string recipient;
        std::optional<TaskId> task;
        std::string content;
        WallTimePoint send_at{};
        std::string source;
        std::optional<EventId> input_reference;
    };

    struct ScheduledTimer final {
        kairo::TimerHandle handle;
        std::shared_future<void> completion;
    };

    static constexpr std::string_view kCommitmentDueSource = "commitment_due";

    struct ActiveRoleLoop final {
        AgentLoopSpec spec;
        std::vector<ModelInputItem> history;
        std::size_t history_offset = 0;
        std::uint64_t sequence = 0;
        std::unique_ptr<kairo::WorkerHandle> worker;
        std::unique_ptr<ConversationLoop> loop;
        std::thread::id worker_id;
        bool stopping = false;
        std::optional<Error> failure;
        std::map<ContextItemId, ContextItem> context_items;
        // Tie-break local retrieval ranks by first hit in this message batch.
        // Rebuilt on the next batch, never part of the durable checkpoint.
        std::map<ContextItemId, std::size_t> context_arrival;
        std::map<ContextItemId, AgentMemoryReference> memory_items;
        std::map<ContextItemId, std::uint64_t> context_removed;
        std::set<ContextItemId> context_retained;
        // Goal projections last one generation. Only retained IDs survive checkpoints.
        std::set<ContextItemId> goal_items;
        std::uint64_t context_generation = 0;
        std::optional<MemoryWorkId> memory_work_id;
    };

    [[nodiscard]] Result<AppendReceipt> append_event_receipt(
        std::string type, JsonValue payload, const OperationContext &context,
        std::optional<TaskId> task = std::nullopt);
    [[nodiscard]] Result<void> append_event(std::string type, JsonValue payload,
                                            const OperationContext &context,
                                            std::optional<TaskId> task = std::nullopt);
    [[nodiscard]] Result<std::uint64_t> receive(AgentRole role, std::string input_id,
                                                std::string content, const OperationContext &caller,
                                                std::shared_ptr<TaskAgentRuntime> tasks,
                                                std::uint64_t stored_bytes = 0,
                                                std::optional<EventId> revisit = {});
    [[nodiscard]] Result<JsonValue> read_outward_input(const JsonValue &args) const;
    [[nodiscard]] Result<JsonValue> ignore_outward_input(const JsonValue &args,
                                                         const OperationContext &context);
    void refresh_message_context(AgentRole role, const std::string &content,
                                 const OperationContext &caller,
                                 std::optional<EventId> external_input = {});
    [[nodiscard]] Result<std::shared_ptr<BuiltinToolRegistry>>
    role_tools(AgentRole role, const std::shared_ptr<TaskAgentRuntime> &tasks);
    [[nodiscard]] Result<ModelContextSnapshot> role_context(const ModelRequest &request,
                                                             const OperationContext &context);
    [[nodiscard]] bool role_memory_window_ready(AgentRole role,
                                                const ConversationLoopResult &result) const;
    [[nodiscard]] Result<void> release_role_history_window(
        AgentRole role, const ConversationLoopResult &result, std::size_t recorded_end,
        const OperationContext &context);
    [[nodiscard]] Result<std::vector<ContextItemId>> refresh_role_context(
        AgentRole role, std::string query, const OperationContext &context, bool new_message,
        std::optional<EventId> external_input = {});
    [[nodiscard]] Result<JsonValue> recall_role_context(AgentRole role, std::string query,
                                                        const OperationContext &context);
    [[nodiscard]] Result<JsonValue> retain_role_context(AgentRole role, std::string item_id,
                                                        const OperationContext &context);
    [[nodiscard]] Result<JsonValue> remove_role_context(AgentRole role, std::string item_id,
                                                        const OperationContext &context);
    [[nodiscard]] Result<JsonValue> list_commitments(const OperationContext &context) const;
    [[nodiscard]] Result<JsonValue> create_commitment(const JsonValue &args,
                                                      const OperationContext &context);
    [[nodiscard]] Result<JsonValue> commitment_result(Result<CommitmentMutationReceipt> result);
    [[nodiscard]] Result<JsonValue> adjust_commitment(const JsonValue &args,
                                                      const OperationContext &context);
    [[nodiscard]] Result<JsonValue> settle_commitment(const JsonValue &args,
                                                      CommitmentLifecycleState state,
                                                      const OperationContext &context);
    [[nodiscard]] Result<void> register_history_tools(BuiltinToolRegistry &registry, AgentRole role);
    [[nodiscard]] Result<JsonValue> revise_self(const JsonValue &args, const OperationContext &context);
    [[nodiscard]] Result<void> restore_role_histories();
    struct RoleMemoryPrefix {
        SessionSequence latest = 0;
        SessionSequence closed = 0;
        std::size_t history_end = 0;
        std::vector<MemoryWorkSourceRange> handoffs;
    };
    [[nodiscard]] Result<bool> record_role_memory(AgentRole role,
                                                   const RoleMemoryPrefix &prefix,
                                                   const OperationContext &context);
    [[nodiscard]] Result<void> record_role_memory_if_safe(
        AgentRole role, SessionSequence through, const ConversationLoopResult &result,
        const OperationContext &context);
    [[nodiscard]] Result<void> scan_memory_time_window(const OperationContext &context);
    [[nodiscard]] Result<RoleMemoryPrefix> find_role_memory_prefix(
        AgentRole role, std::optional<SessionSequence> through, std::optional<WallTimePoint> cutoff) const;
    [[nodiscard]] Result<void> start_memory_time_window_scan();
    [[nodiscard]] Result<void> persist_role_checkpoint(AgentRole role, bool settling_turn = false,
                                                       std::size_t recorded_end = 0);
    void begin_role_context_generation(AgentRole role, const OperationContext &context);
    [[nodiscard]] ActiveRoleLoop *active_role(AgentRole role) noexcept;
    [[nodiscard]] const ActiveRoleLoop *active_role(AgentRole role) const noexcept;
    [[nodiscard]] Result<void>
    send_message(AgentRole sender, std::string recipient, std::string content,
                 std::optional<WallTimePoint> send_at, const OperationContext &caller,
                 std::shared_ptr<TaskAgentRuntime> tasks,
                 std::optional<std::string> message_id = std::nullopt, std::string source = {},
                 std::optional<EventId> input_reference = {});
    [[nodiscard]] Result<void> record_delivery(const std::string &id, std::optional<TaskId> task);
    [[nodiscard]] Result<void> dispatch_scheduled(std::string message_id);
    [[nodiscard]] Result<void> arm_scheduled(const PendingMessage &message);
    void restore_scheduled_messages();
    void review_goals();
    Result<std::optional<GoalVersion>> goal_version(const JsonValue &,
                                                    const OperationContext &) const;
    Result<JsonValue> changed_goal(Result<CommitmentMutationReceipt>, const JsonValue &,
                                   const OperationContext &);
    void restore_commitment_due_schedule();
    void dispatch_commitments_due(std::uint64_t generation);
    bool resume_calendar(CommitmentSnapshot &commitment);
    void arm_next_commitment_due_timer(std::uint64_t generation, WallTimePoint scanned_at,
                                       bool advanced = false);
    [[nodiscard]] Result<void> queue_commitment_due_message(const CommitmentSnapshot &commitment,
                                                            EventId evidence,
                                                            WallTimePoint notified_at);
    void run_turn(ActiveRoleLoop &active, kairo::StopToken stop);

    kairo::Executor &executor_;
    RuntimeId runtime_id_;
    SessionId event_session_;
    std::shared_ptr<IEventStore> events_;
    std::unique_ptr<ModelGateway> gateway_;
    ConversationLoopConfig conversation_;
    BasicToolAdapter basic_tools_;
    std::shared_ptr<BuiltinToolRegistry> tools_;
    ActiveRoleLoop outward_active_;
    ActiveRoleLoop decision_active_;
    mutable std::mutex mutex_;
    std::mutex close_mutex_;
    std::condition_variable close_cv_;
    std::map<std::string, PendingMessage> pending_messages_;
    std::map<std::string, ScheduledTimer> scheduled_timers_;
    std::optional<ScheduledTimer> commitment_due_timer_;
    std::uint64_t commitment_due_generation_ = 0;
    std::set<std::string> settled_messages_;
    std::set<std::string> dispatching_messages_;
    std::weak_ptr<TaskAgentRuntime> task_runtime_;
    std::optional<Error> restore_error_;
    std::shared_ptr<IContextRetriever> context_retriever_;
    std::function<Result<void>(const std::vector<EventId> &)> outward_settled_;
    ExternalPublisher external_publisher_;
    std::function<Result<std::string>(EventId)> read_input_;
    std::shared_ptr<InputRevisitFence> revisit_fence_;
    std::function<Result<std::string>(OperationId)> read_publication_;
    std::function<bool()> originals_may_have_changed_;
    std::function<Result<std::vector<MemoryScope>>(EventId)> external_memory_scopes_;
    RetrievalBudget context_retrieval_budget_{};
    std::map<GoalVersion, GoalDelivery> deliveries_;
    std::map<GoalVersion, TaskId> prior_tasks_;
    std::shared_ptr<ICommitmentService> commitments_;
    std::map<std::string, GoalCalendarRule> time_zones_;
    std::shared_ptr<MemoryAgentService> memory_agent_;
    std::unique_ptr<memory_recording_detail::PeriodicRecoveryTimer> memory_time_window_timer_;
    std::chrono::milliseconds memory_time_window_{};
    std::chrono::milliseconds memory_time_scan_interval_{};
    std::optional<PrincipalContext> memory_principal_;
    MemoryScope memory_scope_{};
    std::optional<MemoryRecord> current_self_; // Shared projection, never part of role checkpoints.
    bool closed_ = false;
};

} // namespace mira
