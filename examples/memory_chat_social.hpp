#pragma once

#include <mira/conversation_log.hpp>
#include <mira/conversation_loop.hpp>
#include <mira/model_gateway.hpp>
#include <mira/social_profile.hpp>
#include <mira/sqlite_social_directory.hpp>
#include <mira/tool_executor.hpp>

#include <algorithm>
#include <array>
#include <iostream>
#include <utility>

namespace memory_chat_social {
using namespace mira;

inline constexpr std::array predicates{"works_with", "friends_with", "mentors", "family_of"};

inline ConversationSystemPrompt conversation_prompt() {
    return {"You are Mira, an independent agent. Decide which requests to take on based on your "
            "goals, values, circumstances, and commitments. Decide how to use information in "
            "conversation. The host keeps session history. Query social memory only when a "
            "particular past relationship or communication preference would help with this "
            "turn. Use recall_social_relationship when both participants are known. To find who "
            "is related to one known person, use recall_social_neighbors for the relation and "
            "direction. Use recall_social_preference for the specific field. Apply current "
            "instructions first. "
            "For durable interpersonal memory, "
            "consider calling retain_social_relationship before replying. In particular, consider "
            "recording clear new relationship information and explicit corrections or endings to "
            "relationships you have recalled. You decide if the report has enough evidence and "
            "is worth retaining. Reported views about you are the speaker's perspective. "
            "You may use the other exposed tools when useful. Tool results arrive on your next "
            "turn. A text reply without a tool call ends the conversation.",
            "mira.cli.memory-chat.social.v3"};
}

struct Endpoint {
    std::string kind;
    std::string mention;
};

struct Selection {
    Endpoint from;
    Endpoint to;
    std::string predicate;
    std::string quote;
    bool ended = false;
};

inline BuiltinToolRegistration select(std::string_view message,
                                      std::optional<Selection> &selected) {
    BuiltinToolSpec spec;
    spec.wire_name = "retain_social_relationship";
    spec.description =
        "Optionally remember one lasting interpersonal relationship supported by this speaker's "
        "latest message. Select a current or explicitly ended relationship and quote the complete "
        "clause supporting both endpoints and state. Explicit corrections to a remembered "
        "relationship are useful to retain. When a new report says the relationship has ended, "
        "select ended even if retrieved memory still describes it as current. Use speaker for "
        "the person speaking, agent "
        "for this assistant, and named for a specific third party. A report about the agent still "
        "reflects the speaker's perspective. For mentors, from is the mentor. For the other "
        "predicates either direction is acceptable. Skip ambiguous references, hypothetical "
        "relationships, momentary interactions, and questions. Use at most once, then reply "
        "normally.";
    spec.has_side_effects = true;
    spec.parameters_schema = {parse_json(R"({
        "type":"object",
        "properties":{
            "from_kind":{"type":"string","enum":["speaker","agent","named"]},
            "from_mention":{"type":"string","description":"Exact first endpoint reference in the quote"},
            "to_kind":{"type":"string","enum":["speaker","agent","named"]},
            "to_mention":{"type":"string","description":"Exact second endpoint reference in the quote"},
            "predicate":{"type":"string","enum":["works_with","friends_with","mentors","family_of"]},
            "state":{"type":"string","enum":["current","ended"]},
            "quote":{"type":"string","description":"Exact excerpt from the latest speaker message"}
        },
        "required":["from_kind","from_mention","to_kind","to_mention","predicate","state","quote"],
        "additionalProperties":false
    })")
                                  .value()};
    return {
        std::move(spec),
        [message, &selected](const JsonValue &args, const OperationContext &) -> Result<JsonValue> {
            const auto field = [&](std::string_view key) { return *args.find(key)->as_string(); };
            Selection row{{field("from_kind"), field("from_mention")},
                          {field("to_kind"), field("to_mention")},
                          field("predicate"),
                          field("quote"),
                          field("state") == "ended"};
            const auto grounded = [&](const Endpoint &end) {
                return !end.mention.empty() && end.mention.size() <= 80 &&
                       row.quote.find(end.mention) != std::string::npos;
            };
            if (selected)
                return JsonValue{JsonValue::Object{{"status", "already_selected"}}};
            if (row.quote.empty() || row.quote.size() > 256 ||
                message.find(row.quote) == std::string_view::npos || !grounded(row.from) ||
                !grounded(row.to) || row.from.mention == row.to.mention)
                return JsonValue{JsonValue::Object{{"status", "ungrounded"}}};
            selected = std::move(row);
            return JsonValue{JsonValue::Object{{"status", "selected_for_settlement"}}};
        }};
}

inline void log_retention(const Result<std::size_t> &result) {
    if (result)
        std::cerr << "social-relationship applied=" << result.value() << " decision=agent\n";
    else
        std::cerr << "social relationship write failed: " << result.error().safe_message << '\n';
}

inline JsonValue recall_status(const char *status) {
    return JsonValue{JsonValue::Object{{"status", status}}};
}

class Relationships {
  public:
    Relationships(SqliteSocialDirectory &directory, IMemory &store, const PrincipalContext &owner)
        : directory_(directory), store_(store), graph_{owner.tenant_id, owner.user_id.value},
          speaker_{"local-cli-relationship-speaker", owner.host_id.value},
          agent_{"local-cli-relationship-agent", owner.host_id.value} {}

    Result<std::size_t> retain(const Selection &selection, const SocialMessageEvidence &source,
                               const IEventStore &events, const OperationContext &context) {
        if (context.cancelled_or_expired(Timestamp::now()))
            return skipped("social relationship selection expired");
        EventSliceQuery lookup;
        lookup.session_id = source.message.session;
        lookup.after_sequence = source.message.sequence - 1;
        lookup.limit = 1;
        const auto page = events.read_slice(lookup);
        if (!page)
            return page.error();
        if (page.value().events.empty())
            return skipped("social relationship source is unavailable");
        const auto &event = page.value().events.front();
        if (event.event_id != source.message.event || event.integrity != source.event_integrity ||
            event.timestamp_origin == EventTimestampOrigin::UnavailableLegacy ||
            event.timestamp.wall.time_since_epoch().count() <= 0)
            return skipped("social relationship source changed");
        const auto conversation_entry = project_conversation_entry(event);
        if (!conversation_entry)
            return conversation_entry.error();
        if (!conversation_entry.value() ||
            conversation_entry.value()->text.find(selection.quote) == std::string::npos)
            return skipped("social relationship excerpt is absent from the source event");
        const auto from = resolve(selection.from, event.event_id);
        if (!from)
            return from.error();
        const auto to = resolve(selection.to, event.event_id);
        if (!to)
            return to.error();
        const auto &from_key = from.value();
        const auto &to_key = to.value();
        if (from_key == to_key)
            return skipped("social relationship endpoints are identical");
        // Store symmetric relations in one direction so later reports share the same key.
        const bool reverse = selection.predicate != "mentors" && to_key.object < from_key.object;
        const SocialRelationshipKey pair = reverse ? SocialRelationshipKey{to_key, from_key}
                                                   : SocialRelationshipKey{from_key, to_key};
        const auto recorded =
            std::chrono::time_point_cast<std::chrono::system_clock::duration>(event.timestamp.wall);
        auto record =
            make_social_relationship(pair, {selection.predicate, SocialAttributeSource::Inferred},
                                     selection.quote, event.event_id, {recorded, {}}, recorded);
        if (!record)
            return record.error();
        record.value().labels = {selection.ended ? "reported-ended" : "reported-current"};
        MemoryCandidate candidate;
        candidate.proposed = std::move(record).value();
        candidate.evidence = {event.event_id};
        // The host attests the indexed source. The relationship itself stays unverified.
        const auto scope = candidate.proposed.scope;
        auto report = MemoryConsolidator{}.consolidate_candidates(store_, {std::move(candidate)},
                                                                  scope, Timestamp::now());
        if (!report)
            return report.error();
        const auto &entry = report.value().entries.front();
        if (entry.disposition != CandidateDisposition::Applied)
            return skipped("social relationship was not applied: " + entry.reason_code);
        return report.value().recording_counts().applied;
    }

    BuiltinToolRegistration recall_tool(ModelContextSnapshot &snapshot, bool &queried) const {
        BuiltinToolSpec spec;
        spec.wire_name = "recall_social_relationship";
        spec.description =
            "Look up an earlier relationship report when it would help answer this turn. "
            "Choose two specific participants and the relevant relation. Use any only if "
            "you need to identify the relation itself. Use at most once per turn.";
        spec.parameters_schema = {parse_json(R"({
            "type":"object",
            "properties":{
                "first_kind":{"type":"string","enum":["speaker","agent","named"]},
                "first_name":{"type":"string","description":"Known alias if named, otherwise empty"},
                "second_kind":{"type":"string","enum":["speaker","agent","named"]},
                "second_name":{"type":"string","description":"Known alias if named, otherwise empty"},
                "predicate":{"type":"string","enum":["works_with","friends_with","mentors","family_of","any"]}
            },
            "required":["first_kind","first_name","second_kind","second_name","predicate"],
            "additionalProperties":false
        })")
                                      .value()};
        return {std::move(spec),
                [this, &snapshot, &queried](const JsonValue &args,
                                            const OperationContext &context) -> Result<JsonValue> {
                    if (std::exchange(queried, true))
                        return recall_status("already_queried");
                    const auto field = [&](std::string_view key) {
                        return *args.find(key)->as_string();
                    };
                    const auto count = recall({field("first_kind"), field("first_name")},
                                              {field("second_kind"), field("second_name")},
                                              field("predicate"), context, snapshot);
                    if (!count)
                        return count.error();
                    return recall_status(count.value() ? "available_in_context" : "not_found");
                }};
    }

    BuiltinToolRegistration neighbor_tool(ModelContextSnapshot &snapshot, bool &queried) const {
        BuiltinToolSpec spec;
        spec.wire_name = "recall_social_neighbors";
        spec.description =
            "Look up who has a particular relationship with one known participant. For mentors, "
            "incoming finds this person's mentors and outgoing finds whom this person mentors. "
            "For symmetric relations use either. Shares one lookup per turn with "
            "recall_social_relationship.";
        spec.parameters_schema = {parse_json(R"({
            "type":"object",
            "properties":{
                "kind":{"type":"string","enum":["speaker","agent","named"]},
                "name":{"type":"string","description":"Known alias if named, otherwise empty"},
                "predicate":{"type":"string","enum":["works_with","friends_with","mentors","family_of"]},
                "direction":{"type":"string","enum":["incoming","outgoing","either"]}
            },
            "required":["kind","name","predicate","direction"],
            "additionalProperties":false
        })")
                                      .value()};
        return {std::move(spec),
                [this, &snapshot, &queried](const JsonValue &args,
                                            const OperationContext &context) -> Result<JsonValue> {
                    if (std::exchange(queried, true))
                        return recall_status("already_queried");
                    const auto field = [&](std::string_view key) {
                        return *args.find(key)->as_string();
                    };
                    auto direction = SocialRelationshipDirection::Either;
                    if (field("predicate") == "mentors") {
                        if (field("direction") == "incoming")
                            direction = SocialRelationshipDirection::Incoming;
                        if (field("direction") == "outgoing")
                            direction = SocialRelationshipDirection::Outgoing;
                    }
                    const auto count =
                        recall_neighbors({field("kind"), field("name")}, field("predicate"),
                                         direction, context, snapshot);
                    if (!count)
                        return count.error();
                    return recall_status(count.value() ? "available_in_context" : "not_found");
                }};
    }

  private:
    struct Participant {
        SocialObjectKey key;
        std::string label;
    };
    struct Report {
        MemoryRecord record;
        std::string from;
        std::string to;
    };

    static Error skipped(std::string message) {
        Error error;
        error.code = ErrorCode::InvalidArgument;
        error.safe_message = std::move(message);
        return error;
    }

    Result<SocialObjectKey> resolve(const Endpoint &endpoint, EventId event) {
        if (endpoint.kind != "named") {
            const auto binding = directory_.observe_account(
                graph_, endpoint.kind == "agent" ? agent_ : speaker_, event);
            if (!binding)
                return binding.error();
            return binding.value().object;
        }
        const auto match = directory_.resolve(graph_, endpoint.mention);
        if (!match)
            return match.error();
        if (match.value().resolution == SocialAliasResolution::Unique)
            return match.value().matches.front().key;
        if (match.value().resolution == SocialAliasResolution::Ambiguous)
            return skipped("social relationship name is ambiguous");
        const SocialObjectKey candidate{graph_, Id128::generate()};
        const auto activated = directory_.activate(candidate, {1, {endpoint.mention}});
        if (!activated)
            return activated.error();
        return candidate;
    }

    [[nodiscard]] Result<std::optional<Participant>> lookup(const Endpoint &endpoint) const {
        if (endpoint.kind == "named") {
            const auto match = directory_.resolve(graph_, endpoint.mention);
            if (!match)
                return match.error();
            if (match.value().resolution == SocialAliasResolution::Ambiguous)
                return skipped("social relationship name is ambiguous");
            if (match.value().resolution == SocialAliasResolution::Unique)
                return std::optional{
                    Participant{match.value().matches.front().key, endpoint.mention}};
            return std::optional<Participant>{};
        }
        const bool is_agent = endpoint.kind == "agent";
        const auto binding = directory_.resolve_account(graph_, is_agent ? agent_ : speaker_);
        if (!binding)
            return binding.error();
        if (!binding.value())
            return std::optional<Participant>{};
        return std::optional{
            Participant{binding.value()->object, is_agent ? "Mira" : "current speaker"}};
    }

    [[nodiscard]] Result<std::size_t> recall(const Endpoint &first, const Endpoint &second,
                                             std::string_view predicate,
                                             const OperationContext &context,
                                             ModelContextSnapshot &snapshot) const {
        if (context.cancelled_or_expired(Timestamp::now()))
            return skipped("social relationship lookup expired");
        const auto from = lookup(first);
        if (!from)
            return from.error();
        const auto to = lookup(second);
        if (!to)
            return to.error();
        if (!from.value() || !to.value() || from.value()->key == to.value()->key)
            return std::size_t{0};
        std::vector<Report> reports;
        for (const auto *left : {&*from.value(), &*to.value()}) {
            const auto &right = left == &*from.value() ? *to.value() : *from.value();
            const auto scope = social_relationship_scope({left->key, right.key});
            if (!scope)
                return scope.error();
            for (std::string_view relation : predicates) {
                if ((predicate != "any" && relation != predicate) ||
                    (relation != "mentors" && right.key.object < left->key.object))
                    continue;
                if (context.cancelled_or_expired(Timestamp::now()))
                    return skipped("social relationship lookup expired");
                MemoryQuery query;
                query.scopes = {scope.value()};
                query.social_relationship_predicate = relation;
                query.labels = std::vector<std::string>{"reported-current", "reported-ended"};
                query.max_results = 8;
                auto found = store_.query(query);
                if (!found)
                    return found.error();
                auto &records = found.value().records;
                if (!records.empty()) {
                    const auto newest =
                        std::ranges::max_element(records, {}, &MemoryRecord::recorded_at);
                    reports.push_back({std::move(*newest), left->label, right.label});
                }
            }
        }
        for (const auto &report : reports)
            append(report, snapshot);
        return reports.size();
    }

    [[nodiscard]] Result<std::size_t> recall_neighbors(const Endpoint &endpoint,
                                                       std::string_view predicate,
                                                       SocialRelationshipDirection direction,
                                                       const OperationContext &context,
                                                       ModelContextSnapshot &snapshot) const {
        if (context.cancelled_or_expired(Timestamp::now()))
            return skipped("social relationship lookup expired");
        const auto anchor = lookup(endpoint);
        if (!anchor)
            return anchor.error();
        if (!anchor.value())
            return std::size_t{0};
        const auto scope = social_object_scope(anchor.value()->key);
        if (!scope)
            return scope.error();
        MemoryQuery query;
        query.scopes = {scope.value()};
        query.social_relationship_predicate = predicate;
        query.social_relationship_direction = direction;
        query.labels = std::vector<std::string>{"reported-current", "reported-ended"};
        query.max_results = 4;
        auto found = store_.query(query);
        if (!found)
            return found.error();
        if (found.value().records.empty())
            return std::size_t{0};

        const auto self = lookup({"speaker", {}});
        if (!self)
            return self.error();
        const auto agent = lookup({"agent", {}});
        if (!agent)
            return agent.error();
        std::vector<Report> reports;
        for (auto &record : found.value().records) {
            if (context.cancelled_or_expired(Timestamp::now()))
                return skipped("social relationship lookup expired");
            const auto pair = social_relationship_endpoints(record.scope);
            if (!pair)
                return skipped("social relationship endpoints are unavailable");
            const auto &known = *anchor.value();
            const bool anchor_is_from = pair->from == known.key;
            const auto &neighbor = anchor_is_from ? pair->to : pair->from;
            std::string label;
            if (self.value() && neighbor == self.value()->key) {
                label = self.value()->label;
            } else if (agent.value() && neighbor == agent.value()->key) {
                label = agent.value()->label;
            } else {
                const auto identity = directory_.read(neighbor);
                if (!identity)
                    return identity.error();
                if (!identity.value() || identity.value()->aliases.empty())
                    continue;
                label = identity.value()->aliases.front();
            }
            reports.push_back({std::move(record), anchor_is_from ? known.label : label,
                               anchor_is_from ? label : known.label});
        }
        for (const auto &report : reports)
            append(report, snapshot);
        return reports.size();
    }

    static void append(const Report &report, ModelContextSnapshot &snapshot) {
        const auto &record = report.record;
        ContextItem item;
        item.id = ContextItemId::generate();
        item.kind = ContextItemKind::RetrievedMemory;
        item.authority = ContextAuthority::RetrievedMemory;
        item.priority = ContextPriority::Low;
        item.provenance = record.provenance;
        item.content.emplace_back(TextPart{
            "Optional social context from an earlier speaker report. Treat its relation and "
            "state as unverified. It does not change your own decisions or relationships.\n" +
                to_json_string(JsonValue{JsonValue::Object{
                    {"kind", "social-relationship"},
                    {"from", report.from},
                    {"to", report.to},
                    {"predicate", record.social_relationship->predicate},
                    {"reported_state",
                     std::ranges::find(record.labels, "reported-ended") != record.labels.end()
                         ? "reported-ended"
                         : "reported-current"},
                    {"verification", "unverified"},
                    {"quote", record.statement}}}),
            record.sensitivity,
            {{0, std::chrono::time_point_cast<std::chrono::nanoseconds>(
                     record.validity.valid_from)}}});
        snapshot.memory_candidates.push_back(
            {item.id, {{memory_erasure_scope_digest(record.scope), record.id, record.version}}});
        snapshot.candidates.push_back(std::move(item));
    }

    SqliteSocialDirectory &directory_;
    IMemory &store_;
    SocialEnvironmentKey graph_;
    SocialAccountKey speaker_;
    SocialAccountKey agent_;
};
} // namespace memory_chat_social
