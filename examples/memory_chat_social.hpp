#pragma once

#include <mira/context_retrieval.hpp>
#include <mira/conversation_log.hpp>
#include <mira/conversation_loop.hpp>
#include <mira/model_gateway.hpp>
#include <mira/social_profile.hpp>
#include <mira/sqlite_social_directory.hpp>
#include <mira/tool_executor.hpp>

#include <algorithm>
#include <array>
#include <charconv>
#include <iostream>
#include <map>
#include <set>
#include <span>
#include <utility>

namespace memory_chat_social {
using namespace mira;

inline constexpr std::array predicates{"works_with", "friends_with", "mentors", "family_of"};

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
        "conversation. The host keeps session history. Query social memory only when a "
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
        "mira.cli.memory-chat.social.v7"};
}

struct Endpoint {
    std::string kind;
    std::string mention;
    std::string prior_name{};
};

inline std::optional<std::chrono::sys_days> parse_calendar_day(std::string_view text) {
    using namespace std::chrono;
    if (text.size() != 10 || text[4] != '-' || text[7] != '-')
        return {};
    const auto number = [text](std::size_t start, std::size_t count) {
        unsigned value = 0;
        const auto *end = text.data() + start + count;
        const auto parsed = std::from_chars(text.data() + start, end, value);
        return parsed.ec == std::errc{} && parsed.ptr == end ? value : 0U;
    };
    const auto yyyy = number(0, 4);
    // Keep local midnight and its UTC offset inside SQLite's epoch-nanosecond range.
    if (yyyy < 1970 || yyyy > 2261)
        return {};
    const year_month_day date{year{static_cast<int>(yyyy)}, month{number(5, 2)}, day{number(8, 2)}};
    if (!date.ok())
        return {};
    return sys_days{date};
}

struct Selection {
    Endpoint from;
    Endpoint to;
    std::string predicate;
    std::string quote;
    bool ended = false;
    std::string prior_quote;
    std::optional<ConversationSegmentEntry> antecedent;
    std::optional<std::chrono::sys_days> effective_day;
};

inline BuiltinToolRegistration select(std::string_view message,
                                      std::span<const ConversationSegmentEntry> earlier,
                                      std::optional<Selection> &selected) {
    BuiltinToolSpec spec;
    spec.wire_name = "retain_social_relationship";
    spec.description =
        "Optionally remember one lasting interpersonal relationship supported by this speaker's "
        "latest message. Select a start, a continuing relationship, or an explicit ending. "
        "Historical starts and endings can be retained even if they happened long ago. Quote the "
        "complete clause supporting both endpoints and state. Explicit corrections to a remembered "
        "relationship are useful to retain. When a new report says the relationship has ended, "
        "select ended even if retrieved memory still describes it as current. For a dated start "
        "(current) or end (ended), include the stated date in the quote and normalize it to "
        "YYYY-MM-DD in effective_on. The current state starts on the given date, even if it "
        "is in the future. Use an empty effective_on for an undated report. Use speaker for "
        "the person speaking, agent "
        "for this assistant, and named for a specific third party. A report about the agent still "
        "reflects the speaker's perspective. When a named endpoint is a clear reference to "
        "someone named in an earlier user turn, use the exact reference in the current quote, "
        "the literal earlier name in its prior_name field, and an exact excerpt of that turn "
        "containing the name in prior_quote. Otherwise use empty prior fields. For mentors, "
        "from is the mentor. For the other "
        "predicates either direction is acceptable. Skip ambiguous references, hypothetical "
        "relationships, momentary interactions, and questions. Use at most once, then reply "
        "normally.";
    spec.has_side_effects = true;
    spec.parameters_schema = {parse_json(R"({
        "type":"object",
        "properties":{
            "from_kind":{"type":"string","enum":["speaker","agent","named"]},
            "from_mention":{"type":"string","description":"Exact first endpoint reference in the quote"},
            "from_prior_name":{"type":"string","description":"Name from the earlier user quote if needed, otherwise empty"},
            "to_kind":{"type":"string","enum":["speaker","agent","named"]},
            "to_mention":{"type":"string","description":"Exact second endpoint reference in the quote"},
            "to_prior_name":{"type":"string","description":"Name from the earlier user quote if needed, otherwise empty"},
            "prior_quote":{"type":"string","description":"Exact earlier user excerpt naming the referenced people, otherwise empty"},
            "predicate":{"type":"string","enum":["works_with","friends_with","mentors","family_of"]},
            "state":{"type":"string","enum":["current","ended"]},
            "effective_on":{"type":"string","description":"Date when the selected state starts, YYYY-MM-DD, supported by the quote. Empty if unstated."},
            "quote":{"type":"string","description":"Exact excerpt from the latest speaker message"}
        },
        "required":["from_kind","from_mention","from_prior_name","to_kind","to_mention","to_prior_name","prior_quote","predicate","state","effective_on","quote"],
        "additionalProperties":false
    })")
                                  .value()};
    return {std::move(spec),
            [message, earlier, &selected](const JsonValue &args,
                                          const OperationContext &) -> Result<JsonValue> {
                const auto field = [&](std::string_view key) {
                    return *args.find(key)->as_string();
                };
                Selection row{{field("from_kind"), field("from_mention"), field("from_prior_name")},
                              {field("to_kind"), field("to_mention"), field("to_prior_name")},
                              field("predicate"),
                              field("quote"),
                              field("state") == "ended",
                              field("prior_quote"),
                              std::nullopt,
                              std::nullopt};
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
                const auto uses_prior = !row.from.prior_name.empty() || !row.to.prior_name.empty();
                const auto valid_prior_name = [&](const Endpoint &end) {
                    return end.prior_name.empty() ||
                           (end.kind == "named" && end.prior_name.size() <= 80 &&
                            row.prior_quote.find(end.prior_name) != std::string::npos);
                };
                if (uses_prior != !row.prior_quote.empty() || row.prior_quote.size() > 256 ||
                    !valid_prior_name(row.from) || !valid_prior_name(row.to))
                    return JsonValue{JsonValue::Object{{"status", "unresolved_reference"}}};
                if (uses_prior) {
                    for (const auto &turn : earlier) {
                        if (turn.text.find(row.prior_quote) != std::string::npos &&
                            (!row.antecedent ||
                             turn.session_sequence > row.antecedent->session_sequence))
                            row.antecedent = turn;
                    }
                    if (!row.antecedent)
                        return JsonValue{JsonValue::Object{{"status", "unresolved_reference"}}};
                }
                if (const auto date = field("effective_on"); !date.empty()) {
                    row.effective_day = parse_calendar_day(date);
                    if (!row.effective_day)
                        return JsonValue{JsonValue::Object{{"status", "invalid_effective_date"}}};
                }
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
    Relationships(SqliteSocialDirectory &directory, IMemory &store, const PrincipalContext &owner,
                  const std::string &reporter, std::chrono::minutes time_offset)
        : directory_(directory), store_(store), graph_{owner.tenant_id, owner.user_id.value},
          reporter_(reporter),
          speaker_{account_namespace("local-cli-relationship-speaker", reporter),
                   owner.host_id.value},
          agent_{"local-cli-relationship-agent", owner.host_id.value}, time_offset_(time_offset) {}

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
        const auto antecedent = validate_antecedent(selection, source, events);
        if (!antecedent)
            return antecedent.error();
        const auto recorded =
            std::chrono::time_point_cast<std::chrono::system_clock::duration>(event.timestamp.wall);
        const auto effective =
            selection.effective_day ? midnight(*selection.effective_day) : recorded;
        if (effective.time_since_epoch().count() <= 0)
            return skipped("social relationship effective date is out of range");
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
        auto record = make_social_relationship(
            pair, {selection.predicate, SocialAttributeSource::Inferred}, selection.quote,
            event.event_id, {effective, {}}, recorded, antecedent.value());
        if (!record)
            return record.error();
        record.value().labels = {selection.ended ? "reported-ended" : "reported-current",
                                 std::string(kSocialReporterLabelPrefix) + reporter_};
        MemoryCandidate candidate;
        candidate.proposed = std::move(record).value();
        candidate.evidence = candidate.proposed.provenance;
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
            "you need to identify the relation itself. Set as_of for a historical question. "
            "Use an empty as_of for the current state. Use at most once per turn.";
        spec.parameters_schema = {parse_json(R"({
            "type":"object",
            "properties":{
                "first_kind":{"type":"string","enum":["speaker","agent","named"]},
                "first_name":{"type":"string","description":"Known alias if named, otherwise empty"},
                "second_kind":{"type":"string","enum":["speaker","agent","named"]},
                "second_name":{"type":"string","description":"Known alias if named, otherwise empty"},
                "predicate":{"type":"string","enum":["works_with","friends_with","mentors","family_of","any"]},
                "as_of":{"type":"string","description":"Historical local calendar date YYYY-MM-DD. Empty for the current state."}
            },
            "required":["first_kind","first_name","second_kind","second_name","predicate","as_of"],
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
                    std::optional<std::chrono::system_clock::time_point> as_of;
                    if (const auto date = field("as_of"); !date.empty()) {
                        const auto day = parse_calendar_day(date);
                        if (!day)
                            return recall_status("invalid_query_date");
                        as_of = midnight(*day);
                        if (*as_of > std::chrono::system_clock::now())
                            return recall_status("future_query_date");
                    }
                    const auto count = recall({field("first_kind"), field("first_name")},
                                              {field("second_kind"), field("second_name")},
                                              field("predicate"), as_of, context, snapshot);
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

    BuiltinToolRegistration shared_mentors_tool(ModelContextSnapshot &snapshot,
                                                bool &queried) const {
        BuiltinToolSpec spec;
        spec.wire_name = "recall_shared_mentors";
        spec.description =
            "Check whether two known students have the same current mentor in earlier reports. "
            "Returns supporting reports when available. Insufficient evidence leaves the "
            "answer uncertain. Shares one lookup per turn with the other relationship tools.";
        spec.parameters_schema = {parse_json(R"({
            "type":"object",
            "properties":{
                "first_kind":{"type":"string","enum":["speaker","agent","named"]},
                "first_name":{"type":"string","description":"Known alias if named, otherwise empty"},
                "second_kind":{"type":"string","enum":["speaker","agent","named"]},
                "second_name":{"type":"string","description":"Known alias if named, otherwise empty"}
            },
            "required":["first_kind","first_name","second_kind","second_name"],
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
                    const auto count = recall_shared_mentors(
                        {field("first_kind"), field("first_name")},
                        {field("second_kind"), field("second_name")}, context, snapshot);
                    if (!count)
                        return count.error();
                    return recall_status(count.value() ? "available_in_context"
                                                       : "insufficient_evidence");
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

    Result<std::optional<EventId>> validate_antecedent(const Selection &selection,
                                                       const SocialMessageEvidence &source,
                                                       const IEventStore &events) const {
        if (!selection.antecedent)
            return std::optional<EventId>{};
        const auto &turn = *selection.antecedent;
        if (turn.session_sequence == 0 || turn.session_sequence >= source.message.sequence)
            return skipped("social relationship reference must precede the report");
        const auto indexed =
            directory_.read_message_evidence(source.speaker.environment, source.message.session,
                                             turn.session_sequence - 1, turn.session_sequence, 1);
        if (!indexed)
            return indexed.error();
        if (indexed.value().evidence.size() != 1)
            return skipped("social relationship reference is unavailable");
        const auto &reference = indexed.value().evidence.front();
        EventSliceQuery query;
        query.session_id = source.message.session;
        query.after_sequence = turn.session_sequence - 1;
        query.through_sequence = turn.session_sequence;
        query.limit = 1;
        const auto page = events.read_slice(query);
        if (!page)
            return page.error();
        if (page.value().events.size() != 1 || reference.speaker != source.speaker ||
            reference.message.event != turn.origin ||
            page.value().events.front().integrity != reference.event_integrity)
            return skipped("social relationship reference changed");
        const auto entry = project_conversation_entry(page.value().events.front());
        if (!entry)
            return entry.error();
        if (!entry.value() || entry.value()->kind != ConversationEntry::Kind::UserMessage ||
            entry.value()->text.find(selection.prior_quote) == std::string::npos)
            return skipped("social relationship reference excerpt is unavailable");
        return std::optional{turn.origin};
    }

    Result<SocialObjectKey> resolve(const Endpoint &endpoint, EventId event) {
        if (endpoint.kind != "named") {
            const auto binding = directory_.observe_account(
                graph_, endpoint.kind == "agent" ? agent_ : speaker_, event);
            if (!binding)
                return binding.error();
            return binding.value().object;
        }
        const auto &name = endpoint.prior_name.empty() ? endpoint.mention : endpoint.prior_name;
        const auto match = directory_.resolve(graph_, name);
        if (!match)
            return match.error();
        if (match.value().resolution == SocialAliasResolution::Unique)
            return match.value().matches.front().key;
        if (match.value().resolution == SocialAliasResolution::Ambiguous)
            return skipped("social relationship name is ambiguous");
        const SocialObjectKey candidate{graph_, Id128::generate()};
        const auto activated = directory_.activate(candidate, {1, {name}});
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

    std::chrono::system_clock::time_point midnight(std::chrono::sys_days day) const {
        const auto utc = day - time_offset_;
        return std::chrono::time_point_cast<std::chrono::system_clock::duration>(utc);
    }

    [[nodiscard]] Result<std::size_t>
    recall(const Endpoint &first, const Endpoint &second, std::string_view predicate,
           std::optional<std::chrono::system_clock::time_point> as_of,
           const OperationContext &context, ModelContextSnapshot &snapshot) const {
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
        std::vector<std::vector<Report>> groups;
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
                query.social_relationship_latest_by_reporter = true;
                query.as_of_valid = as_of;
                query.max_results = 8;
                auto found = store_.query(query);
                if (!found)
                    return found.error();
                if (!found.value().records.empty()) {
                    auto &group = groups.emplace_back();
                    for (auto &record : found.value().records)
                        group.push_back({std::move(record), left->label, right.label});
                }
            }
        }
        for (const auto &group : groups)
            append_reports(group, snapshot);
        return groups.size();
    }

    Result<MemoryQueryResult> query_neighbors(const SocialObjectKey &anchor,
                                              std::string_view predicate,
                                              SocialRelationshipDirection direction,
                                              std::size_t limit) const {
        const auto scope = social_object_scope(anchor);
        if (!scope)
            return scope.error();
        MemoryQuery query;
        query.scopes = {scope.value()};
        query.social_relationship_predicate = predicate;
        query.social_relationship_direction = direction;
        query.social_relationship_latest_by_reporter = true;
        query.labels = std::vector<std::string>{"reported-current", "reported-ended"};
        query.max_results = limit;
        return store_.query(query);
    }

    static bool reported_ended(const MemoryRecord &record) {
        return std::ranges::find(record.labels, "reported-ended") != record.labels.end();
    }

    Result<std::optional<std::string>> participant_label(const SocialObjectKey &key) const {
        for (const auto kind : {"speaker", "agent"}) {
            const auto participant = lookup({kind, {}});
            if (!participant)
                return participant.error();
            if (participant.value() && participant.value()->key == key)
                return std::optional{participant.value()->label};
        }
        const auto identity = directory_.read(key);
        if (!identity)
            return identity.error();
        if (identity.value() && !identity.value()->aliases.empty())
            return std::optional{identity.value()->aliases.front()};
        return std::optional<std::string>{};
    }

    Result<std::size_t> recall_shared_mentors(const Endpoint &first, const Endpoint &second,
                                              const OperationContext &context,
                                              ModelContextSnapshot &snapshot) const {
        if (context.cancelled_or_expired(Timestamp::now()))
            return skipped("social relationship lookup expired");
        const auto left = lookup(first);
        if (!left)
            return left.error();
        const auto right = lookup(second);
        if (!right)
            return right.error();
        if (!left.value() || !right.value() || left.value()->key == right.value()->key)
            return std::size_t{0};
        constexpr auto incoming = SocialRelationshipDirection::Incoming;
        constexpr std::size_t limit = 32;
        auto left_reports = query_neighbors(left.value()->key, "mentors", incoming, limit);
        if (!left_reports)
            return left_reports.error();
        if (left_reports.value().records.empty())
            return std::size_t{0};
        auto right_reports = query_neighbors(right.value()->key, "mentors", incoming, limit);
        if (!right_reports)
            return right_reports.error();

        if (left_reports.value().quality.degraded || right_reports.value().quality.degraded ||
            left_reports.value().records.size() == limit ||
            right_reports.value().records.size() == limit)
            return std::size_t{0};
        const auto ended_scopes = [](const auto &records) {
            std::set<std::string> ended;
            for (const auto &record : records) {
                if (reported_ended(record))
                    ended.insert(record.scope.subject_id);
            }
            return ended;
        };
        const auto left_ended = ended_scopes(left_reports.value().records);
        const auto right_ended = ended_scopes(right_reports.value().records);
        std::map<Id128, const MemoryRecord *> left_by_mentor;
        for (const auto &record : left_reports.value().records) {
            const auto pair = social_relationship_endpoints(record.scope);
            if (!pair || pair->to != left.value()->key)
                return skipped("social relationship endpoints are unavailable");
            if (!left_ended.contains(record.scope.subject_id))
                left_by_mentor.emplace(pair->from.object, &record);
        }
        std::vector<std::array<Report, 2>> evidence;
        std::set<Id128> matched_mentors;
        for (auto &record : right_reports.value().records) {
            if (context.cancelled_or_expired(Timestamp::now()))
                return skipped("social relationship lookup expired");
            const auto pair = social_relationship_endpoints(record.scope);
            if (!pair || pair->to != right.value()->key)
                return skipped("social relationship endpoints are unavailable");
            const auto matching = left_by_mentor.find(pair->from.object);
            if (right_ended.contains(record.scope.subject_id) || matching == left_by_mentor.end() ||
                !matched_mentors.insert(pair->from.object).second)
                continue;
            const auto label = participant_label(pair->from);
            if (!label)
                return label.error();
            if (!label.value())
                continue;
            evidence.push_back({Report{*matching->second, *label.value(), left.value()->label},
                                Report{std::move(record), *label.value(), right.value()->label}});
            if (evidence.size() == 2)
                break;
        }
        for (const auto &group : evidence)
            append_reports(group, snapshot, true);
        return evidence.size();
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
        auto found = query_neighbors(anchor.value()->key, predicate, direction, 16);
        if (!found)
            return found.error();
        if (found.value().records.empty())
            return std::size_t{0};

        std::vector<std::vector<Report>> groups;
        std::map<std::string, std::size_t> group_by_pair;
        for (auto &record : found.value().records) {
            if (context.cancelled_or_expired(Timestamp::now()))
                return skipped("social relationship lookup expired");
            const auto pair = social_relationship_endpoints(record.scope);
            if (!pair)
                return skipped("social relationship endpoints are unavailable");
            const auto &known = *anchor.value();
            const bool anchor_is_from = pair->from == known.key;
            const auto &neighbor = anchor_is_from ? pair->to : pair->from;
            const auto label = participant_label(neighbor);
            if (!label)
                return label.error();
            if (!label.value())
                continue;
            const auto pair_key = record.scope.subject_id;
            auto group = group_by_pair.find(pair_key);
            if (group == group_by_pair.end()) {
                if (groups.size() == 4)
                    continue;
                group = group_by_pair.emplace(pair_key, groups.size()).first;
                groups.emplace_back();
            }
            groups[group->second].push_back({std::move(record),
                                             anchor_is_from ? known.label : *label.value(),
                                             anchor_is_from ? *label.value() : known.label});
        }
        for (const auto &group : groups)
            append_reports(group, snapshot);
        return groups.size();
    }

    static void append_reports(std::span<const Report> reports, ModelContextSnapshot &snapshot,
                               bool shared_mentor = false) {
        ContextItem item;
        item.id = ContextItemId::generate();
        item.kind = ContextItemKind::RetrievedMemory;
        item.authority = ContextAuthority::RetrievedMemory;
        item.priority = ContextPriority::Low;
        MemoryUseCandidate use{item.id, {}};
        TextPart part;
        part.sensitivity = reports.front().record.sensitivity;
        part.text =
            shared_mentor
                ? "The following two earlier reports name the same mentor for both students. "
                  "Treat both reports as unverified.\n"
                : "Earlier speaker reports about this relationship. Treat each as "
                  "unverified and keep each source's view separate. Time labels mark when the "
                  "reported state took effect.\n";
        for (const auto &report : reports) {
            const auto &record = report.record;
            part.sensitivity = std::max(part.sensitivity, record.sensitivity);
            if (!use.records.empty())
                part.text += '\n';
            part.context_times.push_back({use.records.empty() ? 0 : part.text.size(),
                                          std::chrono::time_point_cast<std::chrono::nanoseconds>(
                                              record.validity.valid_from)});
            part.text += to_json_string(JsonValue{JsonValue::Object{
                {"kind", "social-relationship"},
                {"from", report.from},
                {"to", report.to},
                {"predicate", record.social_relationship->predicate},
                {"reported_state", reported_ended(record) ? "reported-ended" : "reported-current"},
                {"verification", "unverified"},
                {"reported_by", std::string(social_relationship_reporter(record))},
                {"quote", record.statement}}});
            for (const auto event : record.provenance) {
                if (std::ranges::find(item.provenance, event) == item.provenance.end())
                    item.provenance.push_back(event);
            }
            use.records.push_back(
                {memory_erasure_scope_digest(record.scope), record.id, record.version});
        }
        item.content.emplace_back(std::move(part));
        snapshot.memory_candidates.push_back(std::move(use));
        snapshot.candidates.push_back(std::move(item));
    }

    SqliteSocialDirectory &directory_;
    IMemory &store_;
    SocialEnvironmentKey graph_;
    std::string reporter_;
    SocialAccountKey speaker_;
    SocialAccountKey agent_;
    std::chrono::minutes time_offset_;
};
} // namespace memory_chat_social
