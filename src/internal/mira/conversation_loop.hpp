#pragma once

#include <mira/agent_loop.hpp>
#include <mira/event_store.hpp>
#include <mira/model_contracts.hpp>
#include <mira/model_gateway.hpp>
#include <mira/tool_executor.hpp>

#include <chrono>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace mira {

// Identifies requests built with the loop's built-in System template.
// Host suppliers must still match their own authorized task and session.
[[nodiscard]] bool is_builtin_conversation_request(const ModelRequest &request) noexcept;

using ConversationToolChoiceSelector =
    std::function<Result<ToolChoice>(const ModelRequest &, const OperationContext &)>;

// DEC-098: trusted host configuration, replacing the entire built-in System
// text (including its tool-use suffix). Never populate from model/tool input.
// Both text and template_id must contain non-whitespace. The ID becomes the
// System item's provenance.source; role and Internal authority stay fixed.
struct ConversationSystemPrompt final {
    std::string text;
    std::string template_id;
    // Host-declared template identity; if absent, SHA-256 of text is used.
    // An explicit all-zero digest is invalid. The rendered text digest is
    // recorded separately so template identity need not equal content hash.
    std::optional<Hash> template_digest{};
};

struct ConversationLoopConfig final {
    std::chrono::milliseconds model_call_deadline{30'000};
    std::optional<ReasoningEffort> reasoning_effort{};
    std::optional<ThinkingMode> thinking{};
    InferOptions inference{};
    // Recent diagnostics only. Eviction never stops work or removes model input.
    std::size_t max_retained_turns = 64;
    // Bounds queued inline bodies and the number of bodies read per drain.
    // Durable external references do not consume inline slots.
    std::size_t max_pending_user_messages = 16;
    // Empty optional selects the built-in prompt and its template digest.
    // Present configuration is validated before callbacks or request assembly;
    // invalid values fail run() with InvalidArgument, never fall back.
    std::optional<ConversationSystemPrompt> system_prompt{};
    // Called only after the original's injection is durable, never for a reminder.
    std::function<void(const std::string &)> input_injected{};
    // Called at the next model-turn boundary when one or more queued user
    // messages are drained. It lets a role update turn-scoped context without
    // changing admission or durable input acknowledgement semantics.
    std::function<void()> turn_boundary{};
};

enum class ConversationOutcome : std::uint8_t {
    Answered,  // The model produced a terminal text answer.
    Failed,    // Non-recoverable failure, refusal or filtering.
    Cancelled, // Cancellation or admission rejection.
};

[[nodiscard]] std::string conversation_outcome_name(ConversationOutcome outcome);

struct ConversationTurnRecord final {
    std::uint64_t turn = 0;
    ModelRequestId model_request;
    std::string summary; // "tool:<wire_name>[;...]" or "answer".
    std::string note;
};

struct ConversationLoopResult final {
    ConversationOutcome outcome = ConversationOutcome::Failed;
    // Recent diagnostic window; total_turns counts all rounds.
    std::vector<ConversationTurnRecord> turns;
    std::uint64_t total_turns = 0;
    std::uint64_t turn_records_dropped = 0;
    std::size_t retained_history_items = 0;
    std::size_t retained_history_bytes = 0;
    // Terminal assistant text; empty unless the outcome is Answered.
    std::string answer;
    std::uint64_t recoveries = 0;
    std::string safe_summary;
    ModelUsage last_usage{};
    std::uint64_t tool_executions = 0;
    // Supplied-input seam totals across the run (DEC-053): items accepted into
    // requests, items dropped by validation or bounds, and supplier failures
    // degraded to diagnostics. All zero without a supplier.
    std::uint64_t supplied_input_items = 0;
    std::uint64_t supplied_input_dropped = 0;
    std::uint64_t supply_degradations = 0;
    // Requests that carried the DEC-088 input-reuse annotation: a host
    // identity with reuse_count >= 2 on an image-bearing supply. Zero without
    // an identity provider or without qualifying supplies.
    std::uint64_t supplied_input_reuse_annotations = 0;
    // Provider output cutoffs followed by a continuation.
    std::uint64_t output_continuations = 0;
    // Requests whose tool-history replay came from the host compaction seam
    // (DEC-088 follow-up), and requests where the seam degraded to the raw
    // replay (Error, exception, empty or invalid result). Both zero without
    // a transformer or an empty history.
    std::uint64_t history_transforms = 0;
    std::uint64_t history_transform_degradations = 0;

    // The last complete provider request's context admission. This is an
    // observation of the actual assembled request, not a Harness budget.
    // Consumers may use its budget/checkpoint signal and per-item accounting
    // to trigger memory consolidation without inventing a second tokenizer.
    std::optional<PreparedModelContext> last_context_admission{};
    // History present immediately before that admitted provider request. It
    // lets the role runtime map admission accounting back to its own history;
    // it is not a second copy of the durable conversation state.
    std::vector<ModelInputItem> last_request_history{};

    // Only this run's durable outward tool receipts. The event log owns recovery.
    std::vector<EventId> publication_receipts{};

    // Durable ConversationSettled append, when the configured store confirms it.
    // Consumers must still validate outcome and linked answer evidence.
    std::optional<AppendReceipt> settlement_receipt{};
    // Correlation only. Even a buffered store can acknowledge these IDs.
    EventId answer_event{};
    EventId settlement_event{};
};

// Declared per-request bounds (RULE-08) for the supplied-input seam. Items
// beyond a bound are dropped in supply order and counted on the event surface
// and in ConversationLoopResult — never silently.
struct ModelInputSupplyOptions final {
    // Max supplied items folded into one request.
    std::size_t max_items = 8;
    // Max summed ImagePart artifact bytes folded into one request; an item
    // whose images would push the total over the bound is dropped whole.
    std::uint64_t max_image_bytes = 8ULL * 1024ULL * 1024ULL;

    [[nodiscard]] Result<void> validate() const;
};

// Host-controlled per-request structured input supply (DEC-053, issue #85 /
// MIRA-20261009-001): lets a host tool hand images (e.g. a screenshot artifact)
// to the next model turn as canonical ImageParts. Resolved exactly once per
// assembled request, after tool rounds complete and before the model call; an
// empty vector is the normal no-injection state. An Error return is a supply
// failure that degrades to a visible diagnostic instead of blocking the loop.
// Identity gating (task / session / epoch) closes inside the callback, which
// receives the running spec. Called synchronously on the run() caller's worker:
// keep it bounded and free of blocking work, like WorkingContextSupplier.
using ModelInputSupplier =
    std::function<Result<std::vector<ModelInputItem>>(const AgentLoopSpec &)>;

// Host-asserted cross-turn identity of the supplied input (DEC-088, follow-up
// to the DEC-053 seam). The loop is constructed per run and never sees prior
// runs, so only the host can count how often identical content has been
// re-offered across its dialog turns; the loop only renders the annotation.
// content_digest documents the identity the count refers to (truncated on the
// event surface), reuse_count is the number of consecutive identical
// re-offers before this request (0 = first supply) and semantic_label is
// rendered verbatim in the note (a generic fallback applies when empty).
struct InputReuseMeta final {
    std::string content_digest;
    std::uint32_t reuse_count = 0;
    std::string semantic_label;
};

// Optional per-request identity resolution with the same call discipline as
// ModelInputSupplier: resolved exactly once per assembled request, on the
// run() caller's worker, bounded and free of blocking work. An empty optional
// supplies no identity; an exception skips the annotation for that request
// with a visible degradation event.
using ModelInputIdentityProvider =
    std::function<std::optional<InputReuseMeta>(const AgentLoopSpec &)>;

// Optional host compaction seam over the canonical tool-history replay
// Optional synchronous compaction before request assembly. Commit valid
// User/Assistant history with complete tool pairs and the latest round intact.
// On error or invalid output, emit a diagnostic and keep the original history.
using HistoryTransformer =
    std::function<Result<std::vector<ModelInputItem>>(const std::vector<ModelInputItem> &history)>;

// DEC-099: explicit owner-supplied continuation, not user-authored input.
// Called before each request (wait=false) and before accepting terminal text
// (wait=true). The latter may wait cooperatively on the caller's managed I/O
// worker for outstanding work. Empty means no continuation. Errors/exceptions
// fail closed. Each item must be nonempty. The loop fixes
// User role, Internal authority and provenance. Configure before run().
using ConversationContinuationSource = std::function<Result<std::vector<std::string>>(
    const AgentLoopSpec &, const OperationContext &, bool wait)>;
// Called after continuation items have been accepted into a complete model request.
// This is an observable handoff into model judgment, not proof that the model
// semantically relied on the result.
using ConversationContinuationObserver =
    std::function<Result<void>(const AgentLoopSpec &, std::size_t item_count)>;

// The conversational adapter of the shared step driver. There is no environment, no
// observation and no device verification: a plain text answer is the terminal
// state. Tool rounds ride the canonical ToolCallPart/ToolResultPart items, so
// providers see native function_call/function_call_output semantics instead of
// flattened JSON text.
//
// Like AgentLoop, each turn is a bounded work unit; cancellation, admission
// rejection and terminal answers stop the loop before any new tool executes.
// It owns an input queue, not a thread or scheduler.
class ConversationLoop final {
  public:
    // A role owns one chronological working history across idle periods. Only
    // the running loop writes it. Notifications append after completed work.
    ConversationLoop(ModelGateway &gateway, ConversationLoopConfig config = {},
                     std::vector<ModelInputItem> *working_history = nullptr);
    // Called only by the role owner after checking cancellation. This is
    // private working context, not evidence of delivery to an external party.
    void retain_role_output(std::string answer);
    [[nodiscard]] bool has_pending_input() const { return inbox_->pending(); }

    void set_event_store(std::shared_ptr<IEventStore> events, RuntimeId runtime, SessionId session);
    void set_tool_registry(std::shared_ptr<BuiltinToolRegistry> tools);
    // DEC-097: same fail-closed per-request selection contract as AgentLoop.
    void set_tool_selector(ToolSelector selector);
    // Chooses a request policy after filtering its visible tools. The host
    // may use the current history to release a forced choice on later turns.
    void set_tool_choice_selector(ConversationToolChoiceSelector selector);

    // Attaches the optional supplied-input seam (DEC-053) and its per-request
    // bounds. Without a supplier, request assembly stays unchanged byte for
    // byte. With one, each assembled request resolves the callback exactly
    // once and folds the surviving content parts into that request's primary
    // user item under the loop's own envelope (User role, request.v1
    // provenance, Internal authority — host input is never elevated);
    // supply attribution rides the ModelInputSupplied event and the result
    // counters. The run's tool-history replay never copies supplied content,
    // so nothing accumulates across turns (hosts re-offer per turn if
    // wanted). Only TextPart/ImagePart/FilePart are accepted; items that fail
    // validation or bounds are dropped with a visible count. Supply failures
    // (Error or exception) degrade to one diagnostic and never block the
    // loop. Wire once before run(), like the other setters.
    void set_model_input_supplier(ModelInputSupplier supplier,
                                  ModelInputSupplyOptions options = ModelInputSupplyOptions{});

    // Attaches the optional DEC-088 input-reuse identity seam. Without one,
    // request assembly stays unchanged byte for byte. With one, an identity
    // whose reuse_count reaches 2 (the third consecutive identical supply) and
    // whose supply carries an image appends one Internal-authority system note
    // as the last part of the primary user envelope — never the system role,
    // never host-elevated. The count is trusted host state: the loop cannot
    // observe prior runs. Wire once before run(), like the other setters.
    void set_model_input_identity(ModelInputIdentityProvider identity);

    // Attaches the optional history compaction seam (DEC-088 follow-up).
    // Without one, the canonical tool-history replay stays unchanged byte
    // for byte. With one, each assembled request whose history is non-empty
    // hands that history to the callback once and replays the returned list
    // instead; the run result counts applied transforms and degradations,
    // and both surface as loop events. Degradation shapes (Error, exception,
    // empty or structurally invalid result) fall back to the raw replay —
    // the seam can rewrite or shrink the replay, never block the loop or
    // strip its history silently. Wire once before run(), like the other
    // setters.
    // The loop commits valid transformed history for subsequent turns.
    // It additionally validates complete call/result groups and an unchanged
    // latest-round suffix, including signed thinking. On degradation the raw
    // history remains; exceeding its active capacity fails visibly.
    void set_history_transformer(HistoryTransformer transformer);

    void set_continuation_source(ConversationContinuationSource source);
    // Records when returned continuation items entered a successfully assembled
    // model request. The observer runs on the loop worker and may fail the request.
    void set_continuation_observer(ConversationContinuationObserver observer);

    // Queues one user message for injection at the next turn boundary
    // (M28/DEC-068 §4.4). This is the symmetric counterpart of
    // AgentLoop::enqueue_user_message: the queue is bounded, the overflow
    // rejects the enqueue with ResourceExhausted, and the messages are
    // drained at turn boundaries and stay in context for the rest of the
    // run. The original is recorded even for segmented reading. Hosts
    // must apply their own redaction policy before enqueueing.
    [[nodiscard]] Result<void> enqueue_user_message(std::string message,
                                                    loop_support::Inbox::OriginalReader read = {});

    [[nodiscard]] Result<ConversationLoopResult> run(const AgentLoopSpec &spec,
                                                     const OperationContext &context);

  private:
    struct SuppliedInput final {
        std::vector<ModelContentPart> parts;
        std::size_t offered = 0;
        std::size_t accepted = 0;
        std::size_t dropped = 0;
        std::map<std::string, std::int64_t> drop_reasons;
        std::uint64_t image_bytes = 0;
        bool degraded = false;
        // DEC-088: host identity resolved for this request (nullopt without a
        // provider, on an exception or with nothing accepted) and whether the
        // reuse note qualifies to render on it.
        std::optional<InputReuseMeta> reuse;
        bool annotate_reuse = false;
    };

    [[nodiscard]] Result<ModelRequest>
    build_request(class ToolDiscovery &discovery, const AgentLoopSpec &spec,
                  const std::vector<ModelInputItem> &history, const std::string &feedback,
                  const std::vector<TextPart> &user_instructions, const SuppliedInput &supplied,
                  const OperationContext &context);
    // Resolves the seam once for the request being assembled (DEC-053):
    // validates and bounds the offered items, forces the untrusted envelope and
    // flattens the surviving parts. Never fails — supply errors and exceptions
    // degrade to a visible diagnostic and an empty part list.
    [[nodiscard]] SuppliedInput resolve_supplied_input(const AgentLoopSpec &spec);
    // Resolves the history compaction seam once for the request being
    // assembled (DEC-088 follow-up). Nullopt keeps the raw replay; every
    // failure shape — exception, Error, empty or structurally invalid
    // result — degrades to the raw replay with a visible event.
    [[nodiscard]] std::optional<std::vector<ModelInputItem>>
    apply_history_transform(const AgentLoopSpec &spec, const std::vector<ModelInputItem> &history,
                            ConversationLoopResult &result, std::size_t protected_items);
    [[nodiscard]] Result<std::vector<ModelInputItem>>
    collect_continuation(const AgentLoopSpec &spec, const OperationContext &context, bool wait);
    std::optional<AppendReceipt> emit(const AgentLoopSpec &spec, std::string type,
                                      JsonValue summary, EventClass classification,
                                      EventId *correlation = nullptr) const;

    ModelGateway &gateway_;
    ConversationLoopConfig config_;
    std::shared_ptr<IEventStore> events_;
    RuntimeId runtime_;
    SessionId session_;
    std::shared_ptr<BuiltinToolRegistry> tools_;
    ToolSelector tool_selector_;
    ConversationToolChoiceSelector tool_choice_selector_;
    ModelInputSupplier input_supplier_;
    ModelInputIdentityProvider identity_provider_;
    HistoryTransformer history_transformer_;
    ConversationContinuationSource continuation_source_;
    ConversationContinuationObserver continuation_observer_;
    ModelInputSupplyOptions supply_options_{};
    // Indirection keeps the conversational adapter movable.
    std::vector<ModelInputItem> *working_history_;
    std::shared_ptr<loop_support::Inbox> inbox_;
};

} // namespace mira
