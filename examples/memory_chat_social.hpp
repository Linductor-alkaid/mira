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
#include <ranges>

namespace memory_chat_social {
using namespace mira;

inline constexpr std::array predicates{"works_with", "friends_with", "mentors", "family_of"};

inline ConversationSystemPrompt conversation_prompt() {
    return {"You are Mira, an independent agent. Decide which requests to take on based on your "
            "goals, values, circumstances, and commitments. Decide how to use information in "
            "conversation. The host keeps session history. For durable interpersonal memory, "
            "consider calling retain_social_relationship before replying. In particular, consider "
            "recording clear new relationship information and explicit corrections or endings to "
            "relationships you have recalled. You decide if the report has enough evidence and "
            "is worth retaining. Reported views about you are the speaker's perspective. "
            "You may use the other exposed tools when useful. Tool results arrive on your next "
            "turn. A text reply without a tool call ends the conversation.",
            "mira.cli.memory-chat.social.v1"};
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

    void recall(std::string_view message, const OperationContext &context,
                ModelContextSnapshot &snapshot) const {
        if (message.empty() || message.size() > 4096)
            return;
        std::vector<Participant> participants;
        add_account(participants, speaker_, "current speaker");
        add_account(participants, agent_, "Mira");
        const auto aliases =
            directory_.scan_message_aliases(graph_, std::string{message}, context, 3);
        if (!aliases) {
            std::cerr << "social relationship alias scan failed: " << aliases.error().safe_message
                      << '\n';
            return;
        }
        for (const auto &alias : aliases.value().matches) {
            const auto match = directory_.resolve(graph_, alias.surface);
            if (!match) {
                std::cerr << "social relationship alias lookup failed: "
                          << match.error().safe_message << '\n';
                continue;
            }
            if (match.value().resolution == SocialAliasResolution::Unique)
                add(participants, match.value().matches.front().key, alias.surface);
        }
        std::vector<Report> reports;
        for (const auto &from : participants)
            for (const auto &to : participants)
                if (from.key != to.key)
                    read_pair(from, to, reports);
        std::ranges::stable_sort(reports, std::greater{},
                                 [](const Report &row) { return row.record.recorded_at; });
        for (const auto &report : reports | std::views::take(6))
            append(report, snapshot);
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

    static void add(std::vector<Participant> &rows, SocialObjectKey key, std::string label) {
        if (std::ranges::find(rows, key, &Participant::key) == rows.end())
            rows.push_back({key, std::move(label)});
    }

    void add_account(std::vector<Participant> &rows, const SocialAccountKey &account,
                     std::string label) const {
        const auto binding = directory_.resolve_account(graph_, account);
        if (!binding)
            std::cerr << "social relationship participant lookup failed: "
                      << binding.error().safe_message << '\n';
        else if (binding.value())
            add(rows, binding.value()->object, std::move(label));
    }

    void read_pair(const Participant &from, const Participant &to, std::vector<Report> &out) const {
        const auto scope = social_relationship_scope({from.key, to.key});
        if (!scope)
            return;
        for (const auto *predicate : predicates) {
            if (std::string_view{predicate} != "mentors" && to.key.object < from.key.object)
                continue;
            MemoryQuery query;
            query.scopes = {scope.value()};
            query.social_relationship_predicate = predicate;
            query.labels = std::vector<std::string>{"reported-current", "reported-ended"};
            query.max_results = 8;
            auto found = store_.query(query);
            if (!found) {
                std::cerr << "social relationship recall failed: " << found.error().safe_message
                          << '\n';
                continue;
            }
            auto &records = found.value().records;
            if (!records.empty()) {
                const auto newest =
                    std::ranges::max_element(records, {}, &MemoryRecord::recorded_at);
                out.push_back({std::move(*newest), from.label, to.label});
            }
        }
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
