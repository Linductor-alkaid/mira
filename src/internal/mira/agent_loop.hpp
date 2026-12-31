#pragma once

#include <mira/action_dispatcher.hpp>
#include <mira/agent_models.hpp>

#include "agent_role.hpp"

#include <mira/context_working_context.hpp>
#include <mira/environment.hpp>
#include <mira/event_store.hpp>
#include <mira/model_gateway.hpp>
#include <mira/model_schema.hpp>
#include <mira/observation.hpp>
#include <mira/tool_executor.hpp>

#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

namespace mira {

// The standard discrete-action decision schema for the M3 agent loop. The
// schema is part of the loop contract: its digest is recorded with every
// request and replay validates against the same subset.
[[nodiscard]] JsonSchema agent_decision_schema();

enum class LoopOutcome : std::uint8_t {
    Completed, // Task agent judged the goal met on the current observation.
    Failed,    // Non-recoverable failure or the model declared failure.
    Cancelled, // Cancellation or admission rejection.
};

[[nodiscard]] std::string loop_outcome_name(LoopOutcome outcome);

enum class StepPhase : std::uint8_t {
    Observed,
    Reasoned,
    Acted,
    Verified,
    Recovering,
};

struct LoopStepRecord final {
    std::uint64_t step = 0;
    StepPhase phase = StepPhase::Observed;
    ObservationId observation;
    ModelRequestId model_request;
    std::optional<Hash> decision_digest;
    std::string action_summary;
    bool verified = false;
    std::string note;
};

struct AgentLoopResult final {
    LoopOutcome outcome = LoopOutcome::Failed;
    std::vector<LoopStepRecord> steps;
    std::string safe_summary;
    std::uint64_t recoveries = 0;
    std::uint64_t repairs = 0;
    // Native, minimized observation evidence. Only a committed task may publish it.
    std::optional<JsonValue> task_evidence{};
};

struct AgentLoopConfig final {
    std::chrono::milliseconds model_call_deadline{30'000};
    // Observation freshness expectations for verification captures.
    std::chrono::milliseconds observation_max_age{2'000};
    // Bounded user-message queue; overflow rejects the enqueue.
    std::size_t max_pending_user_messages = 16;
};

struct AgentLoopSpec final {
    TaskId task_id;
    SessionId session_id;
    std::uint64_t task_epoch = 0;
    std::string goal;
    ModelProfileId profile_id; // Fixed profile only when models is absent.
    std::vector<std::string> constraints{};
    // Role identity is carried by the shared loop rather than selecting a
    // separate loop implementation. The current task activation is explicit;
    // future role activation must preserve the same context isolation.
    AgentRole role = AgentRole::Task;
    std::shared_ptr<AgentModels> models{};
};

// DEC-097: called once per assembled request on run()'s worker. The request
// is complete and tools contains the full registry snapshot. Return ordered
// registered IDs (empty = no tools). Errors, exceptions, unknown/duplicate IDs
// fail closed before infer. Keep bounded and nonblocking; configure before run.
// Gateway retries reuse the selection; newly assembled requests resolve again.
using ToolSelector =
    std::function<Result<std::vector<ToolId>>(const AgentLoopSpec &, const ModelRequest &)>;

// M25 (DEC-045): rendering bounds for the optional Working Context supply
// seam (RULE-08, documented defaults). Content beyond a bound is dropped in
// the fixed Layer 0 conversion order (section declaration order, then entry
// order) and a truncation marker is appended.
struct WorkingContextSeamOptions final {
    std::size_t max_items = 32;
    std::size_t max_chars = 8'192;

    [[nodiscard]] Result<void> validate() const;
};

// Read-only snapshot supply callback, resolved exactly once per assembled
// request. A nullopt payload is the normal empty state (no committed snapshot
// for the session); an Error result is a supply failure that degrades to a
// visible diagnostic instead of blocking the loop. Store access and any extra
// gating the host requires (e.g. an environment epoch it observed) close
// inside the callback.
using WorkingContextSupplier = std::function<Result<std::optional<WorkingContextSnapshot>>()>;

namespace loop_support {
// A role notification waits for the next request; it is not a correction to an
// in-flight operation. Both use the same bounded queue and drain.
class Inbox final {
  public:
    enum class Mode { Correction, Notification };
    struct Original {
        EventId id;
        std::string display;
        Sha256Digest digest;
    };
    using AcknowledgeReminder = std::function<Result<void>()>;
    struct OriginalReader {
        std::function<Result<Original>()> load;
        AcknowledgeReminder acknowledge_reminder;
    };
    struct Injection {
        TextPart part;
        std::optional<EventId> original_id;
        JsonValue summary;
        AcknowledgeReminder acknowledge_reminder;
    };
    explicit Inbox(Mode mode = Mode::Correction) : mode_(mode) {}
    [[nodiscard]] bool interrupts() { return mode_ == Mode::Correction && pending(); }
    [[nodiscard]] Result<void> enqueue(std::size_t limit, std::string message,
                                       Error (*make_error)(ErrorCode, std::string),
                                       OriginalReader read = {});
    [[nodiscard]] bool pending() {
        std::lock_guard lock(mutex);
        return !messages.empty();
    }
    [[nodiscard]] Result<std::vector<Injection>> drain(std::size_t limit);

  private:
    const Mode mode_;
    std::mutex mutex;
    struct Message {
        TextPart part;
        OriginalReader read;
    };
    std::deque<Message> messages;
    std::size_t inline_count = 0;
};
} // namespace loop_support

// Drives Observe -> Reason -> Plan -> Act -> Verify over one environment and
// the model gateway. Each iteration is a bounded work unit; cancellation,
// admission rejection and terminal states stop the loop before any new
// action is dispatched.
//
// With a tool registry attached (DEC-015), tool proposals execute through the
// BuiltIn boundary and their results feed the next request. Without one, tool
// proposals settle the loop as Failed. User messages (DEC-016) can be enqueued
// from any thread while run() executes; they are drained at step boundaries
// and stay in context for the rest of the run.
class AgentLoop final {
  public:
    AgentLoop(std::shared_ptr<IEnvironment> environment, ModelGateway &gateway,
              AgentLoopConfig config = AgentLoopConfig{});

    void set_event_store(std::shared_ptr<IEventStore> events, RuntimeId runtime, SessionId session);
    void set_tool_registry(std::shared_ptr<BuiltinToolRegistry> tools);
    // Without a selector all registered tools remain exposed; no auto-truncation.
    void set_tool_selector(ToolSelector selector);

    void set_children(std::shared_ptr<class SubagentCoordinator> children) {
        children_ = std::move(children);
    }
    void set_prior_work(std::vector<std::string> evidence) { prior_work_ = std::move(evidence); }
    // Mandatory for input actions. Missing wiring fails closed before execute.
    // Configure before run(); use the same session/event stream as the loop.
    void set_action_dispatcher(std::shared_ptr<JournaledActionDispatcher> dispatcher);

    // M25 (DEC-045): attaches the optional read-only snapshot supply seam and
    // its rendering bounds. Without a supplier, request assembly stays
    // unchanged byte for byte. With one, each assembled request resolves the
    // callback exactly once and renders the session's committed snapshot —
    // only when it describes exactly this task frame (session / task /
    // task_epoch identity gate) — as a labeled block between the user context
    // block and the tool result block. Supply failures degrade to a visible
    // diagnostic and never block the loop. Wire once before run(), like the
    // other setters.
    void set_working_context_supplier(WorkingContextSupplier supplier,
                                      WorkingContextSeamOptions options = {});

    // Queues one user message for injection at the next step boundary.
    // Rejects when the bounded queue is full or the message is empty. Text is
    // stored and replayed into model requests verbatim: hosts must apply
    // their own redaction policy before enqueueing (DEC-016).
    [[nodiscard]] Result<void> enqueue_user_message(std::string message);

    [[nodiscard]] Result<AgentLoopResult> run(const AgentLoopSpec &spec,
                                              const OperationContext &context);

  private:
    [[nodiscard]] Result<Observation>
    observe_once(const AgentLoopSpec &spec, const OperationContext &context, ObservationMode mode);
    [[nodiscard]] Result<ModelRequest>
    build_request(class ToolDiscovery &discovery, const AgentLoopSpec &spec,
                  const Observation &observation, const std::string &extra_instruction,
                  const std::vector<TextPart> &user_instructions,
                  const std::vector<ToolExecutionRecord> &tool_results,
                  const std::vector<std::string> &findings);
    void emit(const AgentLoopSpec &spec, std::string type, JsonValue summary,
              EventClass classification) const;
    // Consumes the supply seam once (M25/DEC-045) and returns the labeled
    // snapshot block for this step; nullopt when nothing is injected (no
    // supplier attached, normal empty state, identity mismatch, degraded
    // supply — the last two each leave one diagnostic on the event surface).
    [[nodiscard]] std::optional<ModelInputItem>
    build_working_context_block(const AgentLoopSpec &spec);

    std::shared_ptr<IEnvironment> environment_;
    ModelGateway &gateway_;
    AgentLoopConfig config_;
    std::shared_ptr<IEventStore> events_;
    RuntimeId runtime_;
    SessionId session_;
    std::shared_ptr<BuiltinToolRegistry> tools_;
    ToolSelector tool_selector_;
    std::shared_ptr<JournaledActionDispatcher> action_dispatcher_;
    std::shared_ptr<SubagentCoordinator> children_;
    std::vector<std::string> prior_work_;
    loop_support::Inbox inbox_;
    WorkingContextSupplier working_context_supplier_;
    WorkingContextSeamOptions seam_options_;
};

// Compiles one validated decision into the platform-neutral input sequence.
// Coordinates are canonical [0, 1]; anything outside fails closed.
[[nodiscard]] Result<InputSequence> compile_discrete_action(const JsonValue &decision);

} // namespace mira
