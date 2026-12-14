#include "memory_preference_support.hpp"

#include <limits>

namespace mira {
using namespace memory_preference;
namespace {
constexpr auto kPrepared = "mira.memory-agent.record-forget-prepared.v1";
constexpr auto kCompleted = "mira.memory-agent.record-forget-completed.v1";

Error denied() { return error(ErrorCode::PermissionDenied, "memory forget target is unavailable"); }

Error target_changed() {
    return make_memory_error(MemoryDomainCode::VersionConflict, "memory forget target changed");
}

bool valid_record_target(const MemoryForgetRequest &request) {
    return !request.operation.is_nil() && !request.record.is_nil() &&
           request.expected_version != 0 &&
           request.expected_version <=
               static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max()) &&
           (request.scope == MemoryScopeKind::User || request.scope == MemoryScopeKind::Session);
}

Sha256Digest record_forget_identity(const PrincipalContext &principal, std::string_view scope_key,
                                    const MemoryForgetRequest &request) {
    JsonValue::Object intent{{"user", principal.user_id.to_string()},
                             {"identity_version", std::to_string(principal.identity_version)},
                             {"scope_digest", std::string(scope_key)},
                             {"record", request.record.to_string()},
                             {"version", std::to_string(request.expected_version)}};
    if (request.input_source)
        intent.emplace_back("input_source", request.input_source->to_string());
    return canonical_json_digest(JsonValue{std::move(intent)});
}

} // namespace

bool MemoryAgentService::State::record_forget_held(const MemoryWorkBinding &binding) const {
    return !record_forget_holds.empty() &&
           std::ranges::any_of(binding.scopes, [&](const auto &scope) {
               return record_forget_holds.contains(memory_agent_support::scope_key(scope));
           });
}

Result<void> MemoryAgentService::State::clean_record_forget(const RecordForget &entry) {
    for (const auto &id : entry.preferences) {
        const auto found = preference_entries.find(id);
        if (found == preference_entries.end() ||
            memory_agent_support::scope_key(found->second.proposal.scope) != entry.scope)
            return error(ErrorCode::DataLoss, "memory forget preference reference is invalid");
        found->second.proposal.state = PreferenceProposalState::Erased;
    }
    for (const auto &id : entry.preferences)
        if (auto erased = clean_preference_body(preference_entries.at(id)); !erased)
            return erased;
    return erase_projections(entry.scope);
}

Result<bool> MemoryAgentService::State::restore_record_forget(const EventEnvelope &event) {
    if (event.payload.type != kPrepared && event.payload.type != kCompleted)
        return false;
    const auto malformed = [] {
        return error(ErrorCode::DataLoss, "memory forget control receipt is malformed");
    };
    const auto json = parse_json(event.payload.data);
    const auto *operation_text = json ? field(json.value(), "operation") : nullptr;
    const auto id = operation_text ? OperationId::parse(*operation_text) : std::nullopt;
    if (!id || id->is_nil() || event.payload.classification != EventClass::Critical ||
        event.event_id != identity<EventId>(event.payload.type, MutationId{id->value}))
        return malformed();
    if (event.payload.type == kCompleted) {
        const auto found = record_forgets.find(*id);
        const auto *changed = json.value().find("target_changed");
        if (found == record_forgets.end() || found->second.complete || !changed ||
            !changed->is_boolean() || record_forget_holds.erase(found->second.scope) != 1)
            return malformed();
        found->second.complete = true;
        found->second.target_changed = *changed->as_boolean();
        found->second.preferences.clear();
        return true;
    }
    const auto *scope = field(json.value(), "scope_digest");
    const auto *fingerprint = field(json.value(), "identity");
    const auto hash = fingerprint ? digest_from_hex(*fingerprint) : std::nullopt;
    const auto *preferences = json.value().find("preferences");
    if (!scope || !digest_from_hex(*scope) || !hash || !preferences || !preferences->is_array() ||
        preferences->as_array()->size() > config.max_preference_proposals ||
        record_forgets.contains(*id) || scope_forgets.contains(*id) ||
        record_forget_holds.contains(*scope) || scope_forget_owns(*scope))
        return malformed();
    RecordForget entry{*scope, *hash, {}, true};
    for (const auto &value : *preferences->as_array()) {
        const auto proposal =
            value.is_string() ? MutationId::parse(*value.as_string()) : std::nullopt;
        if (!proposal || proposal->is_nil())
            return malformed();
        entry.preferences.push_back(*proposal);
    }
    record_forget_holds.emplace(entry.scope, *id);
    if (auto cleaned = clean_record_forget(entry); !cleaned)
        return cleaned.error();
    record_forgets.emplace(*id, std::move(entry));
    return true;
}

Result<MemoryWorkBinding>
MemoryAgentService::State::record_intent_binding(const PrincipalContext &principal,
                                                 const MemoryScope &scope,
                                                 const OperationContext &operation) const {
    const auto key = memory_agent_support::scope_key(scope);
    MemoryWorkBinding binding;
    {
        const std::lock_guard lock(mutex);
        const auto found = works.find(operation.task);
        if (!initialized || closing || found == works.end() || !found->second.active ||
            found->second.revoked || found->second.input_pending ||
            !memory_agent_support::same_owner(operation, found->second.binding.work) ||
            !owner(found->second.binding.principal, principal) ||
            std::ranges::find(found->second.binding.scopes, scope) ==
                found->second.binding.scopes.end() ||
            blocked_scopes.contains(key))
            return error(ErrorCode::PermissionDenied, "memory intent target is unavailable");
        binding = found->second.binding;
    }
    if (!manage(principal, scope, operation.session) ||
        !memory_agent_support::request_current(binding))
        return error(ErrorCode::PermissionDenied, "memory intent target is unavailable");
    return binding;
}

Result<std::optional<MemoryIntentTarget>> MemoryAgentService::State::find_intent_target(
    const PrincipalContext &principal, const MemoryWorkBinding &binding, const MemoryScope &scope,
    MemoryKind kind, std::string_view claim_key, const OperationContext &operation,
    std::string_view expected_value) const {
    if (record_forget_holds.contains(memory_agent_support::scope_key(scope)))
        return make_memory_error(MemoryDomainCode::ErasurePending,
                                 "memory scope is awaiting record forget");

    const auto match = memory->find_current_claim(scope, kind, claim_key, *operation.deadline);
    if (auto active = check_operation(operation); !active)
        return active.error();
    if (!manage(principal, scope, operation.session) ||
        !memory_agent_support::request_current(binding))
        return error(ErrorCode::PermissionDenied, "memory intent target is unavailable");
    if (!match)
        return match.error();
    if (!match.value())
        return std::optional<MemoryIntentTarget>{};
    const auto &record = *match.value();
    const auto claim = memory_claim_key(record);
    if (record.scope != scope || record.kind != kind || record.id.is_nil() || record.version == 0 ||
        record.status != MemoryStatus::Active || claim.key != claim_key)
        return error(ErrorCode::DataLoss, "memory backend returned an invalid intent target");
    if (!expected_value.empty() && claim.value != memory_normalize_claim_key(expected_value))
        return make_memory_error(MemoryDomainCode::VersionConflict,
                                 "reported previous preference does not match the current value");
    return std::optional{MemoryIntentTarget{record.id, record.version}};
}

Result<std::optional<MemoryIntentTarget>>
MemoryAgentService::resolve_memory_target(const PrincipalContext &principal,
                                          const MemoryTargetSelector &selector,
                                          const OperationContext &operation) const try {
    if ((selector.scope != MemoryScopeKind::User && selector.scope != MemoryScopeKind::Session) ||
        memory_kind_policy(selector.kind).kind != selector.kind || !operation.deadline ||
        selector.claim_key.size() > 4096 || selector.claim_key.find('\0') != std::string::npos)
        return error(ErrorCode::InvalidArgument, "memory target requires a scope, kind and key");
    const auto claim_key = memory_normalize_claim_key(selector.claim_key);
    if (claim_key.empty())
        return error(ErrorCode::InvalidArgument, "memory target claim key is empty");
    auto &s = *state_;
    const std::lock_guard lifecycle(s.close_mutex);
    const std::lock_guard serialize(s.commit_mutex);
    if (auto active = check_operation(operation); !active)
        return active.error();
    const auto scope = intent_scope(selector.scope, principal, operation.session);
    const auto binding = s.record_intent_binding(principal, scope, operation);
    if (!binding)
        return binding.error();
    return s.find_intent_target(principal, binding.value(), scope, selector.kind, claim_key,
                                operation);
} catch (...) {
    return error(ErrorCode::Unavailable, "memory target lookup failed");
}

Result<PreferenceImportanceReceipt>
MemoryAgentService::confirm_preference_importance(const PrincipalContext &principal,
                                                  const PreferenceImportanceIntent &request,
                                                  const OperationContext &operation) try {
    if (!operation.deadline || request.input_source.is_nil() || request.record.is_nil() ||
        request.version == 0 || !(request.value >= 0.0 && request.value <= 1.0))
        return error(ErrorCode::InvalidArgument,
                     "preference importance requires an exact input and target");
    auto &s = *state_;
    const std::lock_guard lifecycle(s.close_mutex);
    const std::lock_guard serialize(s.commit_mutex);
    if (auto active = check_operation(operation); !active)
        return active.error();
    const auto scope = memory_user_scope(principal);
    const auto binding = s.record_intent_binding(principal, scope, operation);
    if (!binding)
        return binding.error();
    if (binding.value().input_source != request.input_source)
        return error(ErrorCode::PermissionDenied, "preference importance input was replaced");
    if (s.record_forget_holds.contains(memory_agent_support::scope_key(scope)))
        return make_memory_error(MemoryDomainCode::ErasurePending,
                                 "memory scope is awaiting record forget");
    const auto current = [&] {
        return manage(principal, scope) && memory_agent_support::request_current(binding.value());
    };
    return s.memory->record_preference_importance(
        {scope, request.record, request.version, request.value, request.input_source}, operation,
        current);
} catch (...) {
    return error(ErrorCode::Unavailable, "preference importance confirmation failed");
}

const MemoryWorkBinding *MemoryAgentService::State::authorized_value_work(
    const PrincipalContext &principal, const OperationContext &operation,
    const std::function<bool()> &principal_current) const {
    const auto found = works.find(operation.task);
    if (!initialized || closing || found == works.end() || !found->second.active ||
        found->second.revoked || found->second.input_pending ||
        !memory_agent_support::same_owner(operation, found->second.binding.work) ||
        !owner(found->second.binding.principal, principal) || !principal_current() ||
        !memory_agent_support::request_current(found->second.binding))
        return nullptr;
    return &found->second.binding;
}

Result<MemoryUseWriteResult> MemoryAgentService::record_admitted_memory_use(
    const PrincipalContext &principal, const MemoryUseReceipt &receipt,
    const OperationContext &operation, const std::function<bool()> &principal_current) try {
    if (!operation.deadline || receipt.task != operation.task || receipt.session.is_nil() ||
        receipt.session != operation.session || receipt.task_epoch != operation.task_epoch ||
        receipt.records.empty() || receipt.records.size() > 64)
        return error(ErrorCode::InvalidArgument, "memory use requires its original work");
    if (auto active = check_operation(operation); !active)
        return active.error();

    auto &s = *state_;
    const std::lock_guard lifecycle(s.close_mutex);
    const std::lock_guard serialize(s.commit_mutex);
    {
        const std::lock_guard lock(s.mutex);
        const auto *binding = s.authorized_value_work(principal, operation, principal_current);
        if (!binding)
            return error(ErrorCode::PermissionDenied, "memory usage authorization is unavailable");
        for (const auto &ref : receipt.records) {
            const auto scope = std::ranges::find_if(binding->scopes, [&](const auto &candidate) {
                return memory_erasure_scope_digest(candidate) == ref.scope_digest;
            });
            if (scope == binding->scopes.end() ||
                s.blocked_scopes.contains(memory_agent_support::scope_key(*scope)))
                return error(ErrorCode::PermissionDenied,
                             "memory usage authorization is unavailable");
            if (s.record_forget_holds.contains(memory_agent_support::scope_key(*scope)))
                return make_memory_error(MemoryDomainCode::ErasurePending,
                                         "memory usage scope is awaiting record forget");
        }
    }
    return s.memory->record_memory_use(receipt, operation, [&] {
        const std::lock_guard lock(s.mutex);
        return s.authorized_value_work(principal, operation, principal_current) != nullptr;
    });
} catch (...) {
    return error(ErrorCode::Unavailable, "memory usage recording failed");
}

Result<std::optional<MemoryValueSignals>>
MemoryAgentService::read_memory_value(const PrincipalContext &principal, const MemoryScope &scope,
                                      MemoryId record, std::uint64_t version,
                                      const OperationContext &operation,
                                      const std::function<bool()> &principal_current) const try {
    if (!operation.deadline || operation.task.is_nil() || operation.session.is_nil())
        return error(ErrorCode::InvalidArgument, "memory value reading requires current work");
    if (auto active = check_operation(operation); !active)
        return active.error();

    auto &s = *state_;
    const std::lock_guard lifecycle(s.close_mutex);
    const std::lock_guard serialize(s.commit_mutex);
    const auto key = memory_agent_support::scope_key(scope);
    {
        const std::lock_guard lock(s.mutex);
        const auto *binding = s.authorized_value_work(principal, operation, principal_current);
        if (!binding || std::ranges::find(binding->scopes, scope) == binding->scopes.end() ||
            s.blocked_scopes.contains(key))
            return error(ErrorCode::PermissionDenied, "memory value authorization is unavailable");
        if (s.record_forget_holds.contains(key))
            return make_memory_error(MemoryDomainCode::ErasurePending,
                                     "memory value scope is awaiting record forget");
    }
    return s.memory->memory_value(scope, record, version, operation, [&] {
        const std::lock_guard lock(s.mutex);
        return s.authorized_value_work(principal, operation, principal_current) != nullptr;
    });
} catch (...) {
    return error(ErrorCode::Unavailable, "memory value reading failed");
}

Result<MemoryRecordForgetState>
MemoryAgentService::record_forget_status(const PrincipalContext &principal,
                                         const MemoryForgetRequest &request,
                                         const OperationContext &operation) const try {
    if (!valid_record_target(request) || !operation.deadline ||
        (request.scope == MemoryScopeKind::Session && operation.session.is_nil()))
        return error(ErrorCode::InvalidArgument,
                     "memory forget status requires an operation, exact target and deadline");

    const auto busy = [] {
        auto result = error(ErrorCode::Unavailable, "memory record forget state is busy");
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
            return error(ErrorCode::InvalidState, "memory forget owner is unavailable");
    }
    if (auto active = check_operation(operation); !active)
        return active.error();
    const auto scope = intent_scope(request.scope, principal, operation.session);
    if (!manage(principal, scope, operation.session))
        return denied();
    const auto found = s.record_forgets.find(request.operation);
    const auto key = memory_agent_support::scope_key(scope);
    if (found == s.record_forgets.end() || found->second.scope != key ||
        found->second.identity != record_forget_identity(principal, key, request))
        return denied();
    const auto &entry = found->second;
    if (entry.complete)
        return entry.target_changed ? MemoryRecordForgetState::TargetChanged
                                    : MemoryRecordForgetState::Complete;
    return entry.durable ? MemoryRecordForgetState::Pending : MemoryRecordForgetState::Unconfirmed;
} catch (...) {
    return error(ErrorCode::Unavailable, "memory record forget state could not be read");
}

Result<MemoryRecordErasureReceipt>
MemoryAgentService::forget_record(const PrincipalContext &principal,
                                  const MemoryForgetRequest &request,
                                  const OperationContext &operation) try {
    auto &s = *state_;
    const std::lock_guard lifecycle(s.close_mutex);
    const std::lock_guard serialize(s.commit_mutex);
    if (!valid_record_target(request))
        return error(ErrorCode::InvalidArgument,
                     "memory forget requires a scope, record and version");
    if (!operation.deadline)
        return error(ErrorCode::InvalidArgument, "memory forget requires a deadline");
    {
        const std::lock_guard lock(s.mutex);
        if (!s.initialized || s.closing)
            return error(ErrorCode::InvalidState, "memory forget owner is unavailable");
    }
    if (auto active = check_operation(operation); !active)
        return active.error();
    const auto scope = intent_scope(request.scope, principal, operation.session);
    if ((request.scope == MemoryScopeKind::Session && operation.session.is_nil()) ||
        !manage(principal, scope, operation.session))
        return denied();
    const auto key = memory_agent_support::scope_key(scope);
    if (s.scope_forgets.contains(request.operation))
        return denied();
    const auto fingerprint = record_forget_identity(principal, key, request);
    auto found = s.record_forgets.find(request.operation);
    std::optional<MemoryWorkBinding> initiating_binding;
    if (found != s.record_forgets.end()) {
        if (found->second.identity != fingerprint || found->second.scope != key)
            return denied();
    } else {
        if (request.input_source)
            return denied();
        auto binding = s.record_intent_binding(principal, scope, operation);
        if (!binding)
            return binding.error();
        initiating_binding = std::move(binding).value();
    }
    const auto current = [&] {
        return manage(principal, scope, operation.session) &&
               (!initiating_binding || memory_agent_support::request_current(*initiating_binding));
    };
    if (!s.memory->supports_record_erasure())
        return error(ErrorCode::UnsupportedCapability,
                     "memory backend cannot erase an exact record");
    if (scope.kind == MemoryScopeKind::User && s.preference_fence)
        return *s.preference_fence;

    const MemoryRecordErasureRequest storage_request{request.operation, scope, request.record,
                                                     request.expected_version};
    if (found != s.record_forgets.end()) {
        if (found->second.target_changed)
            return target_changed();
        if (found->second.complete)
            return s.memory->erase_record(storage_request);
    } else {
        if (s.record_forget_holds.contains(key))
            return make_memory_error(MemoryDomainCode::ErasurePending,
                                     "memory scope is awaiting an earlier forget");
        const auto record = s.memory->get(request.record, scope);
        if (!record)
            return record.error();
        if (!record.value() || record.value()->scope != scope ||
            record.value()->id != request.record)
            return denied();
        if (record.value()->version != request.expected_version)
            return target_changed();

        State::RecordForget entry{key, fingerprint, {}};
        for (const auto &[id, candidate] : s.preference_entries) {
            if (candidate.proposal.scope != scope)
                continue;
            if (auto active = check_operation(operation); !active)
                return active.error();
            if (closed(candidate.proposal.state)) {
                if (auto cleaned = s.clean_preference_body(candidate); !cleaned)
                    return cleaned.error();
                continue;
            }
            const auto proposal = s.read_preference(candidate, true);
            if (!proposal)
                return proposal.error();
            const auto &value = proposal.value();
            if ((value.previous && value.previous->id == request.record) ||
                (value.mutation && value.mutation->proposed.id == request.record) ||
                (value.applied && value.applied->record == request.record))
                entry.preferences.push_back(id);
        }
        if (auto active = check_operation(operation); !active)
            return active.error();
        if (!current())
            return denied();
        found = s.record_forgets.emplace(request.operation, std::move(entry)).first;
        const std::lock_guard lock(s.mutex);
        s.record_forget_holds.emplace(key, request.operation);
        for (auto &[id, work] : s.works) {
            (void)id;
            if (std::ranges::find(work.binding.scopes, scope) != work.binding.scopes.end())
                s.invalidate(work);
        }
    }

    auto &entry = found->second;
    if (!entry.durable) {
        JsonValue::Array preferences;
        for (const auto &id : entry.preferences)
            preferences.emplace_back(id.to_string());
        if (auto saved = append_forget(*s.events, s.runtime, request.operation, kPrepared,
                                       {{"scope_digest", key},
                                        {"identity", fingerprint.to_string()},
                                        {"preferences", std::move(preferences)}});
            !saved)
            return saved.error();
        entry.durable = true;
    }
    if (auto active = check_operation(operation); !active)
        return active.error();
    if (!current())
        return denied();
    if (auto cleaned = s.clean_record_forget(entry); !cleaned)
        return cleaned.error();
    if (auto active = check_operation(operation); !active)
        return active.error();
    if (!current())
        return denied();
    auto erased = s.memory->erase_record(storage_request);
    const bool changed =
        !erased && erased.error().domain == "mira.memory" &&
        (erased.error().domain_code == static_cast<int>(MemoryDomainCode::VersionConflict) ||
         erased.error().domain_code == static_cast<int>(MemoryDomainCode::ScopeDenied));
    if ((!erased && !changed) ||
        (erased && erased.value().erasure.status == ErasureStatus::Pending))
        return erased;
    if (auto saved = append_forget(*s.events, s.runtime, request.operation, kCompleted,
                                   {{"target_changed", changed}});
        !saved)
        return saved.error();
    entry.complete = true;
    entry.target_changed = changed;
    entry.preferences.clear();
    const std::lock_guard lock(s.mutex);
    s.record_forget_holds.erase(key);
    if (changed)
        return target_changed();
    return erased;
} catch (...) {
    return error(ErrorCode::DataLoss,
                 "memory forget outcome is uncertain; retry the same operation");
}
} // namespace mira
