#include "context_text.hpp"
#include "memory_preference_support.hpp"

#include <mira/text_segmentation.hpp>

namespace mira {
using namespace memory_preference;
namespace {
MutationId preference_input_id(ControlIngressId source) {
    return identity<MutationId>("mira.interaction.memory-input.v1/", MutationId{source.value});
}

Result<std::optional<MemoryRecord>> current_claim(IMemory &memory, const MemoryScope &scope,
                                                  const std::string &statement,
                                                  const OperationContext &operation) {
    const auto key = memory_claim_key(statement).key;
    const auto validated = [&](const MemoryRecord &record) -> Result<std::optional<MemoryRecord>> {
        if (record.scope != scope || record.kind != MemoryKind::Preference ||
            record.status != MemoryStatus::Active || memory_claim_key(record).key != key)
            return error(ErrorCode::PermissionDenied,
                         "memory backend returned a foreign preference");
        return std::optional<MemoryRecord>{record};
    };
    auto exact = memory.find_current_claim(scope, MemoryKind::Preference, key, *operation.deadline);
    if (exact) {
        if (!exact.value())
            return exact;
        return validated(*exact.value());
    }
    if (exact.error().code != ErrorCode::UnsupportedCapability)
        return exact.error();

    MemoryQuery query;
    query.scopes = {scope};
    query.kinds = std::vector<MemoryKind>{MemoryKind::Preference};
    query.claim_key = key;
    query.max_results = 2;
    const auto found = memory.query(query);
    if (!found)
        return found.error();
    if (found.value().records.size() > 1)
        return make_memory_error(MemoryDomainCode::VersionConflict,
                                 "preference claim is ambiguous");
    if (found.value().records.empty())
        return std::optional<MemoryRecord>{};
    return validated(found.value().records.front());
}
JsonValue::Object decision_json(const PreferenceProposal &proposal) {
    return JsonValue::Object{{"id", proposal.id.to_string()},
                             {"digest", proposal.digest.to_string()}};
}
Result<void> precondition(IMemory &memory, const PreferenceProposal &proposal,
                          const OperationContext &operation) {
    auto current = current_claim(memory, proposal.scope, proposal.statement, operation);
    if (!current)
        return current.error();
    const auto &mutation = *proposal.mutation;
    if ((!mutation.target && current.value()) ||
        (mutation.target && (!current.value() || current.value()->id != *mutation.target ||
                             current.value()->version != *mutation.expected_version)))
        return make_memory_error(MemoryDomainCode::VersionConflict,
                                 "preference changed since its proposal; review a new proposal");
    return {};
}
} // namespace

Result<PreferenceIntentRequest> MemoryAgentService::prepare_preference_intent(
    const PrincipalContext &principal, PreferenceIntent intent, std::string statement,
    ControlIngressId source, const OperationContext &operation,
    const std::vector<ControlIngressId> &reference_sources, std::string_view reference_phrase,
    std::string_view reported_previous_value) const {
    auto &s = *state_;
    const std::lock_guard lifecycle(s.close_mutex);
    const std::lock_guard serialize(s.commit_mutex);
    if (auto active = check_operation(operation); !active)
        return active.error();
    const auto scope = memory_user_scope(principal);
    const auto binding = s.record_intent_binding(principal, scope, operation);
    if (!binding)
        return binding.error();
    if (binding.value().input_source != source)
        return error(ErrorCode::InvalidState, "memory intent input was replaced");

    const auto phrase_units = segment_lexically(reference_phrase, LexicalUnits::IndexUnits);
    if (!reference_phrase.empty()) {
        if (phrase_units.empty())
            return error(ErrorCode::InvalidArgument, "preference phrase needs a lexical unit");
        if (reference_sources.empty())
            return error(ErrorCode::NotFound, "referenced preference evidence is unavailable");
    }
    std::optional<MemoryIntentTarget> referenced;
    if (!reference_sources.empty()) {
        if (auto ready = s.preference_available(operation); !ready)
            return ready.error();
        if (s.record_forget_holds.contains(memory_agent_support::scope_key(scope)))
            return make_memory_error(MemoryDomainCode::ErasurePending,
                                     "memory scope is awaiting record forget");
        std::string claim_key;
        for (const auto reference : reference_sources) {
            if (auto active = check_operation(operation); !active)
                return active.error();
            if (!manage(principal, scope) ||
                !memory_agent_support::request_current(binding.value()))
                return error(ErrorCode::PermissionDenied, "memory intent target is unavailable");
            const auto entry = s.preference_entries.find(preference_input_id(reference));
            if (entry == s.preference_entries.end() || !owner(entry->second.owner, principal) ||
                entry->second.proposal.scope != scope ||
                entry->second.proposal.state != PreferenceProposalState::Applied ||
                !entry->second.proposal.applied)
                continue;
            const auto proof = s.read_preference(entry->second, false, reference);
            if (!proof) {
                if (!phrase_units.empty() && proof.error().code == ErrorCode::NotFound)
                    continue;
                return proof.error();
            }
            if (auto active = check_operation(operation); !active)
                return active.error();
            if (!manage(principal, scope) ||
                !memory_agent_support::request_current(binding.value()))
                return error(ErrorCode::PermissionDenied, "memory intent target is unavailable");
            if (proof.value().statement.empty())
                continue;
            auto claim = memory_claim_key(proof.value().statement);
            if (!phrase_units.empty()) {
                const auto value_units = segment_lexically(claim.value, LexicalUnits::IndexUnits);
                const auto match = std::ranges::search(value_units, phrase_units, {},
                                                       &LexicalUnit::text, &LexicalUnit::text);
                if (match.empty())
                    continue;
            }
            if (referenced)
                return make_memory_error(MemoryDomainCode::VersionConflict,
                                         "preference phrase matches multiple sources");
            const auto &applied = *proof.value().applied;
            referenced = MemoryIntentTarget{applied.record, applied.new_version};
            claim_key = std::move(claim.key);
        }
        if (!referenced)
            return error(ErrorCode::NotFound, "referenced preference evidence is unavailable");
        statement = claim_key + '=' + statement;
        if (statement.size() > 4096)
            return error(ErrorCode::InvalidArgument, "referenced preference exceeds its bound");
    }

    const auto id = preference_input_id(source);
    std::optional<State::PreparedPreference> prepared;
    {
        const std::lock_guard lock(s.mutex);
        if (s.closing)
            return error(ErrorCode::InvalidState, "memory agent is closing");
        const auto *work = s.find_work(operation.task);
        if (work == nullptr)
            return error(ErrorCode::InvalidState, "memory work is not bound");
        prepared = work->prepared_preference;
    }
    const auto digest = digest_string(statement);
    const auto previous_digest = digest_string(reported_previous_value);
    if (prepared && (!prepared->matches(id, intent, digest) ||
                     prepared->previous_value_digest != previous_digest))
        return error(ErrorCode::PermissionDenied, "memory intent differs from prepared evidence");

    if (!prepared) {
        prepared = State::PreparedPreference{id, intent, digest, previous_digest, {}};
        if (intent == PreferenceIntent::Correct) {
            const auto key = memory_claim_key(statement).key;
            const auto target =
                s.find_intent_target(principal, binding.value(), scope, MemoryKind::Preference, key,
                                     operation, reported_previous_value);
            if (!target)
                return target.error();
            if (referenced && (!target.value() || target.value()->record != referenced->record ||
                               target.value()->version != referenced->version))
                return make_memory_error(MemoryDomainCode::VersionConflict,
                                         "referenced preference version is no longer current");
            if (!target.value())
                return error(ErrorCode::NotFound, "no current preference matches the memory input");
            prepared->target = target.value();
        }
        const std::lock_guard lock(s.mutex);
        if (s.closing)
            return error(ErrorCode::InvalidState, "memory agent is closing");
        auto *work = s.find_work(operation.task);
        if (work == nullptr)
            return error(ErrorCode::InvalidState, "memory work is not bound");
        work->prepared_preference = prepared;
    }
    PreferenceProposalRequest request{id, std::move(statement), {}, {}};
    if (prepared->target) {
        request.target = prepared->target->record;
        request.expected_version = prepared->target->version;
    }
    return PreferenceIntentRequest{intent, std::move(request), source};
}

Result<PreferenceProposal>
MemoryAgentService::State::propose_preference(PreferenceProposalRequest request,
                                              const OperationContext &context,
                                              std::optional<PreferenceIntentAuthority> intent) {
    const std::lock_guard lifecycle(close_mutex);
    const std::lock_guard serialize(commit_mutex);
    if (auto ready = preference_available(context); !ready)
        return ready.error();
    if (request.id.is_nil() || request.statement.empty() || request.statement.size() > 4096 ||
        !memory_claim_key(request.statement).keyed ||
        request.target.has_value() != request.expected_version.has_value())
        return error(ErrorCode::InvalidArgument, "preference requires an id and bounded key=value");
    if (intent) {
        switch (intent->intent) {
        case PreferenceIntent::Remember:
            if (request.target)
                return error(ErrorCode::InvalidArgument,
                             "remember cannot carry a correction target");
            break;
        case PreferenceIntent::Correct:
            if (!request.target || request.target->is_nil() || *request.expected_version == 0)
                return error(ErrorCode::InvalidArgument,
                             "correction requires a record and version");
            break;
        default:
            return error(ErrorCode::InvalidArgument, "unknown preference intent");
        }
    }
    MemoryWorkBinding binding;
    std::optional<PreparedPreference> prepared;
    {
        const std::lock_guard lock(mutex);
        const auto *work = find_work(context.task);
        if (work == nullptr || !work->active || work->revoked || work->input_pending ||
            !memory_agent_support::same_owner(context, work->binding.work) ||
            !memory_agent_support::request_current(work->binding))
            return error(ErrorCode::PermissionDenied,
                         "preference caller is not an active bound work");
        binding = work->binding;
        prepared = work->prepared_preference;
    }
    const auto scope = memory_user_scope(binding.principal);
    if (binding.principal.identity_version == 0 ||
        std::find(binding.scopes.begin(), binding.scopes.end(), scope) == binding.scopes.end() ||
        blocked_scopes.contains(memory_agent_support::scope_key(scope)))
        return error(ErrorCode::PermissionDenied, "preference user scope is not authorized");
    if (record_forget_holds.contains(memory_agent_support::scope_key(scope)))
        return make_memory_error(MemoryDomainCode::ErasurePending,
                                 "preference scope has a pending record forget");
    const auto authorized = [&] {
        return !intent ||
               (owner(binding.principal, intent->principal) && manage(intent->principal, scope));
    };
    if (!authorized())
        return error(ErrorCode::PermissionDenied, "preference intent is unavailable");
    const auto receipt = [&](const PreferenceEntry &entry) -> Result<PreferenceProposal> {
        auto result = read_preference(entry);
        if (intent && (!authorized() || !memory_agent_support::request_current(binding)))
            return error(ErrorCode::PermissionDenied, "preference intent is unavailable");
        return result;
    };
    JsonValue::Object fingerprint{
        {"tenant", binding.principal.tenant_id.to_string()},
        {"user", binding.principal.user_id.to_string()},
        {"identity_version", std::to_string(binding.principal.identity_version)},
        {"task", context.task.to_string()},
        {"epoch", std::to_string(context.task_epoch)},
        {"statement", request.statement}};
    if (request.target) {
        fingerprint.emplace_back("target", request.target->to_string());
        fingerprint.emplace_back("version", std::to_string(*request.expected_version));
    }
    if (intent)
        fingerprint.emplace_back(
            "intent", intent->intent == PreferenceIntent::Remember ? "remember" : "correct");
    if (intent && intent->input_source)
        fingerprint.emplace_back("input_source", intent->input_source->to_string());
    const auto request_digest = canonical_json_digest(JsonValue{std::move(fingerprint)});
    if (const auto existing = preference_entries.find(request.id);
        existing != preference_entries.end()) {
        if (!owner(existing->second.owner, binding.principal) ||
            existing->second.request_digest != request_digest)
            return error(ErrorCode::PermissionDenied, "preference request id is unavailable");
        return receipt(existing->second);
    }
    if (intent && intent->input_source) {
        if (intent->input_source != binding.input_source)
            return error(ErrorCode::InvalidState, "memory intent input was replaced");
        if (!prepared ||
            !prepared->matches(request.id, intent->intent, digest_string(request.statement)) ||
            prepared->target.has_value() != request.target.has_value() ||
            (prepared->target && (prepared->target->record != request.target ||
                                  prepared->target->version != request.expected_version)))
            return error(ErrorCode::PermissionDenied,
                         "memory intent differs from prepared evidence");
    }
    if (preference_entries.size() >= config.max_preference_proposals)
        return error(ErrorCode::ResourceExhausted, "preference receipt capacity exceeded");
    auto previous = current_claim(*memory, scope, request.statement, context);
    if (!previous)
        return previous.error();
    if (request.target && (!previous.value() || previous.value()->id != *request.target ||
                           previous.value()->version != *request.expected_version))
        return make_memory_error(MemoryDomainCode::VersionConflict,
                                 "preference target is not current");
    if (intent && intent->intent == PreferenceIntent::Remember && previous.value() &&
        memory_claim_key(*previous.value()).value != memory_claim_key(request.statement).value)
        return make_memory_error(MemoryDomainCode::VersionConflict,
                                 "existing preference requires an explicit correction");
    const auto source = identity<EventId>("mira.preference.source.v1/", request.id);
    MemoryCandidate candidate;
    candidate.proposed.id = identity<MemoryId>("mira.preference.record.v1/", request.id);
    candidate.proposed.scope = scope;
    candidate.proposed.kind = MemoryKind::Preference;
    candidate.proposed.statement = request.statement;
    candidate.proposed.sensitivity = Sensitivity::Sensitive;
    candidate.proposed.verification = MemoryVerification::Unverified;
    candidate.proposed.confidence = 0.5F;
    candidate.proposed.validity.valid_from =
        std::chrono::time_point_cast<std::chrono::system_clock::duration>(Timestamp::now().wall);
    candidate.proposed.recorded_at = candidate.proposed.validity.valid_from;
    candidate.proposed.provenance = {source};
    candidate.evidence = {source};
    candidate.model_assisted = true;
    candidate.reason =
        previous.value() ? MutationReasonCode::HumanCorrection : MutationReasonCode::Consolidation;
    auto policy = config.consolidation;
    policy.allow_model_import_exemption = false;
    policy.require_explicit_approval = true;
    if (intent)
        policy.allow_duplicate_evidence_updates = false;
    auto report = MemoryConsolidator{policy}.consolidate_candidates(*memory, {candidate}, scope,
                                                                    Timestamp::now());
    if (!report)
        return report.error();
    // DEC-115: a same-claim re-proposal whose fresh source event merely
    // accumulated on the incumbent is still "no change" — the claim itself
    // did not move.
    const bool no_change = report.value().entries.size() == 1 &&
                           (report.value().entries.front().reason_code == "duplicate-noop" ||
                            report.value().entries.front().reason_code == "evidence-appended");
    if (!no_change && report.value().pending_approval.size() != 1)
        return error(ErrorCode::SafetyRejected,
                     "preference candidate was rejected by consolidation");
    if (intent && !no_change) {
        const auto &mutation = report.value().pending_approval.front();
        if (mutation.target != request.target ||
            mutation.expected_version != request.expected_version)
            return make_memory_error(MemoryDomainCode::VersionConflict,
                                     "preference target changed during review preparation");
    }
    JsonValue::Object body{{"schema", "mira.memory-agent.preference.v1"},
                           {"id", request.id.to_string()},
                           {"statement", request.statement}};
    if (intent && intent->input_source)
        body.emplace_back("input_source_digest",
                          preference_source_digest(*intent->input_source).to_string());
    if (previous.value())
        body.emplace_back("previous", memory_record_to_json(*previous.value()));
    if (!no_change)
        body.emplace_back("mutation",
                          memory_mutation_to_json(report.value().pending_approval.front()));
    const auto bytes = to_json_string(JsonValue{std::move(body)});
    if (bytes.size() > config.max_source_bytes)
        return error(ErrorCode::ResourceExhausted, "preference artifact exceeds capacity");
    if (auto ready = preference_available(context); !ready)
        return ready.error();
    ArtifactWriteSpec spec;
    spec.media_type = "application/json";
    spec.encoding = ArtifactEncoding::Utf8;
    spec.sensitivity = Sensitivity::Sensitive;
    spec.content_schema = {1, 0};
    spec.max_bytes = config.max_source_bytes;
    auto writer = config.artifacts->begin(spec);
    if (!writer)
        return writer.error();
    if (auto wrote = writer.value().write(bytes.data(), bytes.size()); !wrote)
        return wrote.error();
    auto artifact = config.artifacts->commit(writer.value());
    if (!artifact) {
        preference_fence =
            error(ErrorCode::DataLoss, "preference artifact commit is uncertain; reopen required");
        return *preference_fence;
    }
    const auto abandon = [&](Error reason) -> Result<PreferenceProposal> {
        auto erased = config.artifacts->erase({artifact.value().id, "interrupted-preference"});
        if (erased && erased.value().payload_erased)
            return reason;
        preference_fence = error(ErrorCode::DataLoss, "unregistered preference cleanup is pending");
        return *preference_fence;
    };
    if (auto ready = preference_available(context); !ready) {
        return abandon(ready.error());
    }
    if (!memory_agent_support::request_current(binding)) {
        return abandon(error(ErrorCode::InvalidState, "preference work frame changed"));
    }
    if (!authorized())
        return abandon(error(ErrorCode::PermissionDenied, "preference intent grant expired"));
    PreferenceEntry entry;
    entry.owner.tenant_id = binding.principal.tenant_id;
    entry.owner.user_id = binding.principal.user_id;
    entry.owner.identity_version = binding.principal.identity_version;
    entry.request_digest = request_digest;
    entry.artifact = artifact.value();
    entry.proposal.id = request.id;
    entry.proposal.scope = scope;
    entry.proposal.digest = artifact.value().digest;
    entry.proposal.expires_at = Timestamp::now().wall + config.preference_proposal_ttl;
    if (previous.value()) {
        for (const auto until :
             {previous.value()->expires_at, previous.value()->validity.valid_until})
            if (until)
                entry.proposal.expires_at =
                    std::min(entry.proposal.expires_at,
                             std::chrono::time_point_cast<std::chrono::nanoseconds>(*until));
    }
    entry.proposal.state =
        no_change ? PreferenceProposalState::NoChange : PreferenceProposalState::Pending;
    auto &stored = preference_entries.emplace(request.id, std::move(entry)).first->second;
    auto registered = append_preference(
        "mira.memory-agent.preference-proposed.v1",
        JsonValue::Object{{"id", request.id.to_string()},
                          {"tenant", binding.principal.tenant_id.to_string()},
                          {"user", binding.principal.user_id.to_string()},
                          {"identity_version", std::to_string(binding.principal.identity_version)},
                          {"request_digest", request_digest.to_string()},
                          {"artifact_id", stored.artifact.id.to_string()},
                          {"digest", stored.proposal.digest.to_string()},
                          {"bytes", std::to_string(stored.artifact.byte_size)},
                          {"expires_at", wall_nanos(stored.proposal.expires_at)},
                          {"no_change", no_change}},
        source);
    if (!registered)
        return registered.error(); // Keep body if its registration may be durable.
    return receipt(stored);
}

Result<PreferenceProposal>
MemoryAgentService::State::decide_preference(const PrincipalContext &principal, MutationId id,
                                             Sha256Digest digest, ConfirmationDecision decision,
                                             const OperationContext &context) {
    const std::lock_guard lifecycle(close_mutex);
    const std::lock_guard serialize(commit_mutex);
    if (auto ready = preference_available(context); !ready)
        return ready.error();
    const auto found = preference_entries.find(id);
    if (found == preference_entries.end() || !owner(found->second.owner, principal) ||
        !manage(principal, found->second.proposal.scope))
        return error(ErrorCode::PermissionDenied, "preference proposal is unavailable");
    auto &entry = found->second;
    const auto scope_key = memory_agent_support::scope_key(entry.proposal.scope);
    if (scope_forget_owns(scope_key) && !closed(entry.proposal.state))
        return make_memory_error(MemoryDomainCode::ErasurePending,
                                 "preference scope is awaiting scope forget");
    if (record_forget_holds.contains(scope_key))
        return make_memory_error(MemoryDomainCode::ErasurePending,
                                 "preference scope has a pending record forget");
    if (digest != entry.proposal.digest)
        return error(ErrorCode::InvalidArgument, "preference approval digest does not match");
    if (closed(entry.proposal.state))
        return error(ErrorCode::InvalidState, "preference proposal is closed");
    if (decision != ConfirmationDecision::Approve && decision != ConfirmationDecision::Reject)
        return error(ErrorCode::InvalidArgument, "unknown preference decision");
    if (entry.proposal.state == PreferenceProposalState::Applied ||
        entry.proposal.state == PreferenceProposalState::NoChange) {
        if (decision == ConfirmationDecision::Reject)
            return error(ErrorCode::InvalidState, "completed preference cannot be rejected");
        return read_preference(entry);
    }
    if (Timestamp::now().wall >= entry.proposal.expires_at)
        return error(ErrorCode::DeadlineExceeded,
                     entry.proposal.state == PreferenceProposalState::Approving
                         ? "expired approval may have committed; host reconciliation required"
                         : "preference proposal expired");
    auto proposal = read_preference(entry);
    if (!proposal)
        return proposal.error();
    if (decision == ConfirmationDecision::Reject) {
        if (entry.proposal.state != PreferenceProposalState::Pending)
            return error(ErrorCode::InvalidState, "resolve in-progress preference approval first");
        auto rejected = append_preference("mira.memory-agent.preference-rejected.v1",
                                          decision_json(entry.proposal));
        if (!rejected)
            return rejected.error();
        entry.proposal.state = PreferenceProposalState::Rejected;
        if (auto erased = clean_preference_bodies(); !erased)
            return erased.error();
        return read_preference(entry);
    }
    const auto &mutation = *proposal.value().mutation;
    if (context_text::carries_marker(mutation.proposed.statement,
                                     config.consolidation.forbidden_markers) ||
        context_text::carries_marker(mutation.proposed.statement,
                                     config.consolidation.injection_markers))
        return error(ErrorCode::SafetyRejected, "current preference policy rejects the candidate");
    bool replay = false;
    if (entry.proposal.state == PreferenceProposalState::Approving) {
        const auto existing = memory->get(mutation.proposed.id, mutation.scope);
        if (!existing)
            return existing.error();
        replay = existing.value() && existing.value()->statement == mutation.proposed.statement &&
                 existing.value()->provenance == mutation.proposed.provenance &&
                 existing.value()->verification == mutation.proposed.verification;
    }
    if (!replay) {
        if (auto current = precondition(*memory, proposal.value(), context); !current)
            return current.error();
    }
    if (auto ready = preference_available(context); !ready)
        return ready.error();
    if (entry.proposal.state == PreferenceProposalState::Pending) {
        auto intent = append_preference("mira.memory-agent.preference-approval-intent.v1",
                                        decision_json(entry.proposal));
        if (!intent)
            return intent.error();
        entry.proposal.state = PreferenceProposalState::Approving;
    }
    {
        const std::lock_guard lock(mutex);
        if (closing || blocked_scopes.contains(memory_agent_support::scope_key(mutation.scope)))
            return error(ErrorCode::InvalidState, "preference scope is closed");
        for (auto &[task, work] : works) {
            (void)task;
            if (std::find(work.binding.scopes.begin(), work.binding.scopes.end(), mutation.scope) !=
                work.binding.scopes.end())
                invalidate(work);
        }
    }
    if (auto ready = preference_available(context); !ready)
        return ready.error();
    if (!manage(principal, entry.proposal.scope))
        return error(ErrorCode::PermissionDenied, "preference approval grant expired");
    if (Timestamp::now().wall >= entry.proposal.expires_at)
        return error(ErrorCode::DeadlineExceeded, "preference review window expired before apply");
    auto applied = MemoryConsolidator::apply_pending(*memory, mutation);
    if (!applied) {
        preference_fence =
            error(ErrorCode::DataLoss, "preference apply is uncertain; retry after reopen");
        return *preference_fence;
    }
    auto completion = decision_json(entry.proposal);
    completion.emplace_back("result", result_json(applied.value()));
    auto recorded =
        append_preference("mira.memory-agent.preference-applied.v1", std::move(completion));
    if (!recorded)
        return recorded.error();
    entry.proposal.state = PreferenceProposalState::Applied;
    entry.proposal.applied = applied.value();
    return read_preference(entry);
}

Result<PreferenceProposal> MemoryAgentService::propose_preference(PreferenceProposalRequest request,
                                                                  const OperationContext &context) {
    try {
        return state_->propose_preference(std::move(request), context);
    } catch (...) {
        const std::lock_guard lock(state_->commit_mutex);
        state_->preference_fence =
            error(ErrorCode::DataLoss, "preference proposal failed; reopen required");
        return *state_->preference_fence;
    }
}
Result<PreferenceProposal>
MemoryAgentService::propose_preference_intent(const PrincipalContext &principal,
                                              PreferenceIntentRequest request,
                                              const OperationContext &context) {
    try {
        return state_->propose_preference(
            std::move(request.proposal), context,
            State::PreferenceIntentAuthority{principal, request.intent, request.input_source});
    } catch (...) {
        const std::lock_guard lock(state_->commit_mutex);
        state_->preference_fence =
            error(ErrorCode::DataLoss, "preference proposal failed; reopen required");
        return *state_->preference_fence;
    }
}
Result<PreferenceProposal>
MemoryAgentService::preference_proposal(const PrincipalContext &principal, MutationId id,
                                        const OperationContext &context) const {
    try {
        const std::lock_guard lifecycle(state_->close_mutex);
        const std::lock_guard serialize(state_->commit_mutex);
        if (auto ready = state_->preference_available(context); !ready)
            return ready.error();
        const auto found = state_->preference_entries.find(id);
        if (found == state_->preference_entries.end() || !owner(found->second.owner, principal) ||
            !manage(principal, found->second.proposal.scope))
            return error(ErrorCode::PermissionDenied, "preference proposal is unavailable");
        const auto key = memory_agent_support::scope_key(found->second.proposal.scope);
        if (state_->scope_forget_owns(key) && !closed(found->second.proposal.state))
            return make_memory_error(MemoryDomainCode::ErasurePending,
                                     "preference scope is awaiting scope forget");
        const auto hold = state_->record_forget_holds.find(key);
        if (hold != state_->record_forget_holds.end() && !closed(found->second.proposal.state)) {
            const auto &forget = state_->record_forgets.at(hold->second);
            if (std::ranges::find(forget.preferences, id) != forget.preferences.end())
                return make_memory_error(MemoryDomainCode::ErasurePending,
                                         "preference is awaiting record forget");
        }
        auto result = state_->read_preference(found->second);
        if (auto ready = state_->preference_available(context); !ready)
            return ready.error();
        if (!manage(principal, found->second.proposal.scope))
            return error(ErrorCode::PermissionDenied, "preference preview grant expired");
        return result;
    } catch (...) {
        return error(ErrorCode::Unavailable, "preference preview failed");
    }
}
Result<PreferenceProposal> MemoryAgentService::decide_preference(const PrincipalContext &principal,
                                                                 MutationId id, Sha256Digest digest,
                                                                 ConfirmationDecision decision,
                                                                 const OperationContext &context) {
    try {
        return state_->decide_preference(principal, id, digest, decision, context);
    } catch (...) {
        const std::lock_guard lock(state_->commit_mutex);
        state_->preference_fence =
            error(ErrorCode::DataLoss, "preference approval failed; reopen required");
        return *state_->preference_fence;
    }
}
} // namespace mira
