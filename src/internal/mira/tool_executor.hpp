#pragma once

#include <mira/core_contracts.hpp>
#include <mira/environment.hpp>
#include <mira/model_contracts.hpp>
#include <mira/model_tool.hpp>
#include <mira/text_segmentation.hpp>

#include <cstddef>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_set>
#include <variant>
#include <vector>

namespace mira {

struct OperationIdHash final {
    std::size_t operator()(const OperationId &id) const noexcept { return Id128Hash{}(id.value); }
};

// Bounded summary text shared by the tool surfaces (BuiltIn executor records,
// MCP tool module records, reference projections): truncates to at most
// `limit` bytes without splitting a character, and marks the cut with an
// ellipsis. Tool records are model-facing, so they never grow unbounded even
// when a tool result or error detail does.
[[nodiscard]] inline std::string truncate_text(std::string text, std::size_t limit) {
    if (text.size() > limit) {
        text = std::string(truncate_utf8(text, limit)) + "...";
    }
    return text;
}

// ---------------------------------------------------------------------------
// BuiltIn tool execution boundary (DEC-015)
// ---------------------------------------------------------------------------

// One in-process BuiltIn tool registration. The spec is the full public
// description: everything the model sees and everything the executor verifies
// against at dispatch time. Registering a tool never grants authority; the
// model only reaches a tool through ModelRequest.tools and resolve_tool_calls.
struct BuiltinToolSpec final {
    ToolId tool_id = ToolId::generate();
    SemanticVersion version{1, 0, 0};
    // Provider-visible alias; unique within one registry and never a hosted
    // provider tool name ("bash", "web_search", ...).
    std::string wire_name;
    std::string description;
    JsonSchema parameters_schema;
    bool has_side_effects = false;
};

// Executes one call inline on the caller's worker. Handlers must stay bounded,
// poll OperationContext cancellation between blocking slices and must not
// throw (the registry converts an escaping exception into a failed record).
// Tool-visible arguments were already schema-validated by the registry.
using BuiltinToolHandler =
    std::function<Result<JsonValue>(const JsonValue &arguments, const OperationContext &context)>;

// The minimal BuiltIn execution boundary ahead of the DEC-009 module system:
// a name -> handler table with fail-closed dispatch. Unknown tools, identity
// mismatches against the exposed snapshot are rejected. The public execute
// path enforces at-most-once dispatch per OperationId (W-02); the private
// continuous-loop path relies on its forward-only request ownership below.
// Model-attributable failures (invalid arguments, handler error) come back as
// failed ToolExecutionRecords for the model. Cancellation and MCP dispatcher
// infrastructure errors propagate as Result errors.
class BuiltinToolRegistry final {
  public:
    BuiltinToolRegistry() = default;
    ~BuiltinToolRegistry() = default;
    BuiltinToolRegistry(const BuiltinToolRegistry &) = delete;
    BuiltinToolRegistry &operator=(const BuiltinToolRegistry &) = delete;

    // Fails closed on: empty identity/description, hosted wire names, schemas
    // outside the supported subset, and duplicate wire names or tool ids.
    [[nodiscard]] Result<void> register_tool(BuiltinToolSpec spec, BuiltinToolHandler handler);

    // Deterministic snapshot (sorted by wire_name) for ModelRequest.tools.
    [[nodiscard]] std::vector<ExposedToolSpec> exposed_tools() const;

    // Registered count, including entries currently hidden by authorization.
    [[nodiscard]] std::size_t size() const;
    // Legacy direct-dispatch tombstones; continuous-loop dispatch uses its
    // private, forward-only request ownership instead of retaining old IDs.
    [[nodiscard]] std::size_t retained_dispatch_count() const;

    // Executes one resolved proposal. The proposal must reference the same
    // tool identity that was exposed to the producing request; a registry
    // mutated between exposure and dispatch fails closed.
    [[nodiscard]] Result<ToolExecutionRecord> execute(const ToolProposal &proposal,
                                                      const OperationContext &context);

  private:
    friend class TurnEngine;
    friend class ConversationLoop;
    friend struct BasicToolOperations;
    // Installed once before publishing a work-scoped registry. Only a successful
    // model round can acknowledge a previous native read, never dispatch itself.
    std::function<void(const std::vector<ModelInputItem> &, const OperationContext &)>
        acknowledge_reads_;
    friend class ToolCatalog;
    friend class ToolDiscovery;
    using ProposalHandler =
        std::function<Result<ToolExecutionRecord>(const ToolProposal &, const OperationContext &)>;
    using Handler = std::variant<BuiltinToolHandler, ProposalHandler>;
    [[nodiscard]] Result<void> insert(ExposedToolSpec spec, Handler handler,
                                      std::function<bool()> visible = {});
    // Only the synchronous forward-only loop may use this path: proposals
    // must come from one fresh gateway request and are visited exactly once.
    // No proposal is accepted from a caller, persisted or replayed by run().
    [[nodiscard]] Result<ToolExecutionRecord>
    execute_loop_proposal(const ToolProposal &proposal, const OperationContext &context);
    [[nodiscard]] Result<ToolExecutionRecord> execute_impl(const ToolProposal &proposal,
                                                           const OperationContext &context,
                                                           bool retain_dispatch);
    struct Entry final {
        ExposedToolSpec spec;
        Handler handler;
        std::function<bool()> visible;
    };

    mutable std::mutex mutex_;
    std::vector<std::shared_ptr<const Entry>> tools_; // Sorted by wire_name.
    std::unordered_set<OperationId, OperationIdHash> dispatched_;
};

struct BuiltinToolRegistration final {
    BuiltinToolSpec spec;
    BuiltinToolHandler handler;
};

// Reference BuiltIn tool: waits a bounded duration (0..10000 ms) polling
// cancellation. Read-only with respect to the environment; hosts register it
// explicitly through the same boundary as their own tools.
[[nodiscard]] BuiltinToolRegistration make_wait_tool();

} // namespace mira
