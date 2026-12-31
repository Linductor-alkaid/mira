#include "memory_agent_recall.hpp"
#include "memory_agent_enrichment.hpp"

#include "context_support.hpp"
#include "memory_agent_support.hpp"

#include <mira/social_profile.hpp>

#include <algorithm>

namespace mira::memory_agent_detail {
namespace {
std::string_view verification_prefix(const MemoryRecord &record) {
    if (record.verification == MemoryVerification::Unverified &&
        (record.kind == MemoryKind::Episode || record.kind == MemoryKind::EnvironmentFact ||
         record.kind == MemoryKind::ApplicationFact))
        return "[unverified] ";
    return {};
}
} // namespace

std::string recall_line(const MemoryRecord &record, std::span<const MemoryScope> scopes,
                        const MemoryScope &session, std::optional<EventId> external_input) {
    if (record.social_attribute) {
        const auto &attribute = *record.social_attribute;
        JsonValue line = JsonValue::Object{
            {"kind", "social-attribute"},
            {"field", attribute.field},
            {"statement", record.statement},
            {"source", std::string(social_attribute_source_name(attribute.source))},
            {"verification", memory_verification_name(record.verification)},
        };
        if (external_input)
            line.set("input_reference", external_input->to_string());
        if (attribute.source == SocialAttributeSource::Reported)
            line.set("reported_by", std::string(social_relationship_reporter(record)));
        return to_json_string(line);
    }
    if (record.kind != MemoryKind::Preference)
        return std::string(verification_prefix(record)) + record.statement;
    const char *applies_to = "authorized-scope";
    if (record.scope == session)
        applies_to = "current-session";
    const auto slot = std::ranges::find(scopes, record.scope) - scopes.begin();
    return to_json_string(JsonValue::Object{
        {"kind", "preference"},
        {"use", "advisory"},
        {"applies_to", applies_to},
        {"scope", memory_scope_kind_name(record.scope.kind)},
        {"scope_slot", static_cast<std::size_t>(slot)},
        {"verification", memory_verification_name(record.verification)},
        {"statement", record.statement},
    });
}

ContextItem memory_block(RecallBlock block, const std::string &source_id,
                         std::optional<std::size_t> group_index) {
    ContextItem item;
    auto seed = "mira.memory.recall|" + source_id + "|" + std::to_string(block.count);
    if (group_index)
        seed += "|" + std::to_string(*group_index);
    item.id = ContextItemId{context_asset_id_from_seed(seed).value};
    item.kind = ContextItemKind::RetrievedMemory;
    item.authority = ContextAuthority::RetrievedMemory;
    item.sequence = group_index.value_or(0);
    std::string text = std::string{kRecallHeader} + std::to_string(block.count) + "]";
    if (block.has_preferences)
        text += kPreferenceAdvisory;
    for (auto &stamp : block.context_times)
        stamp.offset += text.size();
    text += block.lines;
    item.provenance = std::move(block.provenance);
    item.content.emplace_back(
        TextPart{std::move(text), block.sensitivity, std::move(block.context_times)});
    return item;
}

bool in_scopes(const MemoryRecord &record, const std::vector<MemoryScope> &scopes) {
    return std::find(scopes.begin(), scopes.end(), record.scope) != scopes.end();
}
bool in_group(const MemoryRecord &record, const MemoryRecallGroup &group) {
    return group.kinds.empty() ||
           std::find(group.kinds.begin(), group.kinds.end(), record.kind) != group.kinds.end();
}
bool group_uses_embedding(const MemoryRecallGroup &group) {
    return std::all_of(group.kinds.begin(), group.kinds.end(), [](MemoryKind kind) {
        const auto &legs = memory_kind_policy(kind).retrieval_legs;
        return std::find(legs.begin(), legs.end(), MemoryRetrievalLeg::Semantic) != legs.end();
    });
}

} // namespace mira::memory_agent_detail

namespace mira {
using memory_agent_detail::in_scopes;
using memory_agent_detail::kRecallSeparator;
using memory_agent_detail::memory_block;
using memory_agent_detail::recall_line;
using memory_agent_detail::RecallBlock;

namespace {
// The managed role supplies individual records to Gateway. Keep the byte-bounded
// grouped Recall wire format unchanged for its existing consumers.
std::string managed_recall_line(const MemoryRecord &record, std::span<const MemoryScope> scopes,
                                std::optional<EventId> external_input) {
    if (record.social_attribute || record.social_relationship)
        return to_json_string(memory_agent_detail::social_line(record, scopes.front(), external_input));
    const bool world = record.kind == MemoryKind::EnvironmentFact ||
                       record.kind == MemoryKind::ApplicationFact;
    if (world || record.kind == MemoryKind::Procedure || record.kind == MemoryKind::SkillHint ||
        record.kind == MemoryKind::RecoveryLesson) {
        JsonValue line = JsonValue::Object{
            {"kind", memory_kind_name(record.kind)},
            {"use", world ? "historical-observation-recheck" : "advisory-only"},
            {"verification", memory_verification_name(record.verification)},
            {"statement", record.statement}};
        if (!record.provenance.empty())
            line.set("source_event", record.provenance.front().to_string());
        return to_json_string(line);
    }
    return recall_line(record, scopes, {}, external_input);
}
} // namespace

Result<JsonValue> MemoryAgentService::self_history(const MemoryScope &scope,
                                                   const OperationContext &context) const {
    if (context.cancelled_or_expired(Timestamp::now()))
        return memory_agent_support::error(context.cancelled() ? ErrorCode::Cancelled
                                                               : ErrorCode::DeadlineExceeded,
                                           "self history interrupted");
    auto current = current_self(scope);
    if (!current)
        return current.error();
    JsonValue::Array entries;
    const auto revision = current.value() ? current.value()->version : 0;
    auto remaining = revision;
    // Walk only the retained predecessor chain. Never fall back to a different
    // record, tenant or revision when compaction has left a gap.
    if (revision > 1) {
        MemoryQuery query;
        query.scopes = {scope};
        query.record_id = current.value()->id;
        query.max_results = 1;
        query.token_budget = 8192;
        query.max_sensitivity = Sensitivity::Sensitive;
        auto from = current.value()->validity.valid_from;
        while (remaining > 1 && entries.size() < 8) {
            if (context.cancelled_or_expired(Timestamp::now()))
                return memory_agent_support::error(
                    context.cancelled() ? ErrorCode::Cancelled : ErrorCode::DeadlineExceeded,
                    "self history interrupted");
            if (from <= std::chrono::system_clock::time_point{})
                break;
            query.as_of_valid = from - std::chrono::system_clock::duration{1};
            auto page = state_->memory->query(query);
            if (!page)
                return page.error();
            if (page.value().quality.degraded || page.value().records.empty())
                break;
            const auto &prior = page.value().records.front();
            if (prior.scope != scope || !is_self_memory(prior) ||
                prior.status != MemoryStatus::Active || prior.sensitivity == Sensitivity::Secret ||
                prior.version != remaining - 1 || prior.validity.valid_from >= from)
                break;
            entries.emplace_back(
                JsonValue::Object{{"revision", prior.version},
                                  {"description", prior.statement},
                                  {"source_event", prior.provenance.front().to_string()},
                                  {"valid_from_unix_nanos", wall_nanos(prior.validity.valid_from)},
                                  {"valid_until_unix_nanos", wall_nanos(from)}});
            from = prior.validity.valid_from;
            --remaining;
        }
    }
    return JsonValue{JsonValue::Object{{"historical", true},
                                       {"current_revision", revision},
                                       {"incomplete", remaining > 1},
                                       {"entries", std::move(entries)}}};
}

Result<std::vector<AgentMemoryHit>>
MemoryAgentService::recall_agent_context(const PrincipalContext &principal, std::string text,
                                         std::span<const MemoryScope> additional_scopes,
                                         std::optional<EventId> external_input,
                                         const AgentMemoryReference *retained) const {
    const MemoryScope agent{MemoryScopeKind::Agent, "mira", principal.tenant_id.to_string()};
    std::vector<MemoryScope> scopes{agent};
    if (retained) {
        if (retained->scope != agent && (retained->scope.kind != MemoryScopeKind::SocialObject ||
                                         retained->scope.tenant_id != agent.tenant_id))
            return make_memory_error(MemoryDomainCode::ScopeDenied,
                                     "invalid retained memory scope");
        scopes.front() = retained->scope;
        external_input = retained->input;
    } else {
        for (const auto &scope : additional_scopes)
            if (std::ranges::find(scopes, scope) == scopes.end())
                scopes.push_back(scope);
    }

    std::vector<AgentMemoryHit> items;
    for (const auto &scope : scopes) {
        MemoryQuery query;
        query.scopes = {scope};
        query.text = text;
        if (retained) {
            query.record_id = retained->record;
            query.restore_retained = true;
        }
        query.max_sensitivity = Sensitivity::Sensitive;
        if (scope.kind == MemoryScopeKind::SocialObject)
            query.kinds = std::vector<MemoryKind>{MemoryKind::SocialAttribute};
        auto hits = state_->memory->query(query);
        if (!hits)
            return hits.error();
        for (const auto &record : hits.value().records) {
            if (!in_scopes(record, query.scopes) || record.status != MemoryStatus::Active ||
                record.sensitivity == Sensitivity::Secret || is_self_memory(record))
                continue;
            RecallBlock block;
            block.count = 1;
            block.lines = std::string{kRecallSeparator} +
                          managed_recall_line(record, query.scopes, external_input);
            block.has_preferences = record.kind == MemoryKind::Preference;
            block.provenance = record.provenance;
            block.sensitivity = record.sensitivity;
            auto item = memory_block(std::move(block), record.id.to_string(), std::nullopt);
            item.sequence = items.size();
            items.push_back(AgentMemoryHit{
                std::move(item),
                {record.id, scope, record.social_attribute ? external_input : std::nullopt}});
        }

        // A social-object scope authorizes the relationship edges incident to
        // that object. Relationship records have their own SocialRelationship
        // scope, so they need the directed neighbor query rather than the
        // ordinary scope query above.
        if (scope.kind == MemoryScopeKind::SocialObject) {
            MemoryQuery neighbors;
            neighbors.scopes = {scope};
            neighbors.kinds = std::vector<MemoryKind>{MemoryKind::SocialRelationship};
            neighbors.social_relationship_direction = SocialRelationshipDirection::Either;
            neighbors.social_relationship_latest_by_reporter = true;
            neighbors.max_sensitivity = Sensitivity::Sensitive;
            if (retained)
                neighbors.social_read = SocialReadMode::Context;
            neighbors.max_results = 32;
            neighbors.token_budget = 4'096;
            auto related = state_->memory->query(neighbors);
            if (!related)
                return related.error();
            for (const auto &record : related.value().records) {
                if ((retained && retained->record != record.id) ||
                    record.status != MemoryStatus::Active || !record.social_relationship ||
                    record.sensitivity == Sensitivity::Secret ||
                    record.kind != MemoryKind::SocialRelationship || is_self_memory(record))
                    continue;
                const auto endpoints = social_relationship_endpoints(record.scope);
                if (!endpoints)
                    continue;
                const auto from_scope = social_object_scope(endpoints->from);
                const auto to_scope = social_object_scope(endpoints->to);
                if ((!from_scope || from_scope.value() != scope) &&
                    (!to_scope || to_scope.value() != scope))
                    continue;
                RecallBlock block;
                block.count = 1;
                block.lines = std::string{kRecallSeparator} +
                              managed_recall_line(record, neighbors.scopes, external_input);
                block.provenance = record.provenance;
                block.sensitivity = record.sensitivity;
                auto item = memory_block(std::move(block), record.id.to_string(), std::nullopt);
                item.sequence = items.size();
                items.push_back(AgentMemoryHit{std::move(item), {record.id, scope, external_input}});
            }
        }
    }
    return items;
}

} // namespace mira
