#pragma once

#include <mira/conversation_loop.hpp>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <future>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace kairo {
class Executor;
}

namespace mira {

// Stable child identity plus this exact execution. P0 creates one execution
// per child; future continuation must mint another execution, never reuse it.
struct SubagentHandle final {
    SessionId session_id;
    TaskId task_id;
    OperationId execution_id;
    friend bool operator==(const SubagentHandle &, const SubagentHandle &) = default;
};

enum class SubagentStatus : std::uint8_t {
    Starting,
    Running,
    Answered,
    Failed,
    Cancelled,
    TimedOut
};
[[nodiscard]] std::string subagent_status_name(SubagentStatus status);

struct SubagentSnapshot final {
    SubagentHandle handle;
    std::string profile;
    SubagentStatus status = SubagentStatus::Starting;
    // Bounded result, only populated for Answered. Not a user-facing utterance.
    std::string answer;
    std::string safe_summary;
    std::optional<JsonValue> structured;
    std::optional<ArtifactDescriptor> result_artifact;
    // Claim into the active parent history; does not assert model consumption.
    bool claimed = false;
    // Cancellation is not rollback. These survive all terminal outcomes.
    std::size_t verified_effects = 0;
    bool effects_uncertain = false;
};

enum class SubagentToolAccess : std::uint8_t { StaticReadOnly, Discover };
enum class SubagentEffectStatus : std::uint8_t { Applied, NotApplied, Uncertain };

// Verify the external postcondition, including when dispatch failed/threw.
// Runs inline on the child worker, with the same cancellation/deadline.
using SubagentEffectVerifier = std::function<Result<SubagentEffectStatus>(
    const JsonValue &arguments, const Result<JsonValue> &receipt, const OperationContext &context)>;
struct SubagentTool final {
    BuiltinToolRegistration registration;
    // Required for every side-effecting catalog tool. Not a second dispatch.
    SubagentEffectVerifier verify;
};
// Optional automated policy, evaluated for every selected tool invocation.
// Goal/arguments are untrusted task data, not host grants. No parent ID list.
using SubagentToolAuthorizer =
    std::function<Result<void>(const AgentLoopSpec &child, const BuiltinToolSpec &tool,
                               const JsonValue &arguments, const OperationContext &context)>;
// Optional semantic directory search. Return <=256 IDs from the pinned catalog.
// Empty query bypasses search for deterministic paginated browsing.
using SubagentToolSearch = std::function<Result<std::vector<ToolId>>(
    const std::string &query, const OperationContext &context)>;

// Each factory invocation transfers an exclusive provider to one child.
// Shared transports/registries remain the host's thread-safety responsibility.
struct SubagentResources final {
    std::unique_ptr<IModelProvider> provider;
    std::shared_ptr<BuiltinToolRegistry> tools;
    std::shared_ptr<IArtifactSource> artifacts;
    // Optional explicit supply, e.g. a host-rendered M24 snapshot baseline.
    ModelInputSupplier input_supplier;
    // Discover mode only: trusted, goal-scoped directory, never sent to parent.
    // Max 4096 entries; descriptions <=2048 bytes. Tools/verify own their
    // resource boundaries, idempotency and cross-child serialization.
    std::vector<SubagentTool> tool_catalog;
    SubagentToolAuthorizer authorize_tool;
    SubagentToolSearch search_tools;
};
using SubagentResourceFactory = std::function<Result<SubagentResources>(
    const AgentLoopSpec &child, const OperationContext &context)>;

struct SubagentProfile final {
    std::string name;
    std::string description;
    ModelProfile model;
    ConversationLoopConfig conversation;
    // StaticReadOnly: empty = none, unknown/effect/delegation tools reject.
    std::vector<ToolId> allowed_tools;
    // Discover: leave allowed_tools empty. Supply either a child-scoped catalog
    // view in resources.tools (read-only module entries) or resources.tool_catalog
    // with explicit authorizers and effect verification.
    SubagentToolAccess tool_access = SubagentToolAccess::StaticReadOnly;
    std::size_t max_active_tools = 16; // Discover: 1..64, plus two directory tools.
    SubagentResourceFactory create_resources;
    std::optional<JsonSchema> output_schema;
    std::chrono::milliseconds timeout{60'000};
    std::uint64_t max_input_tokens_per_request = 16'384;
};

struct SubagentConfig final {
    std::size_t max_active = 4;
    std::size_t max_children = 16;
    // One result slot is reserved for every active/unclaimed child.
    std::size_t max_pending_results = 16;
    std::size_t max_prompt_bytes = 16 * 1024;
    std::size_t max_result_bytes = 8 * 1024;
    // Cumulative reserved ceilings, never refunded (including failures).
    // Inputs use Mira's estimate, outputs the requested generation ceiling;
    // these are delegation quotas, not a provider billing guarantee.
    std::uint64_t max_model_requests = 128;
    std::uint64_t max_input_tokens = 2 * 1024 * 1024;
    std::uint64_t max_output_tokens = 128 * 1024;
};

// DEC-099/M34: single-root Harness owner. It creates ordinary no-observation
// child Session/Task identities, isolated ConversationLoops and kairo managed
// blocking-I/O workers. It never initializes or shuts down the Executor.
// Configure profiles/tools before start_parent(); consume the returned future;
// close() from an external owner BEFORE Executor shutdown/destruction.
// No device adapter, recursive delegation, automatic delta merge or replay.
class SubagentCoordinator final {
  public:
    SubagentCoordinator(kairo::Executor &executor, AgentLoopSpec parent,
                        std::shared_ptr<IEventStore> events,
                        std::shared_ptr<IArtifactStore> artifacts, RuntimeId runtime,
                        SubagentConfig config = {});
    ~SubagentCoordinator();
    SubagentCoordinator(const SubagentCoordinator &) = delete;
    SubagentCoordinator &operator=(const SubagentCoordinator &) = delete;

    [[nodiscard]] Result<void> register_profile(SubagentProfile profile);
    // After registering all profiles, register these on the parent's registry.
    // The profile enum/description snapshot seals further profile changes.
    // Uses weak ownership; calls after coordinator destruction fail closed.
    [[nodiscard]] std::vector<BuiltinToolRegistration> tools() const;
    // Parent loop retains references to its gateway; host keeps dependencies
    // alive through future settlement AND close(). One start per coordinator.
    [[nodiscard]] Result<std::shared_future<Result<ConversationLoopResult>>>
    start_parent(std::unique_ptr<ConversationLoop> loop, OperationContext context);

    [[nodiscard]] Result<SubagentHandle> spawn(const std::string &profile, std::string prompt,
                                               const OperationContext &caller);
    [[nodiscard]] Result<SubagentSnapshot> get(const SubagentHandle &handle) const;
    [[nodiscard]] Result<void> cancel(const SubagentHandle &handle);
    void request_cancel();
    // Stops this root task; releasing takeover requires a new observed task,
    // never restarts this coordinator's already cancelled parent.
    void request_human_takeover();
    // Timeout is diagnostic, not forced termination; retain dependencies and
    // retry close after the factory/provider cooperates. Never call from a
    // parent/child callback or worker. Destructor requests cooperative close.
    [[nodiscard]] Result<void> close(std::chrono::milliseconds timeout = std::chrono::seconds(5));

  private:
    struct State;
    std::shared_ptr<State> state_;
};
} // namespace mira
