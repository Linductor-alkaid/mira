#include "memory_agent_enrichment.hpp"

#include "memory_agent_support.hpp"

#include <mira/social_profile.hpp>

#include <algorithm>

namespace mira {
namespace {
using memory_agent_support::error;
MemoryQuery neighbors_of(const MemoryScope &scope) {
    MemoryQuery query;
    query.scopes = {scope};
    query.social_read = SocialReadMode::Context;
    query.social_relationship_direction = SocialRelationshipDirection::Either;
    query.social_relationship_latest_by_reporter = true;
    query.max_sensitivity = Sensitivity::Sensitive;
    return query;
}
bool visible(const MemoryRecord &record, const MemoryScope &anchor) {
    if (record.status != MemoryStatus::Active || record.sensitivity == Sensitivity::Secret)
        return false;
    if (record.social_attribute)
        return record.scope == anchor;
    const auto pair = social_relationship_endpoints(record.scope);
    if (!pair || !record.social_relationship)
        return false;
    const auto from = social_object_scope(pair->from);
    const auto to = social_object_scope(pair->to);
    return (from && from.value() == anchor) || (to && to.value() == anchor);
}
Result<void> check(const OperationContext &context) {
    if (context.cancelled_or_expired(Timestamp::now()))
        return error(context.cancelled() ? ErrorCode::Cancelled : ErrorCode::DeadlineExceeded,
                     "social memory read interrupted");
    return {};
}
} // namespace

namespace memory_agent_detail {
WallTimePoint speech_time(const JsonValue &message, const EventEnvelope &event) {
    if (const auto *received = message.find("received_at_ns"); received && received->is_integer())
        return WallTimePoint{std::chrono::nanoseconds{*received->as_integer()}};
    return event.timestamp.wall;
}

JsonValue social_line(const MemoryRecord &record, const MemoryScope &anchor,
                      std::optional<EventId> input) {
    const bool edge = record.social_relationship.has_value();
    const auto source = edge ? record.social_relationship->source : record.social_attribute->source;
    JsonValue line =
        JsonValue::Object{{"kind", memory_kind_name(record.kind)},
                          {"statement", record.statement},
                          {"source", std::string(social_attribute_source_name(source))},
                          {"verification", memory_verification_name(record.verification)},
                          {"valid_from_unix_nanos", wall_nanos(record.validity.valid_from)}};
    if (input)
        line.set("input_reference", input->to_string());
    if (record.validity.valid_until)
        line.set("valid_until_unix_nanos", wall_nanos(*record.validity.valid_until));
    if (source == SocialAttributeSource::Reported)
        line.set("reported_by", std::string(social_relationship_reporter(record)));
    if (!edge) {
        line.set("field", record.social_attribute->field);
    } else if (auto pair = social_relationship_endpoints(record.scope)) {
        line.set("relationship_id", record.id.to_string());
        line.set("predicate", record.social_relationship->predicate);
        line.set("from", pair->from.object.to_string());
        line.set("to", pair->to.object.to_string());
        const auto from = social_object_scope(pair->from);
        line.set("direction", from && from.value() == anchor ? "outgoing" : "incoming");
    }
    return line;
}

// Prior assertions are hints, never synthetic events or selectable page citations.
// Keep trusted endpoint identities in records; do not parse them back from message text.
Result<void> supply_prior_assertions(IMemory &memory, MemoryAgentInput &input,
                                     const MemoryScope &owner, std::size_t budget,
                                     const OperationContext &context,
                                     std::vector<MemoryRecord> &edges) {
    if (input.speech.empty() || owner.kind != MemoryScopeKind::Agent || owner.subject_id != "mira")
        return {};
    std::set<std::string> queried;
    budget = std::min<std::size_t>(budget, 16384);
    for (const auto &event : input.events) {
        auto found = input.speech.find(event.event_id);
        if (found == input.speech.end())
            continue;
        auto &speech = found->second;
        const auto anchor = social_object_scope(speech.speaker);
        if (!anchor || anchor.value().tenant_id != owner.tenant_id)
            return error(ErrorCode::PermissionDenied, "invalid social speaker");
        if (queried.size() >= 8 || !queried.insert(anchor.value().subject_id).second)
            continue;
        const auto at = speech_time(speech.message, event);
        constexpr std::size_t overhead = std::string_view{R"(,"prior_assertions":[])"}.size();
        if (budget <= overhead)
            break;
        JsonValue::Array prior;
        MemoryQuery attributes;
        attributes.scopes = {anchor.value()};
        attributes.max_sensitivity = Sensitivity::Sensitive;
        attributes.social_read = SocialReadMode::Context;
        for (auto query : {attributes, neighbors_of(anchor.value())}) {
            if (auto ok = check(context); !ok)
                return ok;
            query.max_results = 8;
            auto page = memory.query(query);
            if (!page)
                return page.error();
            for (const auto &record : page.value().records) {
                if (!visible(record, anchor.value()) || record.validity.valid_from > at)
                    continue;
                auto line = social_line(record, anchor.value());
                const auto size = to_json_string(line).size() + (prior.empty() ? overhead : 1);
                if (size > budget)
                    continue;
                budget -= size;
                prior.push_back(std::move(line));
                if (record.social_relationship)
                    edges.push_back(record);
            }
        }
        if (!prior.empty())
            speech.message.set("prior_assertions", std::move(prior));
    }
    return {};
}
} // namespace memory_agent_detail

Result<JsonValue> MemoryAgentService::social_history(const MemoryScope &anchor,
                                                     const JsonValue &args,
                                                     const OperationContext &context) const {
    if (auto ok = check(context); !ok)
        return ok.error();
    if (!is_social_object_scope(anchor))
        return error(ErrorCode::PermissionDenied, "expected an authenticated speaker");
    MemoryQuery query;
    query.max_results = 9;
    query.max_sensitivity = Sensitivity::Sensitive;
    query.token_budget = 8192;
    query.social_read = SocialReadMode::History;
    query.scopes = {anchor};
    if (const auto *field = args.find("field"); field && field->is_string()) {
        query.social_attribute_field = *field->as_string();
    } else {
        const auto *id = args.find("relationship_id");
        if (!id || !id->is_string())
            return error(ErrorCode::InvalidArgument, "missing relationship id");
        auto neighbors = state_->memory->query(neighbors_of(anchor));
        if (!neighbors)
            return neighbors.error();
        for (const auto &edge : neighbors.value().records) {
            if (edge.social_relationship && visible(edge, anchor) &&
                edge.id.to_string() == *id->as_string()) {
                query.scopes = {edge.scope};
                query.social_relationship_predicate = edge.social_relationship->predicate;
                break;
            }
        }
        if (!query.social_relationship_predicate)
            return error(ErrorCode::PermissionDenied, "relationship is not a current neighbor");
    }
    if (auto ok = check(context); !ok)
        return ok.error();
    auto page = state_->memory->query(query);
    if (!page)
        return page.error();
    if (auto ok = check(context); !ok)
        return ok.error();
    JsonValue::Array entries;
    for (const auto &record : page.value().records) {
        if (entries.size() == 8)
            break;
        if (record.scope != query.scopes.front() || !visible(record, anchor))
            return error(ErrorCode::DataLoss, "social history returned an unauthorized assertion");
        auto line = memory_agent_detail::social_line(record, anchor);
        line.set("recorded_at_unix_nanos", wall_nanos(record.recorded_at));
        if (!record.provenance.empty())
            line.set("source_event", record.provenance.front().to_string());
        entries.push_back(std::move(line));
    }
    return JsonValue{JsonValue::Object{
        {"historical", true},
        {"incomplete", page.value().quality.degraded || page.value().records.size() > 8},
        {"entries", std::move(entries)}}};
}
} // namespace mira
