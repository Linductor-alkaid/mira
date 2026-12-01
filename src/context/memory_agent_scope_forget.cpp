#include "memory_preference_support.hpp"

#include <mira/context_retrieval.hpp>

#include <limits>

namespace mira {
using namespace memory_preference;

namespace {
constexpr auto kPrepared = "mira.memory-agent.scope-forget-prepared.v1";
constexpr auto kCompleted = "mira.memory-agent.scope-forget-completed.v1";

Error denied() {
    return error(ErrorCode::PermissionDenied, "memory scope forget target is unavailable");
}

bool valid_request(const MemoryScopeForgetRequest &request, const OperationContext &operation) {
    return !request.operation.is_nil() && !request.input_source.is_nil() && operation.deadline &&
           (request.scope == MemoryScopeKind::User ||
            (request.scope == MemoryScopeKind::Session && !operation.session.is_nil()));
}

Sha256Digest request_identity(const PrincipalContext &principal, std::string_view scope_key,
                              ControlIngressId input) {
    return canonical_json_digest(JsonValue::Object{{"scope", std::string(scope_key)},
                                                   {"tenant", principal.tenant_id.to_string()},
                                                   {"user", principal.user_id.to_string()},
                                                   {"input_source", input.to_string()}});
}

MemoryScopeForgetReceipt completed_receipt(MemoryScopeErasureRequest request,
                                           const ErasureCounts &counts, bool conversation_index) {
    ErasureResult erasure;
    erasure.counts = counts;
    return {{std::move(request), std::move(erasure), true}, conversation_index};
}

JsonValue::Object counts_json(const ErasureCounts &counts) {
    return {{"records", std::to_string(counts.records_removed)},
            {"versions", std::to_string(counts.versions_removed)},
            {"fts", std::to_string(counts.fts_entries_removed)},
            {"embeddings", std::to_string(counts.embeddings_removed)},
            {"artifacts", std::to_string(counts.artifacts_erased)}};
}

std::optional<ErasureCounts> parse_counts(const JsonValue &json) {
    const auto count = [&](const char *key) -> std::optional<std::size_t> {
        const auto value = number(json, key);
        if (!value || *value > std::numeric_limits<std::size_t>::max())
            return std::nullopt;
        return static_cast<std::size_t>(*value);
    };
    const auto records = count("records");
    const auto versions = count("versions");
    const auto fts = count("fts");
    const auto embeddings = count("embeddings");
    const auto artifacts = count("artifacts");
    if (!records || !versions || !fts || !embeddings || !artifacts)
        return std::nullopt;
    return ErasureCounts{*records, *versions, *fts, *embeddings, *artifacts};
}
} // namespace

bool MemoryAgentService::State::scope_forget_owns(std::string_view scope) const {
    return std::ranges::any_of(scope_forgets,
                               [scope](const auto &entry) { return entry.second.scope == scope; });
}

Result<bool> MemoryAgentService::State::restore_scope_forget(const EventEnvelope &event) {
    if (event.payload.type != kPrepared && event.payload.type != kCompleted)
        return false;
    const auto malformed = [] {
        return error(ErrorCode::DataLoss, "memory scope forget receipt is malformed");
    };
    const auto json = parse_json(event.payload.data);
    const auto *operation = json ? field(json.value(), "operation") : nullptr;
    const auto id = operation ? OperationId::parse(*operation) : std::nullopt;
    if (!id || id->is_nil() || event.payload.classification != EventClass::Critical ||
        event.event_id != identity<EventId>(event.payload.type, MutationId{id->value}))
        return malformed();
    if (event.payload.type == kCompleted) {
        const auto found = scope_forgets.find(*id);
        const auto counts = parse_counts(json.value());
        if (found == scope_forgets.end() || found->second.completed || !counts)
            return malformed();
        found->second.completed = *counts;
        return true;
    }

    const auto *scope = field(json.value(), "scope_digest");
    const auto *fingerprint = field(json.value(), "identity");
    const auto digest = fingerprint ? digest_from_hex(*fingerprint) : std::nullopt;
    const auto *kind_name = field(json.value(), "scope_kind");
    const auto kind = kind_name ? memory_scope_kind_from(*kind_name) : std::nullopt;
    const auto *index = json.value().find("conversation_index");
    if (!scope || !digest_from_hex(*scope) || !digest || !kind ||
        (*kind != MemoryScopeKind::User && *kind != MemoryScopeKind::Session) || !index ||
        !index->is_boolean() || (*index->as_boolean() && *kind != MemoryScopeKind::Session) ||
        scope_forgets.contains(*id) || record_forgets.contains(*id) ||
        blocked_scopes.contains(*scope) || record_forget_holds.contains(*scope))
        return malformed();
    if (blocked_scopes.size() >= config.max_works * 16)
        return error(ErrorCode::ResourceExhausted, "memory erasure barrier capacity exceeded");
    blocked_scopes.insert(*scope);
    scope_forgets.emplace(
        *id,
        ScopeForget{
            *scope, *digest, *kind == MemoryScopeKind::Session, *index->as_boolean(), true, {}});
    return true;
}

Result<MemoryScopeForgetStatus>
MemoryAgentService::scope_forget_status(const PrincipalContext &principal,
                                        const MemoryScopeForgetRequest &request,
                                        const OperationContext &operation) const try {
    if (!valid_request(request, operation))
        return error(ErrorCode::InvalidArgument,
                     "memory scope forget requires an exact authorized input");

    const auto busy = [] {
        auto result = error(ErrorCode::Unavailable, "memory scope forget state is busy");
        result.retryable = true;
        return result;
    };
    auto &s = *state_;
    const std::unique_lock lifecycle(s.close_mutex, std::try_to_lock);
    if (!lifecycle.owns_lock())
        return busy();
    const std::unique_lock serialize(s.commit_mutex, std::try_to_lock);
    if (!serialize.owns_lock())
        return busy();
    {
        const std::unique_lock lock(s.mutex, std::try_to_lock);
        if (!lock.owns_lock())
            return busy();
        if (!s.initialized || s.closing)
            return error(ErrorCode::InvalidState, "memory scope forget is unavailable");
    }
    if (auto active = check_operation(operation); !active)
        return active.error();
    const auto scope = intent_scope(request.scope, principal, operation.session);
    if (!manage(principal, scope, operation.session))
        return denied();
    const auto found = s.scope_forgets.find(request.operation);
    const auto key = memory_agent_support::scope_key(scope);
    if (found == s.scope_forgets.end() || found->second.scope != key ||
        found->second.identity != request_identity(principal, key, request.input_source))
        return denied();
    const auto &entry = found->second;
    if (entry.completed)
        return MemoryScopeForgetStatus{MemoryScopeForgetState::Complete,
                                       completed_receipt({request.operation, scope},
                                                         *entry.completed,
                                                         entry.conversation_index)};
    return MemoryScopeForgetStatus{
        entry.durable ? MemoryScopeForgetState::Pending : MemoryScopeForgetState::Unconfirmed, {}};
} catch (...) {
    return error(ErrorCode::Unavailable, "memory scope forget state could not be read");
}

Result<MemoryScopeForgetReceipt>
MemoryAgentService::forget_scope(const PrincipalContext &principal,
                                 const MemoryScopeForgetRequest &request,
                                 const OperationContext &operation, bool prepared_input) try {
    if (!valid_request(request, operation))
        return error(ErrorCode::InvalidArgument,
                     "memory scope forget requires an exact authorized input");

    auto &s = *state_;
    const std::lock_guard lifecycle(s.close_mutex);
    const std::lock_guard serialize(s.commit_mutex);
    {
        const std::lock_guard lock(s.mutex);
        if (!s.initialized || s.closing)
            return error(ErrorCode::InvalidState, "memory scope forget is unavailable");
    }
    if (auto active = check_operation(operation); !active)
        return active.error();
    const auto scope = intent_scope(request.scope, principal, operation.session);
    if (!manage(principal, scope, operation.session))
        return denied();
    const auto key = memory_agent_support::scope_key(scope);
    const auto fingerprint = request_identity(principal, key, request.input_source);
    const MemoryScopeErasureRequest storage_request{request.operation, scope};
    auto found = s.scope_forgets.find(request.operation);
    if (found != s.scope_forgets.end()) {
        const auto &entry = found->second;
        if (entry.scope != key || entry.identity != fingerprint)
            return denied();
        if (entry.completed)
            return completed_receipt(storage_request, *entry.completed, entry.conversation_index);
    }
    if (!s.memory->supports_scope_erasure())
        return error(ErrorCode::UnsupportedCapability,
                     "memory backend cannot erase an exact scope");
    if (found == s.scope_forgets.end()) {
        if (!prepared_input || s.record_forgets.contains(request.operation))
            return denied();
        const auto binding = s.record_intent_binding(principal, scope, operation);
        if (!binding)
            return binding.error();
        if (binding.value().input_source != request.input_source)
            return denied();
        if (s.record_forget_holds.contains(key))
            return make_memory_error(MemoryDomainCode::ErasurePending,
                                     "scope has a pending record forget");
        if (auto active = check_operation(operation); !active)
            return active.error();
        const bool session = scope.kind == MemoryScopeKind::Session;
        found = s.scope_forgets
                    .emplace(request.operation,
                             State::ScopeForget{key,
                                                fingerprint,
                                                session,
                                                session && s.config.conversation_index,
                                                false,
                                                {}})
                    .first;
    }
    auto &entry = found->second;
    if (!entry.durable) {
        if (auto blocked = s.block_scope(scope); !blocked) {
            s.scope_forgets.erase(found);
            return blocked.error();
        }
        if (auto saved = append_forget(*s.events, s.runtime, request.operation, kPrepared,
                                       {{"scope_digest", key},
                                        {"scope_kind", memory_scope_kind_name(scope.kind)},
                                        {"identity", fingerprint.to_string()},
                                        {"conversation_index", entry.conversation_index}});
            !saved)
            return saved.error();
        entry.durable = true;
    }
    if (auto active = check_operation(operation); !active)
        return active.error();
    if (!manage(principal, scope, operation.session))
        return denied();

    auto erased = s.memory->erase_scope(storage_request);
    if (auto projections = s.erase_projections(key); !projections)
        return projections.error();
    if (auto preferences = s.erase_preference_bodies(key, true); !preferences)
        return preferences.error();
    if (entry.conversation_index) {
        if (!s.config.conversation_index)
            return error(ErrorCode::InvalidState, "scope forget requires its conversation index");
        if (auto index =
                s.config.conversation_index->erase_scope(memory_erasure_scope_digest(scope));
            !index)
            return index.error();
    }
    if (!erased)
        return erased.error();
    if (erased.value().identity.operation != request.operation ||
        erased.value().identity.scope != scope)
        return error(ErrorCode::DataLoss, "scope forget storage receipt has a different identity");
    if (erased.value().erasure.status == ErasureStatus::Complete) {
        const auto counts = erased.value().erasure.counts;
        if (auto saved = append_forget(*s.events, s.runtime, request.operation, kCompleted,
                                       counts_json(counts));
            !saved)
            return saved.error();
        entry.completed = counts;
    }
    return MemoryScopeForgetReceipt{std::move(erased).value(), entry.conversation_index};
} catch (...) {
    return error(ErrorCode::DataLoss,
                 "memory scope forget outcome is uncertain; retry the same operation");
}
} // namespace mira
