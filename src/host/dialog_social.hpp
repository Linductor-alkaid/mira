#pragma once

#include <mira/conversation_loop.hpp>
#include <mira/dialog_relationships.hpp>
#include <mira/memory_agent.hpp>

#include <algorithm>
#include <mira/social_profile.hpp>
#include <mira/sqlite_memory_store.hpp>
#include <mira/sqlite_social_directory.hpp>

#include <stdexcept>
#include <utility>

namespace mira::dialog_social {

inline bool valid_reporter(std::string_view source) {
    return !source.empty() && source.size() <= 32 && std::ranges::all_of(source, [](char c) {
        return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-';
    });
}

inline std::string account_namespace(std::string base, const std::string &reporter) {
    if (reporter != "local")
        base += "." + reporter;
    return base;
}

inline ConversationSystemPrompt conversation_prompt() {
    return {
        "You are Mira, an independent agent. Decide which requests to take on based on your "
        "goals, values, circumstances, and commitments. Decide how to use information in "
        "conversation. Use the supplied session history when useful. Query social memory only when "
        "a "
        "particular past relationship or communication preference would help with this "
        "turn. Use recall_shared_mentors to check if two students have the same mentor. "
        "Use recall_social_relationship for a direct relationship between two people, including "
        "when asked about their relationship on a particular date. To find who "
        "is related to one known person, use recall_social_neighbors for the relation and "
        "direction. Resolve clear references such as pronouns using the earlier dialogue. Ask "
        "for clarification when the person is uncertain. Keep each reporter's view separate and "
        "acknowledge disagreements. Use recall_social_preference for "
        "the specific field. Apply current "
        "instructions first. "
        "For durable interpersonal memory, "
        "consider calling retain_social_relationship before replying. In particular, consider "
        "recording clear relationship reports, including historical starts and endings and "
        "explicit corrections. You decide if the report has enough evidence and "
        "is worth retaining. Reported views about you are the speaker's perspective. "
        "You may use the other exposed tools when useful. Tool results arrive on your next "
        "turn. A text reply without a tool call ends the conversation.",
        "mira.conversation.social.v1"};
}

using Selection = DialogRelationshipSelection;
using Relationships = DialogRelationships;

inline JsonValue recall_status(const char *status) {
    return JsonValue{JsonValue::Object{{"status", status}}};
}

template <class T> T read(Result<T> result, const char *stage) {
    if (!result)
        throw std::runtime_error(std::string(stage) + ": " + result.error().safe_message);
    return std::move(result).value();
}

inline BuiltinToolRegistration retain_preference(bool &selected) {
    BuiltinToolSpec spec;
    spec.wire_name = "retain_preference";
    spec.description = "Select this speaker's stated preference for their social profile if "
                       "you judge it worth remembering. You may skip it and reply normally. "
                       "The profile offers optional context for future interactions with them.";
    spec.has_side_effects = true;
    spec.parameters_schema = {JsonValue::Object{
        {"type", "object"}, {"properties", JsonValue::Object{}}, {"additionalProperties", false}}};
    return {std::move(spec),
            [&selected](const JsonValue &, const OperationContext &) -> Result<JsonValue> {
                selected = true;
                return JsonValue{JsonValue::Object{{"status", "selected_for_settlement"}}};
            }};
}

inline BuiltinToolRegistration
retain_social_preference(std::string_view message,
                         std::optional<SocialPreferenceEvidence> &selected) {
    BuiltinToolSpec spec;
    spec.wire_name = "retain_social_preference";
    spec.description =
        "Optionally retain a lasting communication preference you recognize in the current "
        "speaker's latest message. Quote the complete phrase or sentence that establishes what "
        "the speaker themselves generally prefers. Skip requests limited to this turn, opinions "
        "about other people, and ambiguous evidence. Use at most once, then reply normally.";
    spec.has_side_effects = true;
    spec.parameters_schema = {parse_json(R"({
        "type":"object",
        "properties":{
            "field":{"type":"string","enum":["preferred_language","preferred_reply_style"]},
            "quote":{"type":"string","description":"Exact excerpt from the latest speaker message"}
        },
        "required":["field","quote"],
        "additionalProperties":false
    })")
                                  .value()};
    return {std::move(spec),
            [message, &selected](const JsonValue &arguments,
                                 const OperationContext &) -> Result<JsonValue> {
                const auto &field = *arguments.find("field")->as_string();
                const auto &quote = *arguments.find("quote")->as_string();
                if (selected)
                    return JsonValue{JsonValue::Object{{"status", "already_selected"}}};
                selected = ground_social_preference(message, field, quote);
                if (!selected)
                    return JsonValue{JsonValue::Object{{"status", "quote_not_in_current_message"}}};
                return JsonValue{JsonValue::Object{{"status", "selected_for_settlement"}}};
            }};
}

inline SocialEnvironmentKey speaker_environment(const PrincipalContext &principal) {
    return {principal.tenant_id, principal.host_id.value};
}
inline SocialEnvironmentKey relationship_environment(const PrincipalContext &principal) {
    return {principal.tenant_id, principal.user_id.value};
}

class SpeakerPreferences {
  public:
    SpeakerPreferences(SqliteSocialDirectory &directory, SqliteMemoryStore &store,
                       const PrincipalContext &speaker, const std::string &reporter,
                       std::chrono::minutes time_offset)
        : directory_(directory), store_(store), environment_(speaker_environment(speaker)),
          account_{account_namespace("local-cli", reporter), speaker.user_id.value},
          relationships(directory, store, relationship_environment(speaker),
                        {account_namespace("local-cli-relationship-speaker", reporter),
                         speaker.host_id.value},
                        {"local-cli-relationship-agent", speaker.host_id.value}, reporter,
                        time_offset, environment_) {}

    BuiltinToolRegistration recall_tool(ModelContextSnapshot &snapshot, bool &queried) const {
        BuiltinToolSpec spec;
        spec.wire_name = "recall_social_preference";
        spec.description = "Look up one communication preference of the current speaker when "
                           "it is useful for this turn. Use at most once.";
        spec.parameters_schema = {parse_json(R"({
            "type":"object",
            "properties":{"field":{"type":"string","enum":["preferred_language","preferred_reply_style"]}},
            "required":["field"],
            "additionalProperties":false
        })")
                                      .value()};
        return {std::move(spec),
                [this, &snapshot, &queried](const JsonValue &args,
                                            const OperationContext &context) -> Result<JsonValue> {
                    if (std::exchange(queried, true))
                        return recall_status("already_queried");
                    if (context.cancelled_or_expired(Timestamp::now()))
                        return recall_status("expired");
                    const auto &field = *args.find("field")->as_string();
                    auto records = assertions(field);
                    if (records.empty())
                        return recall_status("not_found");
                    const auto &record = records.front();
                    ContextItem item;
                    item.id = ContextItemId::generate();
                    item.kind = ContextItemKind::RetrievedMemory;
                    item.authority = ContextAuthority::RetrievedMemory;
                    item.priority = ContextPriority::Low;
                    item.provenance = record.provenance;
                    item.content.emplace_back(TextPart{
                        "Optional social context about the current speaker. Decide whether it is "
                        "useful "
                        "when communicating with them.\n" +
                            to_json_string(JsonValue{JsonValue::Object{
                                {"kind", "social-preference"},
                                {"use", "advisory"},
                                {"applies_to", "current-speaker"},
                                {"source", std::string(social_attribute_source_name(
                                               record.social_attribute->source))},
                                {"verification", memory_verification_name(record.verification)},
                                {"field", field},
                                {"value", record.statement}}}),
                        record.sensitivity,
                        {{0, std::chrono::time_point_cast<std::chrono::nanoseconds>(
                                 record.validity.valid_from)}}});
                    snapshot.memory_candidates.push_back(
                        {item.id,
                         {{memory_erasure_scope_digest(record.scope), record.id, record.version}}});
                    snapshot.candidates.push_back(std::move(item));
                    return recall_status("available_in_context");
                }};
    }

    Result<SocialMessageEvidence> attribute_message(const IEventStore &events, RuntimeId runtime_id,
                                                    const OperationContext &context,
                                                    std::string_view message) {
        EventSliceQuery query;
        query.session_id = context.session;
        query.task_id = context.task;
        query.event_type = "UserMessageInjected";
        query.limit = 2;
        query.byte_limit = EventSliceQuery::max_byte_limit;
        const auto page = events.read_slice(query);
        if (!page)
            return page.error();
        const auto unavailable = [] {
            Error error;
            error.code = ErrorCode::DataLoss;
            error.safe_message = "current input has no matching committed conversation event";
            return error;
        };
        if (page.value().has_more || page.value().events.size() != 1)
            return unavailable();
        const auto &event = page.value().events.front();
        const auto payload = parse_json(event.payload.data);
        const auto *task = payload ? payload.value().find("task_id") : nullptr;
        const auto *epoch = payload ? payload.value().find("task_epoch") : nullptr;
        if (event.runtime_id != runtime_id || event.session_id != context.session ||
            event.task_id != context.task || event.payload.type != "UserMessageInjected" || !task ||
            !task->as_string() || *task->as_string() != context.task.to_string() || !epoch ||
            epoch->as_integer() != static_cast<std::int64_t>(context.task_epoch) ||
            event.payload.classification != EventClass::State)
            return unavailable();
        const auto entry = project_conversation_entry(event);
        if (!entry)
            return entry.error();
        if (!entry.value() || entry.value()->text != message)
            return unavailable();
        return directory_.index_message(environment_, account_,
                                        {context.session, event.session_sequence, event.event_id},
                                        events);
    }

    Result<SocialMessageAttributeReport> retain(const IEventStore &events,
                                                const SocialMessageLocator &locator,
                                                const OperationContext &context,
                                                const SocialPreferenceEvidence &preference,
                                                bool self_reported) {
        const SocialMessageAttributeCandidate candidate{preference.field, preference.value};
        if (self_reported)
            return directory_.record_self_reported_message_attributes(
                environment_, locator, events, std::span{&candidate, 1}, context);
        return directory_.record_inferred_message_attributes(environment_, locator, events,
                                                             std::span{&candidate, 1}, context);
    }

  private:
    std::vector<MemoryRecord> assertions(std::string_view field) const {
        auto recalled = read(
            directory_.recall_account_attribute(environment_, account_, std::string(field), 64),
            "recall speaker preference");
        if (!recalled)
            return {};
        auto records = std::move(recalled->assertions.records);
        std::ranges::stable_sort(records, std::greater{}, &MemoryRecord::recorded_at);
        return records;
    }

    SqliteSocialDirectory &directory_;
    SqliteMemoryStore &store_;
    SocialEnvironmentKey environment_;
    SocialAccountKey account_;

  public:
    Relationships relationships;
};

} // namespace mira::dialog_social
