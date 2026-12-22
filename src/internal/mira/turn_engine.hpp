#pragma once

#include <mira/agent_persona.hpp>
#include <mira/conversation_loop.hpp>
#include <mira/delegation.hpp>
#include <mira/model_contracts.hpp>
#include <mira/security.hpp>
#include <mira/tool_catalog.hpp>

#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace kairo {
class Executor;
}

namespace mira {

class TurnEngine;
struct PendingFollowUp;
struct MemoryUseReceipt;
class BuiltinToolRegistry;
class ToolCatalog;
struct ModuleToolSpec;
class ICheckpointStore;
class IEnvironment;
class IEventStore;
class IModelProvider;
class InteractionCoordinator;
class MiraRuntime;
class MemoryAgentService;
class ModelGateway;
class SqliteConversationIndex;
class SqliteGoalStore;
class SqliteMemoryStore;
class SqliteSocialDirectory;
struct InputDisposition;
struct OperationContext;
struct TaskSnapshot;

struct ConversationMessage final {
    PrincipalContext principal;
    // Stable for redelivery. Never reuse within this agent/principal/channel for another message.
    std::string input_id;
    std::string channel;
    // Opaque, non-secret route resolved by the authenticated channel adapter.
    std::string destination;
    std::string text;
};

struct ConversationRoute final {
    PrincipalContext principal;
    std::string channel;
    std::string destination;
};

enum class ConversationOutputKind { Reply, FollowUp };

enum class ReplyDelivery { NotSent, Delivered, Uncertain };

enum class MemoryWriteState { NotRequired, NotWritten, Written, Unknown };

struct ConversationReply final {
    OperationId delivery_id;
    std::string_view text;
    ConversationOutputKind kind = ConversationOutputKind::Reply;
};

enum class ManagedTaskStatus : std::uint8_t {
    Completed,
    Cancelled,
    Failed,
    Uncertain,
};

enum class ManagedTaskStage : std::uint8_t {
    Preparation,
    Conversation,
    Delivery,
    Settlement,
    Cancellation,
};

// Typed result for a task admitted by the durable dispatcher. The generic
// GoalDispatchTaskStarter boundary still returns bool (accepted vs skipped),
// while the Mira-owned turn boundary keeps the terminal reason and stage.
struct ManagedTaskResult final {
    TaskState terminal_state = TaskState::Failed;
    ManagedTaskStatus status = ManagedTaskStatus::Failed;
    ManagedTaskStage stage = ManagedTaskStage::Conversation;
    std::optional<Error> error = std::nullopt;
    std::optional<OperationId> delivery_id = std::nullopt;
};

struct ManagedTurnReceipt final {
    OperationId delivery_id;
    ReplyDelivery delivery = ReplyDelivery::NotSent;
    bool duplicate = false;
    // Intake is incomplete or a delivered reply still lacks a confirmed decision.
    // Inspect the input ledger using delivery_id before intervening.
    bool needs_reconciliation = false;
    // Independent of the confirmed send. Set for a settled memory write that did not finish.
    std::optional<Error> memory_error = std::nullopt;
    // Durable post-delivery memory state. Unknown never authorizes a second send.
    MemoryWriteState memory_write = MemoryWriteState::NotRequired;
    // A pending/not-written marker asks the next reopened receipt to attempt one
    // internal repair. Unknown without this flag remains observable but is not a
    // reason to repeat recovery on every redelivery.
    bool memory_reconciliation_pending = false;
    // Safe operator diagnostics for this execution. Redelivery does not replay them.
    std::vector<std::string> diagnostics{};
    // Present on both first receipt and redelivery after a confirmed decision.
    std::optional<DelegationOutcome> delegation = std::nullopt;
};

struct ConversationChannel final {
    // A bounded thread-safe probe of current permission to use the bound route.
    // Checked on ingress, during the turn, at due task admission and on delivery.
    std::function<bool(const ConversationRoute &)> authorize;
    // Called on a kairo worker. The adapter must honor the context, revalidate
    // the bound route at the point of dispatch, and return Uncertain if it
    // cannot prove whether dispatch happened. Views are valid for the call.
    std::function<ReplyDelivery(const ConversationRoute &, const ConversationReply &,
                                const OperationContext &)>
        send;
};

struct ManagedSocialBinding final {
    SqliteSocialDirectory &directory;
    SqliteMemoryStore &store;
    std::string reporter = "local";
    std::chrono::minutes time_offset{};
    // Only for a local profile with its own tenant, user and host. Exclusive access required.
    // Returns true if permanently disabled, finishing any partially erased pair on startup.
    [[nodiscard]] Result<bool> recover_local_erasure(const PrincipalContext &) const;
    [[nodiscard]] Result<void> erase_local_profile(const PrincipalContext &) const;
};

struct TurnEngineServices final {
    kairo::Executor &executor;
    MiraRuntime &runtime;
    InteractionCoordinator &coordinator;
    ModelGateway &gateway;
    std::shared_ptr<IEventStore> events;
    RuntimeId runtime_id;
    Id128 agent_id;
    ModelProfileId model_profile;
    std::shared_ptr<SqliteConversationIndex> history_index{};
    std::optional<ManagedSocialBinding> social = std::nullopt;
};

// External modules extend ordinary and due turns. The authenticated route is
// supplied by Mira. Null arguments query visibility, otherwise check the call.
struct ManagedToolBinding final {
    // Factories run on the turn worker after deduplication. Assemble only, without
    // platform actions. Capture task state by value in the returned handlers.
    using Catalog = std::shared_ptr<const ToolCatalog>;
    using Factory =
        std::function<Result<Catalog>(const ConversationRoute &, const OperationContext &)>;
    std::variant<Catalog, Factory> catalog;
    std::function<bool(const ConversationRoute &, std::string_view, const ModuleToolSpec &,
                       const JsonValue *)>
        authorize;
};

// One agent and tenant. Register one authenticated reply route per principal.
struct TurnEngineConfig final {
    kairo::Executor &executor;
    std::filesystem::path data_directory;
    Id128 agent_id;
    std::vector<ConversationRoute> routes;
    std::shared_ptr<IEnvironment> environment;
    // Returns a fresh provider on each call. Dispatch and intake can use it concurrently
    // through separate instances. Each instance must expose the same profile ID.
    std::function<Result<std::shared_ptr<IModelProvider>>()> create_model;
    std::string reporter = "local";
    std::chrono::minutes time_offset{};
    std::optional<AgentPersonaConfiguration> persona = std::nullopt;
    std::optional<ManagedToolBinding> tools = std::nullopt;
};

struct TurnEngineShutdown final {
    std::size_t submitted = 0;
    std::size_t started = 0;
    std::size_t fulfilled = 0;
    std::size_t failures = 0;
    std::size_t continued = 0;
    std::size_t completed_occurrences = 0;
    std::size_t declined = 0;
};

// A borrowed, authorized journal entry in chronological order. A missing reply
// denotes a failed turn. Sequence belongs to the journal, not the event store.
struct SettledConversationTurn final {
    std::uint64_t sequence;
    std::string_view user_text;
    std::optional<std::string_view> reply_text;
    // One journal timestamp and ConversationSettled reference for the pair.
    // Zero and nil mean the corresponding evidence is unavailable.
    WallTimePoint recorded_at{};
    EventId settlement_event{};
};

// Observed execution counters. No tool payload, authorization or delivery claim.
struct ConversationToolExperience final {
    ConversationOutcome outcome;
    std::uint64_t tool_calls;
};

// Borrowed for a single synchronous call after managed tools have been registered.
// Discovery may expose a smaller selection on individual requests.
struct ManagedTurnPresentation final {
    std::span<const ExposedToolSpec> tools;
    std::string &goal;
    std::uint64_t &max_output_tokens;
    HistoryTransformer &history;
};

// The owner outlives the embedded turn. Pending selections contain no borrowed services.
struct ManagedFollowUpBinding final {
    TurnEngine &owner;
    ConversationRoute route;
    std::shared_ptr<const PendingFollowUp> &pending;
};

// Worker-local bindings. The event session may be a product journal distinct
// from the task's execution session. Nothing is retained after execute_turn.
struct ManagedTurnExecution final {
    AgentLoopSpec spec;
    ConversationLoopConfig config;
    std::shared_ptr<IEventStore> events;
    RuntimeId runtime;
    SessionId event_session;
    std::shared_ptr<BuiltinToolRegistry> tools;
    ModelInputSupplier supply{};
    ModelInputIdentityProvider identity{};
    HistoryTransformer history{};
    // Nonempty snapshots require exclusive use of the gateway's free supplier slot.
    std::span<const SettledConversationTurn> settled_history{};
    // At most one bounded lookup per turn, scoped to the selected settlement.
    std::function<std::optional<ConversationToolExperience>(EventId)> tool_experience{};
    // Borrowed, already bound to this task. Read only the admitted recall cache.
    const MemoryAgentService *memory = nullptr;
    // Optional authenticated social binding. Mira owns tool selection, evidence checks and
    // persistence. The host supplies only the verified principal and paired stores.
    std::optional<ManagedSocialBinding> social = std::nullopt;
    std::optional<PrincipalContext> social_principal = std::nullopt;
    // Ordinary admitted records only. Called after the model loop, outside the gateway sink.
    // This callback and social bindings require an unbound sink and diagnostic_sink.
    std::function<Result<void>(const MemoryUseReceipt &)> record_memory_use{};
    // Receives bounded diagnostics from social settlement. It runs on the turn worker and must
    // not block or throw.
    std::function<void(std::string)> diagnostic_sink{};
    // Prepare platform guidance and history budgets. May only lower the output bound.
    std::function<Result<void>(ManagedTurnPresentation)> prepare_presentation{};
    std::optional<ManagedFollowUpBinding> follow_up = std::nullopt;
};

// One external owner per agent and journal. Reuse the same agent_id across
// restarts and keep the borrowed services alive until close returns.
class TurnEngine final {
  public:
    // Opens and owns the default durable services. Call from a non-worker thread.
    [[nodiscard]] static Result<std::unique_ptr<TurnEngine>> open(TurnEngineConfig,
                                                                  ConversationChannel);
    // Dispatch only. No intake session, social directory or history index.
    [[nodiscard]] static Result<std::unique_ptr<TurnEngine>> open_follow_ups(TurnEngineConfig,
                                                                             ConversationChannel);
    // Trusted adapter: only after successful task completion and durable delivery.
    [[nodiscard]] Result<DelegationOutcome>
    confirm_follow_up(const PendingFollowUp &, const SettledConversationTurn &, TaskId task);
    [[nodiscard]] static Result<std::unique_ptr<TurnEngine>> start(TurnEngineServices,
                                                                   ConversationChannel);
    ~TurnEngine();

    // A borrowed view over one authorized inbox. Options are opaque canonical
    // values from the original submission, independent of current model defaults.
    struct TurnContent {
        std::string_view text;
        std::string_view authorization;
        std::string_view generation;
        std::string_view replaces;
        bool operator==(const TurnContent &) const = default;
    };
    struct RetainedInput {
        std::string_view input_id;
        TurnContent content;
    };
    // Lookup only when retry is absent. A successful empty result is the only
    // miss. Keep the same serialized snapshot through receipt selection/admission.
    [[nodiscard]] static Result<std::optional<std::size_t>>
    resolve_turn(std::string_view input_id, std::optional<TurnContent> retry, std::size_t count,
                 const std::function<RetainedInput(std::size_t)> &read);

    // Serialized embedded intake after authorization and receipt lookup. Stage
    // queues a cancellable kairo task and retains its future. The worker must
    // acquire the single-use permit before any model or tool call. Persist
    // returns NotWritten only for a confirmed non-write. ExecutionUncertain requires
    // reconciliation of the original message, never automatic resubmission.
    enum class TurnPersistence { Accepted, NotWritten, Uncertain };
    using TurnPermit = std::function<bool(const OperationContext &)>;
    [[nodiscard]] static Result<void> admit_turn(const std::function<bool(TurnPermit)> &stage,
                                                 const std::function<TurnPersistence()> &persist,
                                                 const std::function<void()> &acknowledge);

    // For embedded owners that have already admitted a task. Runs inline on
    // its kairo worker. The owner remains responsible for intake and delivery.
    [[nodiscard]] static Result<ConversationLoopResult> execute_turn(ModelGateway &,
                                                                     ManagedTurnExecution,
                                                                     std::string message,
                                                                     const OperationContext &);
    // Project admitted catalogs under the same reserved names as open().
    [[nodiscard]] static Result<std::shared_ptr<BuiltinToolRegistry>>
    project_tools(ManagedToolBinding::Catalog local, ManagedToolBinding::Catalog shared,
                  const EnvironmentCapabilities &, ToolGrant);

    // Waits for one bounded turn. Call from a non-worker thread.
    [[nodiscard]] Result<ManagedTurnReceipt> receive(const ConversationMessage &,
                                                     const OperationContext &);
    // Stop submitting input before closing. Call from a non-worker thread.
    [[nodiscard]] Result<TurnEngineShutdown> close();

  private:
    static Result<std::unique_ptr<TurnEngine>> open_owned(TurnEngineConfig, ConversationChannel,
                                                          bool dispatch_only);
    struct CommitmentService;
    struct OwnedServices;
    [[nodiscard]] Result<void> close_owned_services();
    [[nodiscard]] Result<std::shared_ptr<BuiltinToolRegistry>>
    turn_tools(const ConversationRoute &route, const OperationContext &context) const;
    struct Turn;
    [[nodiscard]] bool authorized(const ConversationRoute &) const noexcept;
    [[nodiscard]] SqliteGoalStore *commitment_records(const ConversationRoute &,
                                                      std::optional<SessionId>) const;
    TurnEngine(TurnEngineServices, ConversationChannel);
    [[nodiscard]] Result<void> start_commitments(const std::filesystem::path &);
    [[nodiscard]] Result<void> start_dispatch(const ConversationRoute &, SessionId, ModelGateway &);
    [[nodiscard]] Result<ManagedTaskResult>
    run_admitted_task(const ConversationRoute &, std::string_view title, const OperationContext &,
                      ModelGateway &);
    [[nodiscard]] bool follow_up_current(const ConversationRoute &, const OperationContext &) const;
    [[nodiscard]] Result<ManagedTurnReceipt>
    publish_follow_up(const ConversationRoute &, std::string_view text, const OperationContext &);
    [[nodiscard]] Result<ManagedTurnReceipt> dispatch(const ConversationRoute &,
                                                      const ConversationReply &,
                                                      const OperationContext &, bool has_decision);
    [[nodiscard]] Result<std::string> run_turn(const ConversationRoute &, std::string_view,
                                               const OperationContext &, Turn &);
    [[nodiscard]] Result<ManagedTurnReceipt> reconcile_memory(const ConversationRoute &,
                                                              OperationId, const OperationContext &,
                                                              ManagedTurnReceipt);
    void record_turn(const ConversationRoute &, const TaskSnapshot &, const OperationContext &,
                     ManagedTurnReceipt &receipt, Turn &);
    [[nodiscard]] Result<TaskState> settle(const InputDisposition &, const OperationContext &,
                                           const Result<std::string> &answer);

    std::shared_ptr<OwnedServices> owned_;
    kairo::Executor &executor_;
    MiraRuntime &runtime_;
    InteractionCoordinator &coordinator_;
    ModelGateway &gateway_;
    std::shared_ptr<IEventStore> events_;
    RuntimeId runtime_id_;
    Id128 agent_id_;
    ModelProfileId model_profile_;
    ConversationChannel channel_;
    std::shared_ptr<SqliteConversationIndex> history_index_;
    std::optional<ManagedSocialBinding> social_;
    bool dispatch_only_ = false;
    std::mutex admission_;
    std::mutex follow_up_admission_;
    std::mutex channel_dispatch_;
    std::unique_ptr<CommitmentService> commitments_;
    std::optional<Result<TurnEngineShutdown>> shutdown_;
};

} // namespace mira
