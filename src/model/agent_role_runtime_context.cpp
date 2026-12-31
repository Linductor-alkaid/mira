#include <mira/agent_role_runtime.hpp>
#include <mira/context_contracts.hpp>
#include <mira/json.hpp>
#include <mira/model_digest.hpp>
#include <mira/text_segmentation.hpp>

#include <algorithm>
#include <map>
#include <set>
#include <tuple>
#include <utility>

#include "continuous_conversation_support.hpp"
#include "outward_inbox.hpp"

namespace mira {
namespace {

Error role_error(ErrorCode code, std::string message) {
    Error error;
    error.code = code;
    error.domain = "mira.agent_role_runtime";
    error.safe_message = std::move(message);
    return error;
}

std::string bounded_summary(std::string_view value) {
    return std::string(truncate_utf8(value, 4096));
}

std::size_t text_bytes(const ContextItem &item) {
    std::size_t bytes = 0;
    for (const auto &part : item.content)
        if (const auto *text = std::get_if<TextPart>(&part))
            bytes += text->text.size();
    return bytes;
}

std::string context_item_text(const ContextItem &item) {
    std::string text;
    for (const auto &part : item.content)
        if (const auto *value = std::get_if<TextPart>(&part)) {
            if (!text.empty())
                text.push_back('\n');
            text += value->text;
        }
    return text;
}

// A historical tool receipt is not a memory store.
void compact_recall_results(std::vector<ModelInputItem> &history) {
    std::set<std::string_view> queries, archives;
    for (auto &item : history) {
        for (auto &part : item.content) {
            if (auto *call = std::get_if<ToolCallPart>(&part)) {
                if (call->wire_name == "revise_self" && call->arguments.find("description")) {
                    call->arguments.set("description", "[self description omitted]");
                    call->arguments_digest = digest_string(to_json_string(call->arguments));
                }
                if (call->wire_name == "context_history" || call->wire_name == "social_history")
                    archives.insert(call->provider_call_id.value);
                if (call->wire_name == "context_recall" && call->arguments.find("query"))
                    queries.insert(call->provider_call_id.value);
                continue;
            }
            auto *result = std::get_if<ToolResultPart>(&part);
            if (result && archives.erase(result->provider_call_id.value) && !result->failed) {
                result->result = JsonValue::Object{{"historical", true}, {"compacted", true}};
                continue;
            }
            if (!result || !queries.erase(result->provider_call_id.value) || result->failed)
                continue;
            const auto *hits = result->result.find("recalled");
            if (!hits || !hits->as_array())
                continue;
            JsonValue::Array ids;
            for (const auto &hit : *hits->as_array())
                if (const auto *id = hit.find("context_id"))
                    ids.emplace_back(JsonValue::Object{{"context_id", *id}});
            result->result.set("recalled", std::move(ids));
        }
    }
}

Result<std::vector<ModelInputItem>> history_from_json(const JsonValue &value) {
    ModelRequest envelope;
    envelope.contract_version = SchemaVersion{2, 0};
    envelope.request_id = ModelRequestId::generate();
    envelope.operation_id = OperationId::generate();
    envelope.task_id = TaskId::generate();
    envelope.profile_id = ModelProfileId::generate();
    auto encoded = model_request_to_json(envelope);
    encoded.set("input", value);
    auto parsed = model_request_from_json(encoded);
    if (!parsed)
        return parsed.error();
    return std::move(parsed).value().input;
}

} // namespace

void AgentRoleRuntime::begin_role_context_generation(AgentRole role,
                                                     const OperationContext &context) {
    std::unique_lock lock(mutex_);
    auto *active = active_role(role);
    if (!active || closed_)
        return;
    ++active->context_generation;
    active->context_removed.clear();
    active->context_arrival.clear();
    for (const auto &id : active->goal_items)
        active->context_items.erase(id);
    active->goal_items.clear();
    for (const auto &[id, ref] : active->memory_items)
        active->context_items.erase(id);
    std::erase_if(active->memory_items, [&](const auto &entry) {
        return !active->context_retained.contains(entry.first);
    });
    std::erase_if(active->context_items, [&](const auto &entry) {
        return entry.second.kind == ContextItemKind::RetrievedMemory &&
               !active->context_retained.contains(entry.first);
    });
    if (!memory_agent_ || active->memory_items.empty())
        return;
    const auto memory = memory_agent_;
    const auto principal = *memory_principal_;
    const auto retained = active->memory_items;
    lock.unlock();
    for (const auto &[id, ref] : retained) {
        if (context.cancelled_or_expired(Timestamp::now()))
            return;
        auto hits = memory->recall_agent_context(principal, {}, {}, {}, &ref);
        if (!hits) {
            (void)append_event("MiraAgentContextRetrievalDegraded",
                               JsonValue::Object{{"role", agent_role_name(role)},
                                                 {"reason", hits.error().safe_message}},
                               context);
            continue;
        }
        const std::lock_guard guard(mutex_);
        if (hits.value().empty()) {
            active->context_retained.erase(id);
            active->memory_items.erase(id);
        } else {
            auto &item = hits.value().front().item;
            item.priority = ContextPriority::High;
            active->context_items.insert_or_assign(id, std::move(item));
        }
    }
}

Result<std::vector<ContextItemId>> AgentRoleRuntime::refresh_role_context(
    AgentRole role, std::string query, const OperationContext &context, bool new_message,
    std::optional<EventId> external_input) {
    std::set<ContextItemId> retained;
    std::shared_ptr<MemoryAgentService> memory;
    PrincipalContext principal;
    if (query.empty())
        return role_error(ErrorCode::InvalidArgument, "context query must not be empty");

    std::vector<ModelInputItem> history;
    std::map<ContextItemId, std::uint64_t> removed;
    std::uint64_t generation = 0;
    {
        const std::lock_guard lock(mutex_);
        auto *active = active_role(role);
        if (!active || closed_)
            return role_error(ErrorCode::InvalidState, "role context is not available");
        memory = memory_agent_;
        if (!memory && !context_retriever_)
            return std::vector<ContextItemId>{};
        if (memory)
            principal = *memory_principal_;
        if (new_message && role == AgentRole::Decision)
            retained = active->context_retained;
        history = active->history;
        removed = active->context_removed;
        generation = active->context_generation;
    }

    ContextQuery context_query;
    context_query.session = event_session_;
    context_query.text = bounded_summary(query);
    std::vector<ContextItem> candidates;
    std::map<ContextItemId, AgentMemoryReference> references;
    if (memory) {
        std::vector<MemoryScope> additional_scopes;
        if (role == AgentRole::Outward && external_input && external_memory_scopes_) {
            auto resolved = external_memory_scopes_(*external_input);
            if (!resolved) {
                (void)append_event(
                    "MiraAgentContextSocialScopeDegraded",
                    JsonValue::Object{{"reason", resolved.error().safe_message}}, context);
            } else {
                additional_scopes = std::move(resolved).value();
            }
        }
        auto recalled = memory->recall_agent_context(principal, context_query.text,
                                                      additional_scopes, external_input);
        if (!recalled)
            return recalled.error();
        // Ranks from independent lookups are local. An object's first
        // result competes alongside the first shared result for this input.
        std::size_t shared_rank = 0, object_rank = 0;
        for (auto &hit : recalled.value()) {
            hit.item.sequence = hit.reference.scope.kind == MemoryScopeKind::SocialObject
                                    ? object_rank++
                                    : shared_rank++;
            references.emplace(hit.item.id, std::move(hit.reference));
            candidates.push_back(std::move(hit.item));
        }
    }
    std::set<ContextItemId> goals;
    if (memory && role == AgentRole::Decision && commitments_) {
        auto listed = commitments_->list(context);
        if (!listed)
            return listed.error();
        auto matches = recall_goal_context(listed.value(), context_query.text, retained);
        std::size_t rank = 0;
        for (auto &item : matches) {
            goals.insert(item.id);
            item.sequence = rank++;
            candidates.push_back(std::move(item));
        }
    }
    if (context_retriever_) {
        auto retrieved = context_retriever_->retrieve(context_query, context_retrieval_budget_);
        if (!retrieved)
            return retrieved.error();
        for (const auto &candidate : retrieved.value().candidates)
            for (auto &item : context_items_from_candidate(candidate))
                candidates.push_back(std::move(item));
    }

    std::set<std::string> history_digests;
    for (const auto &entry : history) {
        std::string text;
        for (const auto &part : entry.content)
            if (const auto *value = std::get_if<TextPart>(&part))
                text += value->text;
        if (!text.empty())
            history_digests.insert(digest_string(text).to_string());
    }

    std::vector<ContextItem> incoming;
    std::set<ContextItemId> incoming_ids;
    for (auto &item : candidates) {
        const auto removed_at = removed.find(item.id);
        if (removed_at != removed.end() && removed_at->second == generation)
            continue;
        const auto text = context_item_text(item);
        if (!text.empty() && history_digests.contains(digest_string(text).to_string()))
            continue;
        if (!incoming_ids.insert(item.id).second)
            continue;
        incoming.push_back(std::move(item));
    }

    std::vector<ContextItemId> ids;
    if (incoming.empty())
        return ids;
    {
        const std::lock_guard lock(mutex_);
        auto *active = active_role(role);
        if (!active || closed_)
            return role_error(ErrorCode::InvalidState, "role context is not available");
        for (auto &item : incoming) {
            const auto removed_at = active->context_removed.find(item.id);
            if (removed_at != active->context_removed.end() &&
                removed_at->second == active->context_generation)
                continue;
            if (active->context_retained.contains(item.id))
                item.priority = ContextPriority::High;
            const auto id = item.id;
            const auto arrival =
                active->context_arrival.try_emplace(id, active->context_arrival.size());
            // An edge can match both endpoints. Preserve the first authorized
            // input and direction, including the reference used for retention.
            if (new_message && !arrival.second && active->memory_items.contains(id))
                continue;
            if (auto ref = references.find(id); ref != references.end())
                active->memory_items.insert_or_assign(id, std::move(ref->second));
            if (goals.contains(id))
                active->goal_items.insert(id);
            active->context_items.insert_or_assign(id, std::move(item));
            ids.push_back(id);
        }
    }
    if (auto persisted = persist_role_checkpoint(role); !persisted)
        return persisted.error();
    return ids;
}

Result<JsonValue> AgentRoleRuntime::recall_role_context(AgentRole role, std::string query,
                                                         const OperationContext &context) {
    if (context.cancelled_or_expired(Timestamp::now()))
        return role_error(context.cancelled() ? ErrorCode::Cancelled : ErrorCode::DeadlineExceeded,
                          "context recall was interrupted");
    auto ids = refresh_role_context(role, std::move(query), context, false);
    if (!ids)
        return ids.error();
    JsonValue::Array recalled;
    {
        const std::lock_guard lock(mutex_);
        const auto *active = active_role(role);
        for (const auto &id : ids.value()) {
            if (active == nullptr)
                break;
            const auto found = active->context_items.find(id);
            if (found == active->context_items.end())
                continue;
            recalled.emplace_back(JsonValue::Object{{"context_id", id.to_string()},
                                                   {"text", context_item_text(found->second)}});
        }
    }
    return JsonValue{JsonValue::Object{{"recalled", JsonValue{std::move(recalled)}}}};
}

Result<JsonValue> AgentRoleRuntime::retain_role_context(AgentRole role, std::string item_id,
                                                         const OperationContext &context) {
    if (context.cancelled_or_expired(Timestamp::now()))
        return role_error(context.cancelled() ? ErrorCode::Cancelled : ErrorCode::DeadlineExceeded,
                          "context retain was interrupted");
    const auto id = ContextItemId::parse(item_id);
    if (!id)
        return role_error(ErrorCode::InvalidArgument, "context_id is invalid");
    TaskId task;
    {
        std::lock_guard lock(mutex_);
        auto *active = active_role(role);
        const bool self = current_self_ && current_self_->id.value == id->value;
        if (!active || (!self && !active->context_items.contains(*id)))
            return role_error(ErrorCode::NotFound, "context item is not in the role working context");
        if (self) {
            // Use the current revision, never pin a copy to this role's checkpoint.
            active->context_removed.erase(*id);
        } else {
            active->context_retained.insert(*id);
            active->context_items.at(*id).priority = ContextPriority::High;
        }
        task = active->spec.task_id;
    }
    if (auto recorded = append_event(
            "MiraAgentContextRetained",
            JsonValue::Object{{"role", agent_role_name(role)}, {"context_id", item_id}}, context,
            task);
        !recorded)
        return recorded.error();
    if (auto persisted = persist_role_checkpoint(role); !persisted)
        return persisted.error();
    return JsonValue{JsonValue::Object{{"retained", true}, {"context_id", item_id}}};
}

Result<JsonValue> AgentRoleRuntime::remove_role_context(AgentRole role, std::string item_id,
                                                         const OperationContext &context) {
    if (context.cancelled_or_expired(Timestamp::now()))
        return role_error(context.cancelled() ? ErrorCode::Cancelled : ErrorCode::DeadlineExceeded,
                          "context remove was interrupted");
    const auto id = ContextItemId::parse(item_id);
    if (!id)
        return role_error(ErrorCode::InvalidArgument, "context_id is invalid");
    TaskId task;
    {
        std::lock_guard lock(mutex_);
        auto *active = active_role(role);
        const bool self = current_self_ && current_self_->id.value == id->value;
        if (!active || (!self && !active->context_items.contains(*id)))
            return role_error(ErrorCode::NotFound, "context item is not in the role working context");
        active->context_removed[*id] = active->context_generation;
        active->context_retained.erase(*id);
        active->memory_items.erase(*id);
        active->context_items.erase(*id);
        task = active->spec.task_id;
    }
    if (auto recorded = append_event(
            "MiraAgentContextRemoved",
            JsonValue::Object{{"role", agent_role_name(role)}, {"context_id", item_id}}, context,
            task);
        !recorded)
        return recorded.error();
    if (auto persisted = persist_role_checkpoint(role); !persisted)
        return persisted.error();
    return JsonValue{JsonValue::Object{{"removed", true}, {"context_id", item_id}}};
}

bool AgentRoleRuntime::role_memory_window_ready(AgentRole role,
                                                 const ConversationLoopResult &result) const {
    std::vector<ModelInputItem> history;
    {
        const std::lock_guard lock(mutex_);
        const auto *active = active_role(role);
        if (closed_ || active == nullptr || active->history.empty())
            return false;
        history = active->history;
    }

    // A history window is eligible only when the retained protocol is complete.
    // This prevents Record from treating an unfinished native tool exchange as
    // a closed prefix. The primary signal comes from the actual fully assembled
    // provider request, not from ModelInputItem count or JSON byte size.
    if (!continuous_support::complete_protocol(history))
        return false;
    return result.last_context_admission.has_value() &&
           result.last_context_admission->budget.checkpoint_recommended;
}

Result<void> AgentRoleRuntime::release_role_history_window(
    AgentRole role, const ConversationLoopResult &result, std::size_t recorded_end,
    const OperationContext &context) {
    if (!result.last_context_admission.has_value())
        return role_error(ErrorCode::InvalidState,
                          "role history has no provider context admission");

    {
        const std::lock_guard lock(mutex_);
        auto *active = active_role(role);
        if (closed_ || active == nullptr)
            return role_error(ErrorCode::InvalidState, "role history is not available");
        if (!continuous_support::complete_protocol(active->history))
            return role_error(ErrorCode::InvalidState,
                              "role history has an unfinished protocol exchange");

        const auto &admission = *result.last_context_admission;
        const auto target = static_cast<std::uint64_t>(
            static_cast<double>(admission.budget.input_budget_tokens) *
            ContextLimits{}.trim_watermark);
        auto estimated = admission.budget.estimated_tokens;
        if (estimated < target)
            return {};

        // The current answer was appended after the last request. Only final
        // answers already in that request can end a removable older turn.
        // An open handoff can leave even older turns outside the recorded prefix.
        if (recorded_end <= active->history_offset)
            return {};
        const auto limit = std::min({result.last_request_history.size(), active->history.size(),
                                     recorded_end - active->history_offset});
        std::size_t release = 0;
        for (std::size_t index = 0; index < limit; ++index) {
            // The system and request envelopes precede the history in admission.
            const auto audit_index = index + 2;
            if (audit_index >= admission.item_audit.size())
                break;
            estimated -= std::min(estimated, admission.item_audit[audit_index].estimated_tokens);
            if (active->history[index].provenance.source != continuous_support::kRoleOutputSource)
                continue;
            release = index + 1;
            if (estimated < target)
                break;
        }
        if (!release)
            return {};
        active->history_offset += release;
        active->history.erase(active->history.begin(),
                              active->history.begin() + static_cast<std::ptrdiff_t>(release));
    }
    if (auto recorded = append_event(
            "MiraAgentRoleHistoryWindowReleased",
            JsonValue::Object{{"role", agent_role_name(role)},
                              {"reason", "closed_prefix_recorded"}},
            context);
        !recorded)
        return recorded.error();
    return {};
}

Result<void> AgentRoleRuntime::register_history_tools(BuiltinToolRegistry &registry,
                                                      AgentRole role) {
    BuiltinToolSpec tool;
    tool.has_side_effects = false;
    if (role == AgentRole::Outward && external_memory_scopes_) {
        tool.wire_name = "social_history";
        tool.description =
            "Read retained assertions for an authenticated input_reference. Supply field OR "
            "relationship_id from a recalled edge. Historical reports, not current facts.";
        tool.parameters_schema = JsonSchema{parse_json(R"({"type":"object","properties":{
            "input_reference":{"type":"string","minLength":32,"maxLength":32},
            "field":{"type":"string","minLength":1,"maxLength":64},
            "relationship_id":{"type":"string","minLength":32,"maxLength":32}},
            "required":["input_reference"],"additionalProperties":false})")
                                                .value()};
        return registry.register_tool(
            std::move(tool),
            [this](const JsonValue &args, const OperationContext &caller) -> Result<JsonValue> {
                auto id = EventId::parse(*args.find("input_reference")->as_string());
                if (!id || id->is_nil() ||
                    bool(args.find("field")) == bool(args.find("relationship_id")))
                    return role_error(ErrorCode::InvalidArgument, "choose a field or relationship");
                if (caller.cancelled_or_expired(Timestamp::now()))
                    return role_error(caller.cancelled() ? ErrorCode::Cancelled
                                                         : ErrorCode::DeadlineExceeded,
                                      "social history interrupted");
                auto scopes = external_memory_scopes_(*id);
                if (!scopes)
                    return scopes.error();
                if (scopes.value().size() != 1 ||
                    scopes.value().front().tenant_id != memory_scope_.tenant_id)
                    return role_error(ErrorCode::PermissionDenied, "no authorized social object");
                return memory_agent_->social_history(scopes.value().front(), args, caller);
            });
    }
    if (role != AgentRole::Decision)
        return {};
    tool.wire_name = "context_history";
    tool.description =
        "Read historical self revisions (omit goal_id), past goal definitions or recurring "
        "occurrences (goal_id). Pass next_cursor as cursor to page that goal. Data only.";
    tool.parameters_schema = JsonSchema{parse_json(R"({"type":"object","properties":{
        "goal_id":{"type":"string","minLength":1,"maxLength":64},
        "cursor":{"type":"string","minLength":1,"maxLength":48}},
        "additionalProperties":false})")
                                            .value()};
    return registry.register_tool(
        std::move(tool),
        [this](const JsonValue &args, const OperationContext &caller) -> Result<JsonValue> {
            const auto *cursor = args.find("cursor");
            if (const auto *id = args.find("goal_id")) {
                if (!commitments_)
                    return role_error(ErrorCode::UnsupportedCapability, "no goal history");
                return commitments_->history(*id->as_string(), caller,
                                             cursor ? *cursor->as_string() : "");
            }
            if (cursor)
                return role_error(ErrorCode::InvalidArgument, "cursor requires goal_id");
            return memory_agent_->self_history(memory_scope_, caller);
        });
}

Result<JsonValue> AgentRoleRuntime::revise_self(const JsonValue &args, const OperationContext &context) {
    const auto &description = *args.find("description")->as_string();
    const auto revision = args.find("revision")->as_integer();
    if (!revision || *revision < 0)
        return role_error(ErrorCode::InvalidArgument, "expected a non-negative self revision");
    if (context.cancelled_or_expired(Timestamp::now()))
        return role_error(context.cancelled() ? ErrorCode::Cancelled : ErrorCode::DeadlineExceeded,
                          "self revision was interrupted");
    auto decision = append_event_receipt(
        "MiraSelfRevisionRequested",
        JsonValue::Object{{"revision", *revision}, {"digest", digest_string(description).to_string()}},
        context);
    if (!decision)
        return decision.error();
    auto saved = memory_agent_->revise_self(memory_scope_, description,
                                            static_cast<std::uint64_t>(*revision),
                                            decision.value().event_id);
    if (!saved)
        return saved.error();
    const auto version = static_cast<std::int64_t>(saved.value().version);
    {
        std::lock_guard lock(mutex_);
        current_self_ = std::move(saved).value();
    }
    return JsonValue{JsonValue::Object{{"revision", version}}};
}

Result<ModelContextSnapshot> AgentRoleRuntime::role_context(const ModelRequest &request,
                                                             const OperationContext &) {
    ModelContextSnapshot snapshot;
    const auto &limits = gateway_->context_admission();
    auto capacity = limits.max_candidate_items;
    if (const auto profile = gateway_->router().find(request.profile_id)) {
        const auto maximum = profile->capabilities.limits.max_input_items;
        capacity = std::min(capacity, maximum - std::min(maximum, request.input.size()));
    }
    AgentRole role = AgentRole::Outward;
    {
        const std::lock_guard lock(mutex_);
        if (request.task_id == decision_active_.spec.task_id)
            role = AgentRole::Decision;
        else if (request.task_id != outward_active_.spec.task_id)
            return snapshot;
        const auto *active = active_role(role);
        if (!active)
            return snapshot;
        std::size_t remaining = limits.max_candidate_bytes;
        const auto admit = [&](const ContextItem &item) {
            if (snapshot.candidates.size() >= capacity)
                return;
            const auto bytes = text_bytes(item);
            if (bytes > remaining)
                return;
            remaining -= bytes;
            snapshot.candidates.push_back(item);
            // Layer 0 takes the caller's rank from sequence, including
            // when it needs to trim memory at the hard watermark.
            snapshot.candidates.back().sequence = snapshot.candidates.size() - 1;
        };
        if (current_self_) {
            const auto &self = *current_self_;
            ContextItem item;
            item.id = ContextItemId{self.id.value};
            if (!active->context_removed.contains(item.id)) {
                item.kind = ContextItemKind::RetrievedMemory;
                item.authority = ContextAuthority::RetrievedMemory;
                item.priority = ContextPriority::High;
                item.provenance = self.provenance;
                auto text = to_json_string(
                    JsonValue::Object{{"context_id", item.id.to_string()},
                                      {"revision", static_cast<std::int64_t>(self.version)},
                                      {"description", self.statement}});
                item.content.emplace_back(TextPart{"[Mira self] " + text, self.sensitivity});
                admit(item);
            }
        }
        std::vector<const ContextItem *> ordered, replay;
        for (const auto &[id, item] : active->context_items) {
            const auto removed = active->context_removed.find(id);
            if (removed != active->context_removed.end() &&
                removed->second == active->context_generation)
                continue;
            (item.wire_role ? replay : ordered).push_back(&item);
        }
        const auto rank = [&](const ContextItem *item) {
            const auto found = active->context_arrival.find(item->id);
            const auto order = found == active->context_arrival.end()
                                   ? active->context_arrival.size()
                                   : found->second;
            return std::tuple{item->priority, item->sequence, order};
        };
        // Stable input order resolves ties for retained references without
        // a fresh hit. New matches use their arrival order, not random IDs.
        std::ranges::stable_sort(ordered, {}, rank);
        for (const auto *item : ordered)
            admit(*item);

        // Optional native history is atomic even at the supplier's byte and
        // count limits. The gateway independently enforces its token budget.
        if (replay.size() <= capacity - snapshot.candidates.size()) {
            std::size_t replay_bytes = 0;
            for (const auto *item : replay)
                replay_bytes += text_bytes(*item);
            if (replay_bytes <= remaining) {
                std::ranges::stable_sort(replay, {}, &ContextItem::sequence);
                for (const auto *item : replay)
                    admit(*item);
            }
        }
        snapshot.prepend_history = true;
        snapshot.current = [this, role] {
            const std::lock_guard guard(mutex_);
            const auto *current_role = active_role(role);
            return !closed_ && current_role != nullptr && !current_role->stopping &&
                   !current_role->failure;
        };
        snapshot.refreshable = snapshot.current;
    }
    return snapshot;
}

Result<void> AgentRoleRuntime::persist_role_checkpoint(AgentRole role, bool settling_turn,
                                                        std::size_t recorded_end) {
    std::unique_lock lock(mutex_);
    auto *active = active_role(role);
    if (!active || (closed_ && !settling_turn))
        return role_error(ErrorCode::InvalidState, "role checkpoint is not available");

    std::size_t release = 0;
    if (recorded_end) {
        // Only the worker may touch live history. An idle scan can drop a
        // recorded turn only when a newer complete answer follows it.
        if (active->loop || active->failure || recorded_end <= active->history_offset)
            return {};
        bool newer_answer = false;
        for (auto i = active->history.size(); i > 0; --i) {
            if (active->history[i - 1].provenance.source != continuous_support::kRoleOutputSource)
                continue;
            if (newer_answer && i <= recorded_end - active->history_offset) {
                release = i;
                break;
            }
            newer_answer = true;
        }
        if (!release || !continuous_support::complete_protocol(active->history))
            return {};
    }

    // Only settlement ends the live tool exchange. Earlier checkpoints must
    // compact their copy without hiding a result from the next model call.
    if (settling_turn)
        compact_recall_results(active->history);
    const auto task = active->spec.task_id;
    std::vector<ModelInputItem> history(
        active->history.begin() + static_cast<std::ptrdiff_t>(release), active->history.end());
    std::vector<ContextItem> context_items;
    for (const auto &[id, item] : active->context_items)
        if (!active->goal_items.contains(id) && !active->memory_items.contains(id))
            context_items.push_back(item);
    const auto memory_items = active->memory_items;
    const auto context_removed = active->context_removed;
    const auto context_retained = active->context_retained;
    const auto context_generation = active->context_generation;
    const auto history_offset = active->history_offset + release;
    // A turn owns its history already. An idle trim must not race a new turn
    // between committing the shorter checkpoint and replacing its history.
    if (!release)
        lock.unlock();

    if (role == AgentRole::Outward && read_input_) {
        if (auto stripped = outward_inbox::checkpoint_inputs(history); !stripped)
            return stripped.error();
    }
    if (!settling_turn)
        compact_recall_results(history);
    JsonValue::Array items;
    for (const auto &item : context_items)
        items.emplace_back(context_item_to_json(item));
    JsonValue::Array removed;
    for (const auto &[id, generation] : context_removed)
        removed.emplace_back(JsonValue::Object{{"context_id", id.to_string()},
                                               {"generation", static_cast<std::int64_t>(generation)}});
    JsonValue::Array retained;
    for (const auto &id : context_retained) {
        const auto found = memory_items.find(id);
        if (found == memory_items.end()) {
            retained.emplace_back(id.to_string());
            continue;
        }
        const auto &ref = found->second;
        JsonValue entry = JsonValue::Object{{"context_id", id.to_string()},
                                            {"record", ref.record.to_string()},
                                            {"scope", memory_scope_to_json(ref.scope)}};
        if (ref.input)
            entry.set("input_reference", ref.input->to_string());
        retained.push_back(std::move(entry));
    }
    auto saved = append_event(
        "MiraAgentRoleCheckpoint",
        JsonValue::Object{{"role", agent_role_name(role)},
                          {"history", continuous_support::input_json(history)},
                          {"history_offset", static_cast<std::int64_t>(history_offset)},
                          {"context_items", JsonValue{std::move(items)}},
                          {"context_removed", JsonValue{std::move(removed)}},
                          {"context_retained", JsonValue{std::move(retained)}},
                          {"context_generation", static_cast<std::int64_t>(context_generation)}},
        {}, task);
    if (!saved || !release)
        return saved;
    active->history.erase(active->history.begin(),
                          active->history.begin() + static_cast<std::ptrdiff_t>(release));
    active->history_offset += release;
    lock.unlock();
    return append_event("MiraAgentRoleHistoryWindowReleased",
                        JsonValue::Object{{"role", agent_role_name(role)},
                                          {"reason", "time_window_recorded"}},
                        {}, task);
}

Result<void> AgentRoleRuntime::restore_role_histories() {
    struct Checkpoint {
        std::pair<WallTimePoint, SessionSequence> order;
        JsonValue payload;
    };
    std::map<std::string, Checkpoint> latest;
    std::optional<EventSourceSession> cursor;
    for (;;) {
        auto sources = events_->read_sources(
            EventSourceQuery{"MiraAgentRoleCheckpoint", runtime_id_, cursor, 32});
        if (!sources) {
            if (sources.error().code == ErrorCode::UnsupportedCapability)
                return {};
            return sources.error();
        }
        for (const auto &source : sources.value().sources) {
            EventQuery query{source.session, std::nullopt, 4096};
            for (;;) {
                auto page = events_->read(query);
                if (!page)
                    return page.error();
                for (const auto &event : page.value().events) {
                    if (event.runtime_id != runtime_id_ ||
                        event.payload.type != "MiraAgentRoleCheckpoint")
                        continue;
                    auto payload = parse_json(event.payload.data);
                    const auto *role = payload ? payload.value().find("role") : nullptr;
                    if (!role || !role->as_string())
                        return role_error(ErrorCode::DataLoss, "role checkpoint has no role");
                    const auto order = std::pair{event.timestamp.wall, event.session_sequence};
                    const auto name = *role->as_string();
                    const auto prior = latest.find(name);
                    if (prior == latest.end() || prior->second.order < order)
                        latest[name] = Checkpoint{order, std::move(payload).value()};
                }
                if (!page.value().has_more || page.value().events.empty())
                    break;
                query.after_sequence = page.value().events.back().session_sequence;
            }
        }
        if (!sources.value().has_more || sources.value().sources.empty())
            break;
        cursor = sources.value().sources.back();
    }

    // No workers or timers can see these roles until initialization succeeds.
    for (auto *active : {&outward_active_, &decision_active_}) {
        const auto selected = latest.find(agent_role_name(active->spec.role));
        if (selected == latest.end())
            continue;
        const auto &payload = selected->second.payload;
        const auto *history = payload.find("history");
        const auto *items = payload.find("context_items");
        const auto *removed = payload.find("context_removed");
        const auto *retained = payload.find("context_retained");
        const auto *generation = payload.find("context_generation");
        if (!history || !history->is_array() || !items || !items->is_array())
            return role_error(ErrorCode::DataLoss, "role checkpoint is incomplete");

        auto restored_history = history_from_json(*history);
        if (!restored_history)
            return restored_history.error();
        if (active->spec.role == AgentRole::Outward && read_input_) {
            auto restored = outward_inbox::checkpoint_inputs(restored_history.value(), read_input_,
                                                             read_publication_);
            if (!restored)
                return restored.error();
        }
        active->history = std::move(restored_history).value();
        if (const auto *offset = payload.find("history_offset"); offset && offset->as_integer())
            active->history_offset = static_cast<std::size_t>(*offset->as_integer());
        for (const auto &encoded : *items->as_array()) {
            auto item = context_item_from_json(encoded);
            if (!item)
                return item.error();
            active->context_items.emplace(item.value().id, std::move(item).value());
        }
        if (removed && removed->is_array()) {
            for (const auto &entry : *removed->as_array()) {
                const auto *id = entry.find("context_id");
                const auto *at = entry.find("generation");
                if (!id || !id->as_string() || !at || !at->as_integer())
                    continue;
                const auto parsed = ContextItemId::parse(*id->as_string());
                if (parsed)
                    active->context_removed.emplace(
                        *parsed, static_cast<std::uint64_t>(*at->as_integer()));
            }
        }
        if (retained && retained->is_array()) {
            for (const auto &entry : *retained->as_array()) {
                if (entry.as_string()) {
                    if (auto id = ContextItemId::parse(*entry.as_string()))
                        active->context_retained.insert(*id);
                    continue;
                }
                const auto *key = entry.find("context_id");
                const auto *record = entry.find("record");
                const auto *scope = entry.find("scope");
                auto id = key && key->as_string() ? ContextItemId::parse(*key->as_string())
                                                  : std::nullopt;
                auto source = record && record->as_string() ? MemoryId::parse(*record->as_string())
                                                            : std::nullopt;
                if (!id || !source || !scope)
                    return role_error(ErrorCode::DataLoss, "invalid retained memory reference");
                auto owner = memory_scope_from_json(*scope);
                if (!owner)
                    return owner.error();
                AgentMemoryReference ref{*source, std::move(owner).value(), {}};
                if (const auto *input = entry.find("input_reference")) {
                    if (!input->as_string() || !(ref.input = EventId::parse(*input->as_string())))
                        return role_error(ErrorCode::DataLoss, "invalid retained input reference");
                }
                active->memory_items.emplace(*id, std::move(ref));
                active->context_retained.insert(*id);
            }
        }
        if (generation && generation->as_integer())
            active->context_generation = static_cast<std::uint64_t>(*generation->as_integer());
    }
    return {};
}

} // namespace mira
