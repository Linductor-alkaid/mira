#include <mira/conversation_log.hpp>

#include <mira/json.hpp>

#include <limits>
#include <set>
#include <sstream>
#include <utility>

namespace mira {
namespace {

[[nodiscard]] Error projection_error(std::string message) {
    Error error;
    error.code = ErrorCode::DataLoss;
    error.domain = "mira.conversation";
    error.safe_message = std::move(message);
    return error;
}

// The loop writes {"task_id", ..., "detail": {...}} envelopes; the projection
// only needs the detail object. The parsed payload must outlive the returned
// pointer, so callers keep the Result alive around their field access.
[[nodiscard]] const JsonValue *event_detail(const Result<JsonValue> &payload) {
    if (!payload) {
        return nullptr;
    }
    const auto *detail = payload.value().find("detail");
    if (detail == nullptr || !detail->is_object()) {
        return nullptr;
    }
    return detail;
}

[[nodiscard]] Result<ConversationEntry> user_message_entry(const EventEnvelope &envelope) {
    const auto payload = parse_json(envelope.payload.data);
    const auto *detail = event_detail(payload);
    if (detail == nullptr) {
        return projection_error(envelope.payload.type + " payload is not readable");
    }
    const auto *text = detail->find("text");
    if (text == nullptr || !text->is_string()) {
        return projection_error(envelope.payload.type + " payload carries no text");
    }
    ConversationEntry entry;
    entry.kind = ConversationEntry::Kind::UserMessage;
    if (envelope.timestamp_origin != EventTimestampOrigin::UnavailableLegacy)
        entry.recorded_at = envelope.timestamp;
    if (const auto *received = detail->find("received_at_ns"); received && received->is_integer())
        entry.recorded_at.wall = WallTimePoint{std::chrono::nanoseconds{*received->as_integer()}};
    entry.text = *text->as_string();
    entry.origin = envelope.event_id;
    entry.session_sequence = envelope.session_sequence;
    return entry;
}

[[nodiscard]] Result<ConversationEntry> assistant_speech_entry(const EventEnvelope &envelope) {
    const auto payload = parse_json(envelope.payload.data);
    const auto *detail = event_detail(payload);
    if (detail == nullptr) {
        return projection_error("AssistantSpeech payload is not readable");
    }
    std::ostringstream text;
    bool has_content = false;
    std::string spoken_text;
    // The speaker is carried structurally by `entry.kind`; prefixing the text
    // here would double up once `entry_line` (the single prefix renderer)
    // adds "assistant: " for text consumers, and replay conversion emits
    // native roles without any prefix (DEC-1xx).
    if (const auto *speech = detail->find("text"); speech != nullptr) {
        if (!speech->is_string()) {
            return projection_error("AssistantSpeech payload text is not a string");
        }
        const auto &spoken = *speech->as_string();
        if (!spoken.empty()) {
            text << spoken;
            spoken_text = spoken;
            has_content = true;
        }
    }
    if (const auto *calls = detail->find("tool_calls"); calls != nullptr) {
        if (!calls->is_array()) {
            return projection_error("AssistantSpeech payload tool_calls is not an array");
        }
        for (const auto &call : *calls->as_array()) {
            if (!call.is_object()) {
                return projection_error("AssistantSpeech tool call is not an object");
            }
            const auto *name = call.find("wire_name");
            const auto *status = call.find("status");
            if (name == nullptr || !name->is_string() || status == nullptr ||
                !status->is_string()) {
                return projection_error("AssistantSpeech tool call is not readable");
            }
            if (has_content) {
                text << '\n';
            }
            text << "tool call " << *name->as_string();
            if (const auto *arguments = call.find("arguments"); arguments != nullptr &&
                                                                arguments->is_string() &&
                                                                !arguments->as_string()->empty()) {
                text << ' ' << *arguments->as_string();
            }
            text << " (" << *status->as_string() << ")";
            has_content = true;
        }
    }
    if (!has_content) {
        return projection_error("AssistantSpeech payload carries no speech");
    }
    ConversationEntry entry;
    entry.kind = ConversationEntry::Kind::AssistantSpeech;
    if (envelope.timestamp_origin != EventTimestampOrigin::UnavailableLegacy)
        entry.recorded_at = envelope.timestamp;
    entry.text = text.str();
    entry.spoken_text = std::move(spoken_text);
    entry.origin = envelope.event_id;
    entry.session_sequence = envelope.session_sequence;
    return entry;
}

[[nodiscard]] Result<ConversationEntry> loop_outcome_entry(const EventEnvelope &envelope) {
    const auto payload = parse_json(envelope.payload.data);
    const auto *detail = event_detail(payload);
    if (detail == nullptr) {
        return projection_error(envelope.payload.type + " payload is not readable");
    }
    const auto *outcome = detail->find("outcome");
    if (outcome == nullptr || !outcome->is_string()) {
        return projection_error(envelope.payload.type + " payload carries no outcome");
    }
    std::ostringstream text;
    text << "loop settled: " << *outcome->as_string();
    if (envelope.payload.type == "LoopSettled") {
        if (const auto *steps = detail->find("steps"); steps != nullptr && steps->is_number()) {
            text << " (steps " << static_cast<long long>(steps->as_number().value_or(0.0)) << ")";
        }
    } else {
        // DEC-104: an Answered through executed tool calls reads differently
        // from an Answered with nothing but the terminal text - in a host
        // whose speech channel is a tool, the latter means the speech channel
        // never carried anything. The loop cannot know which tools speak, so
        // the wording stays factual over the recorded counter.
        if (*outcome->as_string() == "Answered") {
            std::uint64_t executed_calls = 0;
            bool counted = false;
            if (const auto *counter = detail->find("tool_executions");
                counter != nullptr && counter->is_number()) {
                const auto value = counter->as_number().value_or(0.0);
                if (value >= 0.0 && value <= 18446744073709551615.0) {
                    executed_calls = static_cast<std::uint64_t>(value);
                    counted = true;
                }
            }
            if (counted && executed_calls > 0) {
                text << " (terminal text + " << executed_calls
                     << (executed_calls == 1 ? " tool call" : " tool calls") << ")";
            } else {
                text << " (terminal text only)";
            }
        }
        bool has_counter = false;
        for (const auto *name : {"turns", "total_turns", "recoveries", "tool_executions"}) {
            if (const auto *counter = detail->find(name);
                counter != nullptr && counter->is_number()) {
                text << (has_counter ? ", " : " (") << name << " " << to_json_string(*counter);
                has_counter = true;
            }
        }
        if (has_counter) {
            text << ")";
        }
    }
    ConversationEntry entry;
    entry.kind = ConversationEntry::Kind::LoopOutcome;
    if (envelope.timestamp_origin != EventTimestampOrigin::UnavailableLegacy)
        entry.recorded_at = envelope.timestamp;
    entry.text = text.str();
    entry.origin = envelope.event_id;
    entry.session_sequence = envelope.session_sequence;
    return entry;
}

constexpr auto kConversationMemoryReset = "mira.conversation.memory-reset.v1";

Result<AppendReceipt> append_durable(IEventStore &store, const AppendRequest &request) {
    auto receipt = store.append(request);
    if (!receipt)
        return receipt.error();
    if (receipt.value().event_id != request.event_id || receipt.value().session_sequence == 0 ||
        (receipt.value().achieved != Durability::ProcessCrash &&
         receipt.value().achieved != Durability::PowerLoss))
        return projection_error("host conversation event is not durable");
    return receipt;
}

Error invalid_identity(const char *message) {
    auto error = projection_error(message);
    error.code = ErrorCode::InvalidArgument;
    return error;
}

} // namespace

Result<AppendReceipt> append_answered_conversation(IEventStore &store, RuntimeId runtime,
                                                   EventId settlement,
                                                   const OperationContext &context) {
    if (runtime.is_nil() || settlement.is_nil() || context.session.is_nil() ||
        context.task.is_nil() ||
        context.task_epoch > static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max()))
        return invalid_identity("invalid host conversation settlement identity");
    const auto payload = to_json_string(
        JsonValue::Object{{"task_id", context.task.to_string()},
                          {"task_epoch", static_cast<std::int64_t>(context.task_epoch)},
                          {"detail", JsonValue::Object{{"outcome", "Answered"}}}});
    return append_durable(store, {.event_id = settlement,
                                  .runtime_id = runtime,
                                  .session_id = context.session,
                                  .task_id = context.task,
                                  .payload = {"ConversationSettled", payload, EventClass::State}});
}

Result<SessionId> conversation_memory_session(const IEventStore &store, SessionId product_session) {
    if (product_session.is_nil())
        return invalid_identity("invalid product conversation session");
    EventSliceQuery query;
    query.session_id = product_session;
    query.event_type = kConversationMemoryReset;
    auto current = product_session;
    std::set<SessionId> seen{current};
    for (;;) {
        auto page = store.read_slice(query);
        if (!page)
            return page.error();
        for (const auto &event : page.value().events) {
            const auto parsed = parse_json(event.payload.data);
            const auto *previous = parsed ? parsed.value().find("erased_session") : nullptr;
            const auto next = SessionId{event.event_id.value};
            if (event.session_id != product_session || event.task_id ||
                event.payload.type != kConversationMemoryReset ||
                event.payload.classification != EventClass::Critical || !previous ||
                !previous->as_string() || SessionId::parse(*previous->as_string()) != current ||
                next.is_nil() || !seen.insert(next).second)
                return projection_error("invalid host conversation memory reset chain");
            current = next;
        }
        if (!page.value().has_more)
            return current;
        if (page.value().scanned_through <= query.after_sequence)
            return projection_error("host conversation memory reset read did not advance");
        query.through_sequence = page.value().snapshot_through;
        query.after_sequence = page.value().scanned_through;
    }
}

Result<AppendReceipt> append_conversation_memory_reset(IEventStore &store, RuntimeId runtime,
                                                       SessionId product_session,
                                                       SessionId erased_session,
                                                       SessionId next_session) {
    if (runtime.is_nil() || product_session.is_nil() || erased_session.is_nil() ||
        next_session.is_nil() || next_session == product_session || next_session == erased_session)
        return invalid_identity("invalid host conversation memory reset identity");
    const auto current = conversation_memory_session(store, product_session);
    if (!current)
        return current.error();
    if (current.value() != erased_session && current.value() != next_session)
        return projection_error(
            "host conversation memory reset no longer matches the current session");
    return append_durable(store, {.event_id = EventId{next_session.value},
                                  .runtime_id = runtime,
                                  .session_id = product_session,
                                  .task_id = {},
                                  .payload = {kConversationMemoryReset,
                                              to_json_string(JsonValue::Object{
                                                  {"erased_session", erased_session.to_string()}}),
                                              EventClass::Critical}});
}

Result<std::optional<ConversationEntry>> project_conversation_entry(const EventEnvelope &envelope) {
    const auto &type = envelope.payload.type;
    if (type != "UserMessageInjected" && type != "RoleMessageInjected" &&
        type != "AssistantSpeech" && type != "LoopSettled" && type != "ConversationSettled")
        return std::optional<ConversationEntry>{};
    auto projected = (type == "UserMessageInjected" || type == "RoleMessageInjected")
                         ? user_message_entry(envelope)
                     : type == "AssistantSpeech" ? assistant_speech_entry(envelope)
                                                  : loop_outcome_entry(envelope);
    if (!projected)
        return projected.error();
    return std::optional<ConversationEntry>{std::move(projected).value()};
}

Result<std::vector<ConversationEntry>> build_conversation_view(const IEventStore &store,
                                                               const SessionId &session) {
    std::vector<ConversationEntry> entries;
    std::optional<SessionSequence> after;
    while (true) {
        EventQuery query;
        query.session_id = session;
        query.after_sequence = after;
        const auto page = store.read(query);
        if (!page) {
            return page.error();
        }
        for (const auto &envelope : page.value().events) {
            auto entry = project_conversation_entry(envelope);
            if (!entry)
                return entry.error();
            if (entry.value())
                entries.push_back(std::move(*entry.value()));
        }
        if (!page.value().has_more || page.value().events.empty()) {
            break;
        }
        after = page.value().events.back().session_sequence;
    }
    return entries;
}

} // namespace mira
