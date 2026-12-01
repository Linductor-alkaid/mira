#include "m30_preference_support.hpp"
#include "m30_support.hpp"

namespace {
using namespace mira;
using namespace mira::testing;

struct TemporaryArtifacts final {
    std::filesystem::path root = std::filesystem::temp_directory_path() /
                                 ("mira-preference-intent-" + Id128::generate().to_string());
    ~TemporaryArtifacts() {
        std::error_code ignored;
        std::filesystem::remove_all(root, ignored);
    }
};

int coordinator_resolves_explicit_preference_intents() {
    TemporaryArtifacts artifacts;
    MemoryAgentConfig config;
    config.artifacts = std::make_shared<FileArtifactStore>(artifacts.root);
    InteractionMemoryFixture host(
        [](const MemoryAgentInput &input, const OperationContext &) -> Result<MemoryAgentProposal> {
            MemoryAgentProposal proposal;
            if (input.mode == MemoryAgentMode::Compress)
                proposal.summary = {{"Prior answer preference", {0}}};
            return proposal;
        },
        config);
    CapabilityGrant grant;
    grant.capability = "mira.memory.manage";
    grant.version = host.principal.identity_version;
    const auto scope = memory_user_scope(host.principal);
    grant.resources.type = "memory";
    grant.resources.scope = scope.subject_id;
    host.principal.grants.push_back(grant);
    const auto input = host.coordinator->submit_input(host.input("preference-intent"));
    MIRA_CHECK(input && input.value().task_id && input.value().session_id);
    const auto task = *input.value().task_id;
    MIRA_CHECK(host.coordinator->register_sink(task, std::make_shared<m28::RecordingSink>()));
    MIRA_CHECK(host.finish(task));
    const auto spec = host.spec(input.value());
    const auto submit = [&](const PrincipalContext &principal,
                            const PreferenceIntentRequest &request) {
        return host.storage.executor
            .submit_auto([&] {
                return host.coordinator->submit_preference_intent(principal, request,
                                                                  memory_context(spec));
            })
            .get();
    };
    const auto approve = [&](const PreferenceProposal &proposal) {
        return host.storage.executor
            .submit_auto([&] {
                return host.service->decide_preference(host.principal, proposal.id, proposal.digest,
                                                       ConfirmationDecision::Approve,
                                                       memory_context(spec));
            })
            .get();
    };
    const auto resolve = [&](const PrincipalContext &principal, const MemoryTargetSelector &target,
                             OperationContext operation) {
        return host.storage.executor
            .submit_auto([&] {
                return host.coordinator->resolve_memory_target(principal, target, operation);
            })
            .get();
    };
    const MemoryTargetSelector answer_style{MemoryScopeKind::User, MemoryKind::Preference,
                                            " ANSWER.Style "};
    const auto missing = resolve(host.principal, answer_style, memory_context(spec));
    MIRA_CHECK(missing && !missing.value());
    auto stopped = memory_context(spec);
    stopped.cancellation_requested = [] { return true; };
    const auto cancelled = resolve(host.principal, answer_style, stopped);
    MIRA_CHECK(!cancelled && cancelled.error().code == ErrorCode::Cancelled);
    stopped.cancellation_requested = {};
    stopped.deadline = std::chrono::steady_clock::now();
    const auto timed_out = resolve(host.principal, answer_style, stopped);
    MIRA_CHECK(!timed_out && timed_out.error().code == ErrorCode::DeadlineExceeded);
    MemoryQuery query;
    query.scopes = {scope};
    PreferenceIntentRequest remember{PreferenceIntent::Remember,
                                     {MutationId::generate(), "answer.style=brief", {}, {}}};
    auto unauthorized = host.principal;
    unauthorized.grants.pop_back();
    const auto denied = submit(unauthorized, remember);
    MIRA_CHECK(!denied && denied.error().code == ErrorCode::PermissionDenied);
    const auto lookup_denied = resolve(unauthorized, answer_style, memory_context(spec));
    MIRA_CHECK(!lookup_denied && lookup_denied.error().code == ErrorCode::PermissionDenied);
    unauthorized = host.principal;
    unauthorized.user_id = UserId::generate();
    const auto foreign = submit(unauthorized, remember);
    MIRA_CHECK(!foreign && foreign.error().code == ErrorCode::PermissionDenied);
    unauthorized = host.principal;
    unauthorized.grants.back().expires_at = std::chrono::system_clock::now();
    const auto expired = submit(unauthorized, remember);
    MIRA_CHECK(!expired && expired.error().code == ErrorCode::PermissionDenied);
    unauthorized = host.principal;
    unauthorized.grants.back().resources.scope = "foreign-user";
    const auto wrong_scope = submit(unauthorized, remember);
    MIRA_CHECK(!wrong_scope && wrong_scope.error().code == ErrorCode::PermissionDenied);

    const auto proposed = submit(host.principal, remember);
    MIRA_CHECK(proposed && proposed.value().scope == scope &&
               proposed.value().state == PreferenceProposalState::Pending &&
               proposed.value().mutation->type == MemoryMutationType::Add);
    MIRA_CHECK(host.storage.memory->query(query).value().records.empty());
    const auto decided = approve(proposed.value());
    MIRA_CHECK(decided && decided.value().applied);
    const auto original = host.storage.memory->get(decided.value().applied->record, scope);
    MIRA_CHECK(original && original.value());
    const auto original_target = resolve(host.principal, answer_style, memory_context(spec));
    MIRA_CHECK(original_target && original_target.value() &&
               original_target.value()->record == original.value()->id &&
               original_target.value()->version == original.value()->version);
    remember.proposal.id = MutationId::generate();
    const auto repeated = submit(host.principal, remember);
    MIRA_CHECK(repeated && repeated.value().state == PreferenceProposalState::NoChange);
    const auto after_repeat = host.storage.memory->get(original.value()->id, scope);
    MIRA_CHECK(after_repeat && after_repeat.value() &&
               after_repeat.value()->version == original.value()->version &&
               after_repeat.value()->provenance == original.value()->provenance);

    remember.proposal.id = MutationId::generate();
    remember.proposal.statement = "answer.style=verbose";
    const auto conflict = submit(host.principal, remember);
    MIRA_CHECK(!conflict &&
               conflict.error().domain_code == static_cast<int>(MemoryDomainCode::VersionConflict));
    auto correct = remember;
    correct.intent = PreferenceIntent::Correct;
    const auto incomplete = submit(host.principal, correct);
    MIRA_CHECK(!incomplete && incomplete.error().code == ErrorCode::InvalidArgument);
    correct.proposal.target = original_target.value()->record;
    correct.proposal.expected_version = original_target.value()->version + 1;
    const auto stale = submit(host.principal, correct);
    MIRA_CHECK(!stale &&
               stale.error().domain_code == static_cast<int>(MemoryDomainCode::VersionConflict));
    correct.proposal.expected_version = original_target.value()->version;
    const auto correction = submit(host.principal, correct);
    MIRA_CHECK(correction && correction.value().mutation &&
               correction.value().mutation->type == MemoryMutationType::Supersede &&
               correction.value().mutation->reason == MutationReasonCode::HumanCorrection);
    MIRA_CHECK(host.storage.memory->query(query).value().records.front().id ==
               original.value()->id);
    const auto applied = approve(correction.value());
    MIRA_CHECK(applied && applied.value().applied);
    const auto corrected_target = resolve(host.principal, answer_style, memory_context(spec));
    MIRA_CHECK(corrected_target && corrected_target.value() &&
               corrected_target.value()->record == applied.value().applied->record);
    const auto replayed = submit(host.principal, correct);
    MIRA_CHECK(replayed && replayed.value().applied &&
               replayed.value().applied->record == applied.value().applied->record);
    const auto current = host.storage.memory->query(query);
    MIRA_CHECK(current && current.value().records.size() == 1 &&
               current.value().records.front().statement == "answer.style=verbose" &&
               current.value().records.front().supersedes == original.value()->id);

    auto second = current.value().records.front();
    second.id = MemoryId::generate();
    second.statement = "answer.style=balanced";
    second.validity.valid_from -= 1h;
    second.supersedes.reset();
    second.provenance = {EventId::generate()};
    const auto added_alternative =
        host.storage.executor
            .submit_auto([&] {
                return MemoryConsolidator{}.consolidate_candidates(
                    *host.storage.memory, {{second, second.provenance}}, scope, Timestamp::now());
            })
            .get();
    MIRA_CHECK(added_alternative &&
               added_alternative.value().entries.front().reason_code == "alternative-preserved");
    correct.proposal.id = MutationId::generate();
    correct.proposal.target = current.value().records.front().id;
    correct.proposal.expected_version = current.value().records.front().version;
    const auto ambiguous = submit(host.principal, correct);
    MIRA_CHECK(!ambiguous && ambiguous.error().domain_code ==
                                 static_cast<int>(MemoryDomainCode::VersionConflict));
    const auto ambiguous_target = resolve(host.principal, answer_style, memory_context(spec));
    MIRA_CHECK(!ambiguous_target && ambiguous_target.error().domain_code ==
                                        static_cast<int>(MemoryDomainCode::VersionConflict));

    PreferenceIntentRequest independent{PreferenceIntent::Remember,
                                        {MutationId::generate(), "timezone=UTC", {}, {}}};
    const auto unrelated = submit(host.principal, independent);
    MIRA_CHECK(unrelated && unrelated.value().state == PreferenceProposalState::Pending);
    MemoryAgentRequest compress;
    compress.mode = MemoryAgentMode::Compress;
    compress.task = task;
    compress.history = {history_text("Use brief replies"), history_text("Thanks")};
    auto compressed = host.service->submit(compress, memory_context(spec));
    MIRA_CHECK(compressed);
    const auto &projection = compressed.value().result.get();
    MIRA_CHECK(projection && projection.value().projection_artifact);
    const auto &artifact = *projection.value().projection_artifact;
    const auto snapshot =
        host.service->context_supplier()(memory_request(spec), memory_context(spec));
    MIRA_CHECK(snapshot && snapshot.value().current() && config.artifacts->open(artifact));

    const auto old = host.storage.memory->get(original.value()->id, scope);
    MIRA_CHECK(old && old.value() && old.value()->status == MemoryStatus::Superseded);
    const MemoryForgetRequest forget{OperationId::generate(), MemoryScopeKind::User,
                                     old.value()->id, old.value()->version};
    const auto run_forget = [&](const PrincipalContext &principal,
                                const MemoryForgetRequest &request) {
        return host.storage.executor
            .submit_auto([&] {
                return host.coordinator->submit_forget_intent(principal, request,
                                                              memory_context(spec));
            })
            .get();
    };
    const auto no_permission = run_forget(unauthorized, forget);
    MIRA_CHECK(!no_permission && no_permission.error().code == ErrorCode::PermissionDenied);
    auto wrong_version = forget;
    ++wrong_version.expected_version;
    MIRA_CHECK(!run_forget(host.principal, wrong_version) && snapshot.value().current());
    const auto forgotten = run_forget(host.principal, forget);
    MIRA_CHECK(forgotten && forgotten.value().erasure.status == ErasureStatus::Complete &&
               forgotten.value().erasure.counts.records_removed == 1 &&
               !snapshot.value().current());
    MIRA_CHECK(!config.artifacts->open(artifact));
    MIRA_CHECK(!host.storage.memory->get(forget.record, scope).value());
    MIRA_CHECK(host.storage.memory->get(applied.value().applied->record, scope).value());
    const auto preview = [&](MutationId id) {
        return host.storage.executor
            .submit_auto([&] {
                return host.service->preference_proposal(host.principal, id, memory_context(spec));
            })
            .get();
    };
    const auto erased_preference = preview(correction.value().id);
    MIRA_CHECK(erased_preference &&
               erased_preference.value().state == PreferenceProposalState::Erased &&
               !erased_preference.value().previous && erased_preference.value().statement.empty());
    MIRA_CHECK(preview(unrelated.value().id).value().statement == "timezone=UTC");
    MIRA_CHECK(approve(unrelated.value()));
    const auto repeated_forget = run_forget(host.principal, forget);
    MIRA_CHECK(repeated_forget && repeated_forget.value().idempotent_replay);

    const auto session_binding = host.binding(input.value());
    const auto &session_scope = session_binding.scopes.front();
    MIRA_CHECK(host.storage.seed(session_binding, "network=local"));
    MemoryQuery session_query;
    session_query.scopes = {session_scope};
    session_query.claim_key = "network";
    const auto session_records = host.storage.memory->query(session_query);
    MIRA_CHECK(session_records && session_records.value().records.size() == 1);
    const auto &session_record = session_records.value().records.front();
    const MemoryTargetSelector network{MemoryScopeKind::Session, MemoryKind::EnvironmentFact,
                                       "Network"};
    const auto wrong_grant = resolve(host.principal, network, memory_context(spec));
    MIRA_CHECK(!wrong_grant && wrong_grant.error().code == ErrorCode::PermissionDenied);
    auto session_principal = host.principal;
    session_principal.grants.back().resources.scope = session_scope.subject_id;
    const auto found_network = resolve(session_principal, network, memory_context(spec));
    MIRA_CHECK(found_network && found_network.value() &&
               found_network.value()->record == session_record.id);
    auto wrong_kind = network;
    wrong_kind.kind = MemoryKind::ApplicationFact;
    const auto other_kind = resolve(session_principal, wrong_kind, memory_context(spec));
    MIRA_CHECK(other_kind && !other_kind.value());
    auto duplicate = session_record;
    duplicate.id = MemoryId::generate();
    const auto added_duplicate = host.storage.executor
                                     .submit_auto([&] {
                                         MemoryMutation add;
                                         add.id = MutationId::generate();
                                         add.type = MemoryMutationType::Add;
                                         add.scope = session_scope;
                                         add.proposed = duplicate;
                                         add.evidence = duplicate.provenance;
                                         return host.storage.memory->apply(add);
                                     })
                                     .get();
    MIRA_CHECK(added_duplicate);
    MIRA_CHECK(host.storage.memory->query(session_query).value().records.size() == 1);
    const auto ambiguous_network = resolve(session_principal, network, memory_context(spec));
    MIRA_CHECK(!ambiguous_network && ambiguous_network.error().domain_code ==
                                         static_cast<int>(MemoryDomainCode::VersionConflict));

    const MemoryForgetRequest forget_session{OperationId::generate(), MemoryScopeKind::Session,
                                             found_network.value()->record,
                                             found_network.value()->version};
    const auto forget_wrong_grant = run_forget(host.principal, forget_session);
    MIRA_CHECK(!forget_wrong_grant &&
               forget_wrong_grant.error().code == ErrorCode::PermissionDenied);
    const auto erased_session = run_forget(session_principal, forget_session);
    MIRA_CHECK(erased_session && erased_session.value().identity.scope == session_scope &&
               erased_session.value().erasure.status == ErasureStatus::Complete);
    const auto surviving = resolve(session_principal, network, memory_context(spec));
    MIRA_CHECK(surviving && surviving.value() && surviving.value()->record == duplicate.id);
    return 0;
}

int prepares_memory_intents_from_current_user_input() {
    TemporaryArtifacts artifacts;
    MemoryAgentConfig config;
    config.artifacts = std::make_shared<FileArtifactStore>(artifacts.root);
    InteractionMemoryFixture host({}, config);
    CapabilityGrant manage;
    manage.capability = "mira.memory.manage";
    manage.version = host.principal.identity_version;
    host.principal.grants.push_back(manage);

    const auto remember = host.input("explicit-remember", "请记住偏好：answer.style=简洁");
    const auto admitted = host.coordinator->submit_input(remember);
    MIRA_CHECK(admitted && admitted.value().task_id && admitted.value().session_id);
    const auto task = *admitted.value().task_id;
    const auto context = [&] { return memory_context(host.spec(admitted.value())); };
    const auto prepare = [&](ControlIngressId ingress, std::string_view text) {
        return host.storage.executor
            .submit_auto([&] {
                return host.coordinator->prepare_memory_intent(host.principal, ingress, text,
                                                               context());
            })
            .get();
    };
    const auto pending = prepare(admitted.value().ingress_id, remember.content);
    MIRA_CHECK(!pending && pending.error().code == ErrorCode::PermissionDenied);
    MIRA_CHECK(host.coordinator->register_sink(task, std::make_shared<m28::RecordingSink>()));
    MIRA_CHECK(host.finish(task));
    const auto spoofed = prepare(admitted.value().ingress_id, "记住偏好 answer.style=详细");
    MIRA_CHECK(!spoofed && spoofed.error().code == ErrorCode::PermissionDenied);
    const auto first = prepare(admitted.value().ingress_id, remember.content);
    MIRA_CHECK(first && first.value() &&
               std::holds_alternative<PreferenceIntentRequest>(*first.value()));
    const auto remember_plan = std::get<PreferenceIntentRequest>(*first.value());
    MIRA_CHECK(remember_plan.input_source == admitted.value().ingress_id);
    const auto same = prepare(admitted.value().ingress_id, remember.content);
    MIRA_CHECK(same && same.value() &&
               std::get<PreferenceIntentRequest>(*same.value()).proposal.id ==
                   remember_plan.proposal.id);

    const auto write_preference = [&](const PreferenceIntentRequest &request) {
        return host.storage.executor
            .submit_auto([&] {
                return host.coordinator->submit_preference_intent(host.principal, request,
                                                                  context());
            })
            .get();
    };
    const auto approve = [&](const PreferenceProposal &proposal) {
        return host.storage.executor
            .submit_auto([&] {
                return host.service->decide_preference(host.principal, proposal.id, proposal.digest,
                                                       ConfirmationDecision::Approve, context());
            })
            .get();
    };
    const auto proposal = write_preference(remember_plan);
    MIRA_CHECK(proposal && proposal.value().state == PreferenceProposalState::Pending);
    const auto accepted = approve(proposal.value());
    MIRA_CHECK(accepted && accepted.value().applied);

    const auto send = [&](std::string id, std::string text) {
        auto input = host.input(std::move(id), std::move(text));
        input.target_task = task;
        return host.coordinator->submit_input(input);
    };
    constexpr auto quoted = "\"忘掉偏好 answer.style\"";
    const auto quote = send("quoted-command", quoted);
    MIRA_CHECK(quote && quote.value().stage == InputStage::Routed);
    const auto ordinary = prepare(quote.value().ingress_id, quoted);
    MIRA_CHECK(ordinary && !ordinary.value());
    MIRA_CHECK(!prepare(admitted.value().ingress_id, remember.content));

    constexpr auto correction = "Please correct preference answer.style=详细";
    const auto correct_input = send("explicit-correct", correction);
    MIRA_CHECK(correct_input && correct_input.value().stage == InputStage::Routed);
    const auto needs_change = prepare(correct_input.value().ingress_id, correction);
    MIRA_CHECK(needs_change && needs_change.value());
    const auto correct_plan = std::get<PreferenceIntentRequest>(*needs_change.value());
    MIRA_CHECK(correct_plan.intent == PreferenceIntent::Correct &&
               correct_plan.proposal.target == accepted.value().applied->record);
    auto mismatched_source = correct_plan;
    mismatched_source.input_source = ControlIngressId::generate();
    const auto rejected_correction = write_preference(mismatched_source);
    MIRA_CHECK(!rejected_correction && rejected_correction.error().code == ErrorCode::InvalidState);
    const auto corrected_proposal = write_preference(correct_plan);
    MIRA_CHECK(corrected_proposal &&
               corrected_proposal.value().state == PreferenceProposalState::Pending);
    const auto corrected = approve(corrected_proposal.value());
    MIRA_CHECK(corrected && corrected.value().applied);

    constexpr auto deletion = "忘掉偏好 answer.style";
    const auto stale_input = send("explicit-forget-stale", deletion);
    MIRA_CHECK(stale_input && stale_input.value().stage == InputStage::Routed);
    const auto stale_plan = prepare(stale_input.value().ingress_id, deletion);
    MIRA_CHECK(stale_plan && stale_plan.value());
    const auto newer_input = send("replace-forget", "继续保留当前偏好");
    MIRA_CHECK(newer_input && newer_input.value().stage == InputStage::Routed);
    const auto forget = [&](const MemoryForgetRequest &request) {
        return host.storage.executor
            .submit_auto([&] {
                return host.coordinator->submit_forget_intent(host.principal, request, context());
            })
            .get();
    };
    const auto stale = forget(std::get<MemoryForgetRequest>(*stale_plan.value()));
    MIRA_CHECK(!stale && stale.error().code == ErrorCode::InvalidState);

    const auto forget_input = send("explicit-forget", deletion);
    MIRA_CHECK(forget_input && forget_input.value().stage == InputStage::Routed);
    const auto selected = prepare(forget_input.value().ingress_id, deletion);
    MIRA_CHECK(selected && selected.value());
    const auto forget_plan = std::get<MemoryForgetRequest>(*selected.value());
    MIRA_CHECK(forget_plan.record == corrected.value().applied->record);
    const auto forgotten = forget(forget_plan);
    MIRA_CHECK(forgotten && forgotten.value().erasure.status == ErasureStatus::Complete);
    const auto prepared_again = prepare(forget_input.value().ingress_id, deletion);
    MIRA_CHECK(prepared_again && prepared_again.value() &&
               std::get<MemoryForgetRequest>(*prepared_again.value()) == forget_plan);
    const auto recorded = send("confirm-forget", "好的");
    MIRA_CHECK(recorded && recorded.value().stage == InputStage::Routed);
    const auto replay = forget(forget_plan);
    MIRA_CHECK(replay && replay.value().idempotent_replay);
    return 0;
}

int prepares_exact_session_episode_forget() {
    InteractionMemoryFixture host;
    const auto input_only = host.principal;
    CapabilityGrant grant;
    grant.capability = "mira.memory.manage";
    grant.version = host.principal.identity_version;
    host.principal.grants.push_back(grant);
    constexpr auto line = "请忘掉当前会话事件：发布  复盘";
    const auto admitted = host.coordinator->submit_input(host.input("episode-forget", line));
    MIRA_CHECK(admitted && admitted.value().task_id && admitted.value().session_id);
    const auto task = *admitted.value().task_id;
    const auto scope = memory_session_scope(host.principal, *admitted.value().session_id);
    const auto outside = memory_session_scope(host.principal, SessionId::generate());
    MIRA_CHECK(host.coordinator->register_sink(task, std::make_shared<m28::RecordingSink>()));
    MIRA_CHECK(host.finish(task));

    const auto context = [&] { return memory_context(host.spec(admitted.value())); };
    const auto prepare = [&](const PrincipalContext &principal, ControlIngressId ingress,
                             std::string_view text) {
        return host.storage.executor
            .submit_auto([&] {
                return host.coordinator->prepare_memory_intent(principal, ingress, text, context());
            })
            .get();
    };
    const auto submit = [&](const MemoryForgetRequest &request) {
        return host.storage.executor
            .submit_auto([&] {
                return host.coordinator->submit_forget_intent(host.principal, request, context());
            })
            .get();
    };
    const auto insert = [&](const MemoryScope &target, MemoryKind kind) {
        MemoryMutation add;
        add.id = MutationId::generate();
        add.type = MemoryMutationType::Add;
        add.scope = target;
        add.proposed.id = MemoryId::generate();
        add.proposed.scope = target;
        add.proposed.kind = kind;
        add.proposed.statement = "A release retrospective took place";
        add.proposed.claim = MemoryClaim{"发布 复盘", "举行"};
        add.proposed.recorded_at = std::chrono::system_clock::now();
        add.proposed.verification = MemoryVerification::Verified;
        add.proposed.confidence = 1.F;
        add.proposed.provenance = {EventId::generate()};
        add.evidence = add.proposed.provenance;
        return host.storage.memory->apply(add);
    };
    const auto distractor = insert(scope, MemoryKind::EnvironmentFact);
    const auto other_session = insert(outside, MemoryKind::Episode);
    MIRA_CHECK(distractor && other_session);
    const auto ingress = admitted.value().ingress_id;
    const auto missing = prepare(host.principal, ingress, line);
    MIRA_CHECK(!missing && missing.error().code == ErrorCode::NotFound);

    const auto episode = insert(scope, MemoryKind::Episode);
    const auto duplicate = insert(scope, MemoryKind::Episode);
    MIRA_CHECK(episode && duplicate);
    const auto ambiguous = prepare(host.principal, ingress, line);
    MIRA_CHECK(!ambiguous && ambiguous.error().domain_code ==
                                 static_cast<int>(MemoryDomainCode::VersionConflict));
    const MemoryForgetRequest unprepared{OperationId::generate(), MemoryScopeKind::Session,
                                         duplicate.value().record, duplicate.value().new_version,
                                         ingress};
    const auto rejected = submit(unprepared);
    MIRA_CHECK(!rejected && rejected.error().code == ErrorCode::PermissionDenied);
    auto clear_duplicate = unprepared;
    clear_duplicate.input_source.reset();
    MIRA_CHECK(submit(clear_duplicate));

    const auto selection = prepare(host.principal, ingress, line);
    MIRA_CHECK(selection && selection.value());
    const auto prepared = std::get<MemoryForgetRequest>(*selection.value());
    MIRA_CHECK(prepared.scope == MemoryScopeKind::Session &&
               prepared.record == episode.value().record && prepared.input_source == ingress &&
               prepared.expected_version == episode.value().new_version);
    const auto unauthorized = prepare(input_only, ingress, line);
    MIRA_CHECK(!unauthorized && unauthorized.error().code == ErrorCode::PermissionDenied);
    auto forged = prepared;
    forged.record = distractor.value().record;
    forged.expected_version = distractor.value().new_version;
    const auto wrong_target = submit(forged);
    MIRA_CHECK(!wrong_target && wrong_target.error().code == ErrorCode::PermissionDenied);

    const auto original = host.storage.memory->get(prepared.record, scope);
    MIRA_CHECK(original && original.value());
    MemoryMutation update;
    update.id = MutationId::generate();
    update.type = MemoryMutationType::Update;
    update.scope = scope;
    update.target = prepared.record;
    update.expected_version = prepared.expected_version;
    update.proposed = *original.value();
    update.proposed.statement += " the next day";
    update.evidence = update.proposed.provenance;
    const auto changed = host.storage.memory->apply(update);
    MIRA_CHECK(changed && changed.value().new_version > prepared.expected_version);
    const auto pinned = prepare(host.principal, ingress, line);
    MIRA_CHECK(pinned && pinned.value() &&
               std::get<MemoryForgetRequest>(*pinned.value()) == prepared);
    const auto stale = submit(prepared);
    MIRA_CHECK(!stale &&
               stale.error().domain_code == static_cast<int>(MemoryDomainCode::VersionConflict));
    auto changed_version = prepared;
    changed_version.expected_version = changed.value().new_version;
    const auto wrong_version = submit(changed_version);
    MIRA_CHECK(!wrong_version && wrong_version.error().code == ErrorCode::PermissionDenied);

    const auto send = [&](std::string id, std::string text) {
        auto input = host.input(std::move(id), std::move(text));
        input.target_task = task;
        return host.coordinator->submit_input(input);
    };
    constexpr auto malformed_line = "forget session episode 发布 复盘\u2028second line";
    const auto malformed = send("malformed-episode-forget", malformed_line);
    MIRA_CHECK(malformed && malformed.value().stage == InputStage::Routed);
    const auto invalid = prepare(host.principal, malformed.value().ingress_id, malformed_line);
    MIRA_CHECK(!invalid && invalid.error().code == ErrorCode::InvalidArgument);

    constexpr auto next_line = "Please forget session episode 发布 复盘";
    const auto next = send("updated-episode-forget", next_line);
    MIRA_CHECK(next && next.value().stage == InputStage::Routed);
    const auto fresh = prepare(host.principal, next.value().ingress_id, next_line);
    MIRA_CHECK(fresh && fresh.value());
    const auto updated = std::get<MemoryForgetRequest>(*fresh.value());
    MIRA_CHECK(updated.operation != prepared.operation && updated.record == prepared.record &&
               updated.expected_version == changed.value().new_version);
    const auto erased = submit(updated);
    MIRA_CHECK(erased && erased.value().identity.scope == scope &&
               erased.value().erasure.counts.records_removed == 1);
    MIRA_CHECK(!host.storage.memory->get(updated.record, scope).value());
    MIRA_CHECK(host.storage.memory->get(distractor.value().record, scope).value());
    MIRA_CHECK(host.storage.memory->get(other_session.value().record, outside).value());
    return 0;
}

int confirms_preference_importance_for_the_prepared_input_and_version() {
    TemporaryArtifacts artifacts;
    MemoryAgentConfig config;
    config.artifacts = std::make_shared<FileArtifactStore>(artifacts.root);
    InteractionMemoryFixture host({}, config);
    const auto scope = memory_user_scope(host.principal);
    const auto input_only = host.principal;
    CapabilityGrant manage;
    manage.capability = "mira.memory.manage";
    manage.version = host.principal.identity_version;
    manage.resources.type = "memory";
    manage.resources.scope = scope.subject_id;
    host.principal.grants.push_back(manage);
    MIRA_CHECK(approve_preference(*host.storage.memory, scope, "answer.style=brief"));
    MIRA_CHECK(approve_preference(*host.storage.memory, scope, "answer.language=zh"));

    const auto input = host.input("importance-intent", "请标记偏好重要性：answer.style=0.8");
    const auto admitted = host.coordinator->submit_input(input);
    MIRA_CHECK(admitted && admitted.value().task_id && admitted.value().session_id);
    const auto task = *admitted.value().task_id;
    const auto context = [&] { return memory_context(host.spec(admitted.value())); };
    const auto prepare = [&](ControlIngressId ingress, std::string_view text) {
        return host.storage.executor
            .submit_auto([&] {
                return host.coordinator->prepare_memory_intent(host.principal, ingress, text,
                                                               context());
            })
            .get();
    };
    const auto confirm = [&](const PrincipalContext &principal,
                             const PreferenceImportanceIntent &intent) {
        return host.storage.executor
            .submit_auto([&] {
                return host.coordinator->submit_preference_importance_intent(principal, intent,
                                                                             context());
            })
            .get();
    };
    MIRA_CHECK(!prepare(admitted.value().ingress_id, input.content));
    MIRA_CHECK(host.coordinator->register_sink(task, std::make_shared<m28::RecordingSink>()));
    MIRA_CHECK(host.finish(task));
    const auto substituted =
        prepare(admitted.value().ingress_id, "标记偏好重要性 answer.style=0.1");
    MIRA_CHECK(!substituted && substituted.error().code == ErrorCode::PermissionDenied);
    const auto prepared = prepare(admitted.value().ingress_id, input.content);
    MIRA_CHECK(prepared && prepared.value());
    const auto intent = std::get<PreferenceImportanceIntent>(*prepared.value());
    MIRA_CHECK(intent.input_source == admitted.value().ingress_id && intent.value == 0.8);
    const auto original = host.storage.memory->get(intent.record, scope);
    MIRA_CHECK(original && original.value() && original.value()->statement == "answer.style=brief");
    auto forged = intent;
    forged.value = 1.0;
    MIRA_CHECK(!confirm(host.principal, forged));
    forged = intent;
    forged.version += 1;
    MIRA_CHECK(!confirm(host.principal, forged));
    const auto other = host.storage.memory->find_current_claim(
        scope, MemoryKind::Preference, "answer.language", *context().deadline);
    MIRA_CHECK(other && other.value());
    forged = intent;
    forged.record = other.value()->id;
    MIRA_CHECK(!confirm(host.principal, forged));
    const auto revoked = confirm(input_only, intent);
    MIRA_CHECK(!revoked && revoked.error().code == ErrorCode::PermissionDenied);
    const auto initial = host.storage.memory->memory_value(scope, intent.record, intent.version);
    MIRA_CHECK(initial && initial.value() && !initial.value()->importance);
    const auto confirmed = confirm(host.principal, intent);
    MIRA_CHECK(confirmed && !confirmed.value().idempotent_replay);
    const auto replay = confirm(host.principal, intent);
    MIRA_CHECK(replay && replay.value().idempotent_replay);

    SqliteMemoryStoreOptions options;
    options.path = host.storage.root / "memory.db";
    options.read_only_diagnostic = true;
    auto reader = SqliteMemoryStore::open(host.storage.executor, options);
    MIRA_CHECK(reader);
    const auto persisted = reader.value()->memory_value(scope, intent.record, intent.version);
    MIRA_CHECK(persisted && persisted.value() && persisted.value()->importance &&
               persisted.value()->importance->value == intent.value &&
               persisted.value()->importance->input_source == intent.input_source &&
               persisted.value()->importance->evidence.is_nil());
    MIRA_CHECK(reader.value()->close());
    const auto after = host.storage.memory->get(intent.record, scope);
    MIRA_CHECK(after && after.value() &&
               memory_record_to_json(*after.value()) == memory_record_to_json(*original.value()));

    MemoryMutation correction;
    correction.id = MutationId::generate();
    correction.type = MemoryMutationType::Update;
    correction.target = intent.record;
    correction.expected_version = intent.version;
    correction.scope = scope;
    correction.proposed = *original.value();
    correction.proposed.statement = "answer.style=concise";
    correction.evidence = correction.proposed.provenance;
    const auto changed = host.storage.memory->apply(correction);
    MIRA_CHECK(changed && changed.value().new_version == intent.version + 1);
    const auto repeated_prepare = prepare(admitted.value().ingress_id, input.content);
    MIRA_CHECK(repeated_prepare && repeated_prepare.value() &&
               std::get<PreferenceImportanceIntent>(*repeated_prepare.value()) == intent);
    const auto stale = confirm(host.principal, intent);
    MIRA_CHECK(!stale &&
               stale.error().domain_code == static_cast<int>(MemoryDomainCode::VersionConflict));
    const auto successor =
        host.storage.memory->memory_value(scope, intent.record, changed.value().new_version);
    MIRA_CHECK(successor && successor.value() && !successor.value()->importance);

    const auto send = [&](std::string id, std::string text) {
        auto next = host.input(std::move(id), std::move(text));
        next.target_task = task;
        return host.coordinator->submit_input(next);
    };
    constexpr auto malformed = "mark preference importance answer.style=\"0.4\"";
    const auto bad = send("importance-malformed", malformed);
    MIRA_CHECK(bad && bad.value().stage == InputStage::Routed);
    const auto invalid = prepare(bad.value().ingress_id, malformed);
    MIRA_CHECK(!invalid && invalid.error().code == ErrorCode::InvalidArgument);
    constexpr auto next_text = "Please mark preference importance answer.style=0";
    const auto next = send("importance-fresh", next_text);
    MIRA_CHECK(next && next.value().stage == InputStage::Routed);
    const auto selection = prepare(next.value().ingress_id, next_text);
    MIRA_CHECK(selection && selection.value());
    const auto fresh = std::get<PreferenceImportanceIntent>(*selection.value());
    MIRA_CHECK(fresh.version == changed.value().new_version && fresh.value == 0.0);
    MIRA_CHECK(!confirm(host.principal, intent));

    // The reference store must roll back if authority becomes stale inside the transaction.
    std::size_t checks = 0;
    const auto lost_authority = host.storage.memory->record_preference_importance(
        {scope, fresh.record, fresh.version, fresh.value, fresh.input_source}, context(),
        [&checks] { return ++checks == 1; });
    MIRA_CHECK(!lost_authority && lost_authority.error().code == ErrorCode::PermissionDenied &&
               checks == 2);
    MIRA_CHECK(
        !host.storage.memory->memory_value(scope, fresh.record, fresh.version).value()->importance);
    MIRA_CHECK(confirm(host.principal, fresh));
    const auto zero = host.storage.memory->memory_value(scope, fresh.record, fresh.version);
    MIRA_CHECK(zero && zero.value() && zero.value()->importance &&
               zero.value()->importance->value == 0.0);

    constexpr auto deletion = "忘掉偏好 answer.style";
    const auto forget_input = send("importance-forget", deletion);
    MIRA_CHECK(forget_input && forget_input.value().stage == InputStage::Routed);
    const auto forget_plan = prepare(forget_input.value().ingress_id, deletion);
    MIRA_CHECK(forget_plan && forget_plan.value());
    const auto erased =
        host.storage.executor
            .submit_auto([&] {
                return host.coordinator->submit_forget_intent(
                    host.principal, std::get<MemoryForgetRequest>(*forget_plan.value()), context());
            })
            .get();
    MIRA_CHECK(erased && erased.value().erasure.status == ErasureStatus::Complete);
    MIRA_CHECK(!host.storage.memory->memory_value(scope, fresh.record, fresh.version).value());
    MIRA_CHECK(!confirm(host.principal, fresh));
    return 0;
}

int reopens_the_typed_proposal_without_losing_idempotency() {
    PreferenceFixture host;
    const PreferenceIntentRequest request{PreferenceIntent::Remember,
                                          {MutationId::generate(), "timezone=UTC", {}, {}}};
    const auto submit = [&] {
        return host.run([&] {
            return host.service->propose_preference_intent(host.storage.principal, request,
                                                           host.context());
        });
    };
    const auto first = submit();
    MIRA_CHECK(first && first.value().state == PreferenceProposalState::Pending);
    MIRA_CHECK(host.reopen());
    const auto replay = submit();
    MIRA_CHECK(replay && replay.value().digest == first.value().digest);
    const auto untyped = host.propose(request.proposal.statement, request.proposal.id);
    MIRA_CHECK(!untyped && untyped.error().code == ErrorCode::PermissionDenied);
    return 0;
}

int continues_forget_after_lost_control_acknowledgements() {
    PreferenceFixture host;
    const auto source = ControlIngressId::generate();
    host.binding.input_source = source;
    MIRA_CHECK(host.reopen());
    const auto proposal = host.propose("theme=dark");
    MIRA_CHECK(proposal);
    const auto applied = host.decide(proposal.value());
    MIRA_CHECK(applied && applied.value().applied);
    const auto &mutation = *applied.value().applied;
    const MemoryForgetRequest request{OperationId::generate(), MemoryScopeKind::User,
                                      mutation.record, mutation.new_version, source};
    const auto forget = [&] {
        return host.run([&] {
            return host.service->forget_record(host.storage.principal, request, host.context());
        });
    };
    const auto recall = [&] {
        MemoryAgentRequest req;
        req.task = host.binding.work.task_id;
        req.mode = MemoryAgentMode::Recall;
        return host.service->submit(req, host.context());
    };
    const auto correction_id = MutationId::generate();
    host.fault->fail_type = "mira.memory-agent.preference-proposed.v1";
    host.fault->after_write = true;
    const auto lost_proposal = host.propose("theme=light", correction_id);
    MIRA_CHECK(!lost_proposal && lost_proposal.error().code == ErrorCode::DataLoss);
    const auto blocked_forget = forget();
    MIRA_CHECK(!blocked_forget && blocked_forget.error().code == ErrorCode::DataLoss &&
               host.query().value().records.size() == 1);
    host.storage.runtime = RuntimeId::generate();
    MIRA_CHECK(host.reopen() && host.preview(correction_id).value().previous);

    host.fault->fail_type = "mira.memory-agent.record-forget-prepared.v1";
    host.fault->after_write = true;
    const auto lost_prepare = forget();
    MIRA_CHECK(!lost_prepare && lost_prepare.error().code == ErrorCode::DataLoss && !recall());
    const auto hidden_preview = host.preview(correction_id);
    MIRA_CHECK(!hidden_preview && hidden_preview.error().domain_code ==
                                      static_cast<int>(MemoryDomainCode::ErasurePending));
    host.storage.runtime = RuntimeId::generate();
    host.binding.input_source.reset();
    MIRA_CHECK(host.query().value().records.size() == 1 && host.reopen());
    const auto held = recall();
    MIRA_CHECK(!held &&
               held.error().domain_code == static_cast<int>(MemoryDomainCode::ErasurePending));
    const auto erased_preview = host.preview(proposal.value().id);
    MIRA_CHECK(erased_preview && erased_preview.value().state == PreferenceProposalState::Erased);
    MIRA_CHECK(host.preview(correction_id).value().state == PreferenceProposalState::Erased);

    host.fault->fail_type = "mira.memory-agent.record-forget-completed.v1";
    const auto lost_completion = forget();
    MIRA_CHECK(!lost_completion && lost_completion.error().code == ErrorCode::DataLoss &&
               host.query().value().records.empty() && !recall());
    host.storage.runtime = RuntimeId::generate();
    MIRA_CHECK(host.reopen() && !recall());
    const auto completed = forget();
    MIRA_CHECK(completed && completed.value().idempotent_replay &&
               completed.value().erasure.counts.records_removed == 1);
    MIRA_CHECK(host.reopen());
    const auto allowed = recall();
    MIRA_CHECK(allowed && allowed.value().result.get());
    const auto replay = forget();
    MIRA_CHECK(replay && replay.value().idempotent_replay);
    return 0;
}
} // namespace

int main() try {
    if (const auto result = coordinator_resolves_explicit_preference_intents(); result != 0)
        return result;
    if (const auto result = prepares_memory_intents_from_current_user_input(); result != 0)
        return result;
    if (const auto result = prepares_exact_session_episode_forget(); result != 0)
        return result;
    if (const auto result = confirms_preference_importance_for_the_prepared_input_and_version();
        result != 0)
        return result;
    if (const auto result = reopens_the_typed_proposal_without_losing_idempotency(); result != 0)
        return result;
    return continues_forget_after_lost_control_acknowledgements();
} catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
} catch (...) {
    std::cerr << "preference intent test raised an unknown exception\n";
    return 1;
}
