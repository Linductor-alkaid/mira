#pragma once

// Internal to the model layer: small helpers shared by the device agent loop
// and the conversational loop.

#include "tool_discovery.hpp"
#include <mira/agent_loop.hpp>
#include <mira/event_store.hpp>
#include <mira/model_contracts.hpp>
#include <mira/model_digest.hpp>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <deque>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace mira::loop_support {
inline constexpr std::string_view kConversationSystem =
    "mira.conversation-loop.system.continuous.v2";

inline void append_goal(ModelInputItem &item, std::string label, const AgentLoopSpec &spec) {
    TextPart text;
    text.sensitivity = Sensitivity::Internal;
    text.text = std::move(label) + spec.goal;
    item.content.emplace_back(std::move(text));
    for (const auto &constraint : spec.constraints) {
        TextPart part;
        part.sensitivity = Sensitivity::Internal;
        part.text = "Task constraint: " + constraint;
        item.content.emplace_back(std::move(part));
    }
}

inline bool is_conversation_system(std::string_view source) {
    return source == kConversationSystem;
}

[[nodiscard]] inline OperationContext model_context(OperationContext context,
                                                    const ModelRequest &request,
                                                    std::chrono::milliseconds limit) {
    context.operation = request.operation_id;
    const auto deadline = std::chrono::steady_clock::now() + limit;
    if (!context.deadline || deadline < *context.deadline)
        context.deadline = deadline;
    return context;
}

[[nodiscard]] inline bool stopped(const OperationContext &context, auto &result) {
    using Outcome = decltype(result.outcome);
    const bool cancelled = context.cancelled();
    if (!cancelled && !context.expired(Timestamp::now()))
        return false;
    result.outcome = cancelled ? Outcome::Cancelled : Outcome::Failed;
    result.safe_summary = cancelled ? "cancellation requested" : "deadline expired";
    return true;
}

inline void record_refresh(auto &result, std::string &note, bool stale_context) {
    ++result.recoveries;
    note = stale_context ? "context changed; rebuilding from current state"
                         : "new user input; discard old output and rebuild";
}

// A pending correction can invalidate a usable response, never revive a
// terminal call. Only the gateway knows whether a rejected context can refresh.
[[nodiscard]] inline bool model_stopped(const OperationContext &context,
                                        const Result<ModelCallOutcome> &call, auto &result) {
    using Outcome = decltype(result.outcome);
    if (stopped(context, result))
        return true;
    if (!call) {
        const bool cancelled = call.error().code == ErrorCode::Cancelled;
        result.outcome = cancelled ? Outcome::Cancelled : Outcome::Failed;
        result.safe_summary = cancelled ? "model call was cancelled"
                                        : "model call failed: " + call.error().safe_message;
        return true;
    }
    const auto &outcome = call.value();
    if (!outcome.admitted) {
        if (outcome.context_refreshable)
            return false;
        result.outcome = Outcome::Cancelled;
        result.safe_summary = outcome.rejection_reason;
        return true;
    }
    const auto parsed = outcome.parse.outcome;
    if (parsed == DecisionParseOutcome::Refused ||
        parsed == DecisionParseOutcome::ContentFiltered || parsed == DecisionParseOutcome::Failed) {
        result.outcome = Outcome::Failed;
        result.safe_summary = parsed == DecisionParseOutcome::Failed
                                  ? "model call failed: provider reported failure"
                                  : "model refused or was filtered; no policy bypass";
        return true;
    }
    return false;
}

// One synchronous advancement policy. Only the shape of the input, protocol
// recovery, effect/answer verification and diagnostic projection vary by task.
enum class Advance { Ready, Next, Stop, Refresh };

struct Driver final {
    const OperationContext &context;
    ModelGateway &gateway;
    std::chrono::milliseconds call_deadline;
    InferOptions options;
    Inbox &inbox;
    std::string feedback{};

    template <class Record>
    void drive(auto &result, auto prepare, auto recover, auto apply, auto retain) {
        while (!stopped(context, result)) {
            Record record;
            auto request = prepare(record);
            if (stopped(context, result))
                break;
            if (!request) {
                // Only a failed observation can request a fresh preparation.
                if (request.error().retryable && request.error().code != ErrorCode::Cancelled) {
                    ++result.recoveries;
                    retain(std::move(record), true);
                    continue;
                }
                using Outcome = decltype(result.outcome);
                result.outcome = request.error().code == ErrorCode::Cancelled ? Outcome::Cancelled
                                                                              : Outcome::Failed;
                result.safe_summary = request.error().safe_message;
                break;
            }
            feedback.clear();
            record.model_request = request.value().request_id;
            const auto operation = model_context(context, request.value(), call_deadline);
            const auto refresh = [&](bool stale) {
                record_refresh(result, record.note, stale);
                retain(std::move(record), true);
            };
            if (stopped(operation, result))
                break;
            if (inbox.interrupts()) {
                refresh(false);
                continue;
            }
            auto call = gateway.infer(request.value(), operation, options);
            const auto recovery = recover(record, request.value(), operation, call);
            if (recovery == Advance::Stop)
                break;
            if (recovery == Advance::Next) {
                retain(std::move(record), false);
                continue;
            }
            if (model_stopped(operation, call, result)) {
                if (call && call.value().admitted)
                    retain(std::move(record), false);
                break;
            }
            if (!call.value().admitted || inbox.interrupts()) {
                refresh(!call.value().admitted);
                continue;
            }
            const auto next = apply(record, request.value(), call.value());
            if (next == Advance::Refresh)
                refresh(false);
            else
                retain(std::move(record), false);
            if (next == Advance::Stop)
                break;
        }
    }
};

inline Result<ModelRequest> assembled(Result<ModelRequest> request) {
    if (!request) {
        auto error = request.error();
        error.retryable = false;
        error.safe_message = "request assembly failed: " + error.safe_message;
        return error;
    }
    return request;
}

inline bool violates_tool_choice(const ToolChoice &choice, const ModelCallOutcome &outcome) {
    if (choice.mode == ToolChoiceMode::Auto ||
        outcome.response.status != ModelCompletionStatus::Completed)
        return false;
    const bool has_call = std::ranges::any_of(outcome.response.output, [](const auto &item) {
        return std::holds_alternative<ToolCallOutput>(item);
    });
    if (choice.mode == ToolChoiceMode::None)
        return has_call;
    if (!has_call)
        return true;
    return choice.mode == ToolChoiceMode::Named && outcome.tool_proposals &&
           std::ranges::any_of(outcome.tool_proposals->proposals,
                               [&](const ToolProposal &proposal) {
                                   return proposal.tool_id != choice.required_tool;
                               });
}

// Keep the operation identity identical on both sides of the dispatch boundary.
[[nodiscard]] inline JsonValue::Object tool_event_detail(const ToolProposal &proposal) {
    return {{"wire_name", proposal.wire_name},
            {"operation_id", proposal.operation_id.to_string()},
            {"has_side_effects", proposal.has_side_effects},
            {"arguments_digest", proposal.arguments_digest.to_string()}};
}

// Close native call/result groups without executing proposals overtaken by
// a user correction. This is a failure receipt, never an execution receipt.
[[nodiscard]] inline ToolExecutionRecord superseded_tool_result(const ToolProposal &proposal) {
    ToolExecutionRecord record;
    record.provider_call_id = proposal.provider_call_id;
    record.tool_id = proposal.tool_id;
    record.failed = true;
    record.safe_error_summary = "not executed: superseded by new user input";
    record.result = JsonValue::Object{{"error", "superseded_by_user_input"}, {"executed", false}};
    return record;
}

// One resolved batch, borrowed for this step only. Both loops project the same
// dispatch receipts into their own model input; neither re-executes a proposal.
struct ToolBatch final {
    ToolDiscovery &discovery;
    const std::optional<ToolProposalBatch> &batch;
    std::uint64_t &executions;
    [[nodiscard]] const char *rejection() const {
        if (!discovery.has_registry())
            return "tool proposals require a tool registry; none is attached";
        if (!batch || batch->empty())
            return "tool proposal batch carried no executable proposal";
        return nullptr;
    }

    template <class Emit, class Feedback>
    [[nodiscard]] Result<void> execute(const OperationContext &context, std::string &summary,
                                       Inbox &inbox, Emit emit, Feedback feedback) const {
        for (const auto &proposal : batch->proposals) {
            const bool cancelled = context.cancelled();
            if (cancelled || context.expired(Timestamp::now())) {
                Error error;
                error.code = cancelled ? ErrorCode::Cancelled : ErrorCode::DeadlineExceeded;
                error.safe_message = cancelled ? "cancellation requested during tool execution"
                                               : "deadline expired during tool execution";
                return error;
            }
            const bool skipped = inbox.interrupts();
            auto record = skipped ? Result<ToolExecutionRecord>{superseded_tool_result(proposal)}
                                  : discovery.execute(proposal, context);
            if (!record) {
                feedback(proposal, nullptr, false);
                auto error = record.error();
                error.safe_message = error.code == ErrorCode::Cancelled
                                         ? "tool execution was cancelled"
                                         : "tool execution rejected: " + error.safe_message;
                return error;
            }
            if (!skipped && executions != UINT64_MAX)
                ++executions;
            auto detail = tool_event_detail(proposal);
            detail.emplace_back("failed", record.value().failed);
            if (record.value().execution_uncertain)
                detail.emplace_back("execution_uncertain", true);
            // Preserve the link to the independent task, not the tool result payload.
            if (proposal.wire_name == "create_task" && !record.value().failed) {
                const auto *id = record.value().result.find("task_id");
                if (id && id->as_string() && TaskId::parse(*id->as_string()))
                    detail.emplace_back("created_task_id", *id->as_string());
            }
            emit(skipped ? "ToolSkipped" : "ToolExecuted", std::move(detail));
            if (!summary.empty())
                summary += ";";
            summary += "tool:" + proposal.wire_name;
            feedback(proposal, &record.value(), skipped);
        }
        return {};
    }
};

[[nodiscard]] inline Result<void> Inbox::enqueue(std::size_t limit, std::string message,
                                                 Error (*make_error)(ErrorCode, std::string),
                                                 OriginalReader read) {
    if (message.empty() && !read.load)
        return make_error(ErrorCode::InvalidArgument, "user message must not be empty");
    std::lock_guard lock(mutex);
    // Each lazy reference corresponds to a distinct entry in the byte-bounded
    // deployment log. It carries no body and does not crowd out role messages.
    if (!limit || (!read.load && inline_count >= limit))
        return make_error(ErrorCode::ResourceExhausted, "user message queue is full");
    auto position = messages.end();
    if (read.acknowledge_reminder)
        position = std::ranges::find_if(
            messages, [](const Message &entry) { return !entry.read.acknowledge_reminder; });
    if (!read.load)
        ++inline_count;
    messages.insert(
        position, Message{{std::move(message), Sensitivity::Internal, {{0, Timestamp::now().wall}}},
                          std::move(read)});
    return {};
}

inline Result<std::vector<Inbox::Injection>> Inbox::drain(std::size_t limit) {
    std::deque<Message> drained;
    {
        std::lock_guard lock(mutex);
        while (!messages.empty() && drained.size() < limit) {
            // Don't let a large ordinary backlog prevent a due reminder from fitting.
            if (!drained.empty() && drained.front().read.acknowledge_reminder &&
                !messages.front().read.acknowledge_reminder)
                break;
            if (!messages.front().read.load)
                --inline_count;
            drained.push_back(std::move(messages.front()));
            messages.pop_front();
        }
    }
    // Do I/O off the inbox lock. A failed read must not mark an earlier
    // member of this batch as injected before any of it can be submitted.
    std::vector<Injection> injections;
    injections.reserve(drained.size());
    for (auto &[part, read] : drained) {
        JsonValue summary{JsonValue::Object{}};
        std::optional<EventId> original_id;
        if (read.load) {
            auto original = read.load();
            if (!original)
                return original.error();
            original_id = original.value().id;
            part.text = std::move(original.value().display);
            summary.set("original_digest", original.value().digest.to_string());
        }
        summary.set("bytes", part.text.size());
        summary.set("digest", digest_string(part.text).to_string());
        summary.set("received_at_ns", wall_nanos(part.context_times.front().time));
        // A revisit displays the original again, but is not a second source of its text.
        if (read.acknowledge_reminder && original_id)
            summary.set("input_reference", original_id->to_string());
        else
            summary.set("text", part.text);
        injections.push_back({std::move(part), original_id, std::move(summary),
                              std::move(read.acknowledge_reminder)});
    }
    return injections;
}

// Appends one loop event envelope shared by both loop implementations:
// {task_id, task_epoch, detail} bound to the loop's runtime/session identity.
// Diagnostic callers may ignore a missing receipt; operations requiring
// durability must fail closed before dispatch.
inline std::optional<AppendReceipt>
emit_loop_event(const std::shared_ptr<IEventStore> &events, const RuntimeId &runtime,
                const SessionId &session, const AgentLoopSpec &spec, std::string type,
                JsonValue summary, EventClass classification,
                Durability required = Durability::ProcessCrash, EventId *correlation = nullptr) {
    if (events == nullptr) {
        return std::nullopt;
    }
    JsonValue::Object envelope;
    envelope.emplace_back("task_id", spec.task_id.to_string());
    envelope.emplace_back("task_epoch", static_cast<std::int64_t>(spec.task_epoch));
    envelope.emplace_back("agent_role", agent_role_name(spec.role));
    envelope.emplace_back("detail", std::move(summary));
    AppendRequest append;
    append.required = required;
    append.event_id = EventId::generate();
    append.runtime_id = runtime;
    append.session_id = session;
    append.task_id = spec.task_id;
    append.payload = EventPayload{std::move(type), to_json_string(JsonValue(std::move(envelope))),
                                  classification};
    const auto appended = events->append(append);
    if (correlation && appended && appended.value().event_id == append.event_id &&
        appended.value().session_sequence != 0)
        *correlation = append.event_id;
    if (!appended || appended.value().event_id != append.event_id ||
        appended.value().session_sequence == 0 ||
        (appended.value().achieved != required &&
         appended.value().achieved != Durability::PowerLoss &&
         !(required == Durability::Buffered &&
           appended.value().achieved == Durability::ProcessCrash)))
        return std::nullopt;
    return appended.value();
}

// Base ModelRequest shared by both loops: contract identity, task binding
// and the tool registry snapshot the model is allowed to see (DEC-015).
template <typename ToolRegistry>
[[nodiscard]] ModelRequest begin_model_request(const AgentLoopSpec &spec, ToolRegistry *tools) {
    ModelRequest request;
    request.contract_version = SchemaVersion{1, 0};
    request.request_id = ModelRequestId::generate();
    request.operation_id = OperationId::generate();
    request.task_id = spec.task_id;
    request.task_epoch = spec.task_epoch;
    request.profile_id = spec.models ? spec.models->current().profile->id : spec.profile_id;
    if (tools != nullptr) {
        request.tools = tools->exposed_tools();
    }
    return request;
}

// Resolves IDs against one immutable registry snapshot. Never degrade to full
// exposure on failure: that would silently broaden the model's authority.
[[nodiscard]] inline Result<void> select_tools(const AgentLoopSpec &spec, ModelRequest &request,
                                               const ToolSelector &selector) {
    if (!selector) {
        return {};
    }
    const auto fail = [](std::string message) -> Result<void> {
        Error error;
        error.code = ErrorCode::InvalidArgument;
        error.domain = "mira.tool_selection";
        error.safe_message = std::move(message);
        return error;
    };
    try {
        auto selected = selector(spec, request);
        if (!selected) {
            return fail("tool selector returned an error");
        }
        if (selected.value().size() > kModelMaxToolsPerRequest) {
            return fail("tool selection count=" + std::to_string(selected.value().size()) +
                        " exceeds limit=" + std::to_string(kModelMaxToolsPerRequest));
        }
        std::vector<ExposedToolSpec> exposed;
        exposed.reserve(selected.value().size());
        for (const auto &id : selected.value()) {
            const auto found = std::find_if(request.tools.begin(), request.tools.end(),
                                            [&](const auto &tool) { return tool.tool_id == id; });
            if (found == request.tools.end()) {
                return fail("tool selector returned an unregistered id");
            }
            if (std::any_of(exposed.begin(), exposed.end(),
                            [&](const auto &tool) { return tool.tool_id == id; })) {
                return fail("tool selector returned a duplicate id");
            }
            exposed.push_back(*found);
        }
        request.tools = std::move(exposed);
        return {};
    } catch (...) {
        return fail("tool selector threw an exception");
    }
}

// IDs and a digest permit offline attribution without copying schemas or input.
[[nodiscard]] inline JsonValue selection_detail(const ModelRequest &request, std::size_t available,
                                                const Result<void> &selected) {
    JsonValue::Object detail{
        {"request_id", request.request_id.to_string()},
        {"available_count", static_cast<std::int64_t>(available)},
        {"selected_count", selected ? static_cast<std::int64_t>(request.tools.size()) : 0}};
    if (selected) {
        JsonValue::Array ids;
        for (const auto &tool : request.tools) {
            ids.emplace_back(tool.tool_id.to_string());
        }
        detail.emplace_back("selected_tool_ids", std::move(ids));
        detail.emplace_back("tool_snapshot_digest",
                            tool_snapshot_digest(request.tools).to_string());
    } else {
        detail.emplace_back("reason", selected.error().safe_message);
    }
    return JsonValue{std::move(detail)};
}

template <class Emit>
Result<void> prepare_tools(const AgentLoopSpec &spec, ModelRequest &request,
                           const ToolSelector &selector, ToolDiscovery &discovery,
                           const ModelRouter &router, Emit emit) {
    if (!selector && !discovery.available())
        return {};
    const auto available = request.tools.size();
    auto selected = select_tools(spec, request, selector);
    if (!selector) {
        if (const auto profile = router.find(request.profile_id))
            selected = discovery.select(request, profile->capabilities.limits);
    }
    emit(selected ? "ModelToolsSelected" : "ModelToolSelectionFailed",
         selection_detail(request, available, selected),
         selected ? EventClass::State : EventClass::Diagnostic);
    return selected;
}
} // namespace mira::loop_support
