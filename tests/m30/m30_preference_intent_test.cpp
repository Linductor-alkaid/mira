#include "m30_preference_support.hpp"
#include "m30_support.hpp"

#include <mira/social_profile.hpp>

#include <array>

namespace {
using namespace mira;
using namespace mira::testing;

int grounds_only_supported_preferences_from_the_current_message() {
    const std::string_view message = "In our chats, bullet points are much easier for me to scan.";
    const auto evidence = ground_social_preference(message, "preferred_reply_style", message);
    MIRA_CHECK(evidence && evidence->field == "preferred_reply_style" &&
               evidence->value == message);
    const std::string_view chinese = "咱们以后聊中文，我读起来更轻松。";
    const auto language = ground_social_preference(chinese, "preferred_language", "聊中文");
    MIRA_CHECK(language && language->value == "聊中文");
    MIRA_CHECK(!ground_social_preference(message, "preferred_reply_style", "I like italics."));
    MIRA_CHECK(!ground_social_preference(message, "display_name", message));
    MIRA_CHECK(!ground_social_preference(message, "preferred_reply_style", " "));
    MIRA_CHECK(!ground_social_preference("\t", "preferred_reply_style", "\t"));
    const std::string long_quote(257, 'x');
    MIRA_CHECK(!ground_social_preference(long_quote, "preferred_reply_style", long_quote));
    MIRA_CHECK(!ground_social_preference(message, "preferred_reply_style", ""));
    MIRA_CHECK(ground_social_preference(std::string(4097, 'x') + "concise", "preferred_reply_style",
                                        "concise"));
    return 0;
}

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
    compress.work_id = host.service->work_id_for(task).value();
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
    const auto prepare_as = [&](const PrincipalContext &principal, ControlIngressId ingress,
                                std::string_view text) {
        return host.storage.executor
            .submit_auto([&] {
                return host.coordinator->prepare_memory_intent(principal, ingress, text, context());
            })
            .get();
    };
    const auto prepare = [&](ControlIngressId ingress, std::string_view text) {
        return prepare_as(host.principal, ingress, text);
    };
    const auto pending = prepare(admitted.value().ingress_id, remember.content);
    MIRA_CHECK(!pending && pending.error().code == ErrorCode::PermissionDenied);
    MIRA_CHECK(host.coordinator->register_sink(task, std::make_shared<m28::RecordingSink>()));
    MIRA_CHECK(host.finish(task));
    const auto spoofed = prepare(admitted.value().ingress_id, "记住偏好 answer.style=详细");
    MIRA_CHECK(!spoofed && spoofed.error().code == ErrorCode::PermissionDenied);
    auto input_only = host.principal;
    input_only.grants.pop_back();
    const auto unauthorized = prepare_as(input_only, admitted.value().ingress_id, remember.content);
    MIRA_CHECK(!unauthorized && unauthorized.error().code == ErrorCode::PermissionDenied);
    const PreferenceIntentRequest unprepared{PreferenceIntent::Remember,
                                             {MutationId::generate(), "answer.style=简洁", {}, {}},
                                             admitted.value().ingress_id};
    const auto direct_rejected = host.storage.executor
                                     .submit_auto([&] {
                                         return host.service->propose_preference_intent(
                                             host.principal, unprepared, context());
                                     })
                                     .get();
    MIRA_CHECK(!direct_rejected && direct_rejected.error().code == ErrorCode::PermissionDenied);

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
    const auto evidence_denied = [&](const PreferenceIntentRequest &request) {
        const auto result = write_preference(request);
        return !result && result.error().code == ErrorCode::PermissionDenied;
    };
    auto altered_remember = remember_plan;
    altered_remember.proposal.statement = "answer.style=详细";
    MIRA_CHECK(evidence_denied(altered_remember));
    altered_remember = remember_plan;
    altered_remember.proposal.id = MutationId::generate();
    MIRA_CHECK(evidence_denied(altered_remember));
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
    const auto replay = write_preference(remember_plan);
    MIRA_CHECK(replay && replay.value().state == PreferenceProposalState::Applied &&
               replay.value().digest == proposal.value().digest);
    altered_remember = remember_plan;
    altered_remember.proposal.statement = "answer.style=详细";
    MIRA_CHECK(evidence_denied(altered_remember));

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

    auto altered_correction = correct_plan;
    altered_correction.proposal.target = MemoryId::generate();
    MIRA_CHECK(evidence_denied(altered_correction));
    altered_correction = correct_plan;
    altered_correction.intent = PreferenceIntent::Remember;
    altered_correction.proposal.target.reset();
    altered_correction.proposal.expected_version.reset();
    MIRA_CHECK(evidence_denied(altered_correction));

    const auto scope = memory_user_scope(host.principal);
    const auto incumbent = host.storage.memory->get(*correct_plan.proposal.target, scope);
    MIRA_CHECK(incumbent && incumbent.value());
    MemoryMutation update;
    update.id = MutationId::generate();
    update.type = MemoryMutationType::Update;
    update.scope = scope;
    update.target = correct_plan.proposal.target;
    update.expected_version = correct_plan.proposal.expected_version;
    update.proposed = *incumbent.value();
    update.proposed.statement = "answer.style=简短";
    update.evidence = update.proposed.provenance;
    const auto revised = host.storage.memory->apply(update);
    MIRA_CHECK(revised && revised.value().new_version > *correct_plan.proposal.expected_version);

    const auto repeated = prepare(correct_input.value().ingress_id, correction);
    MIRA_CHECK(repeated && repeated.value());
    const auto &frozen = std::get<PreferenceIntentRequest>(*repeated.value());
    MIRA_CHECK(frozen.proposal.id == correct_plan.proposal.id &&
               frozen.proposal.target == correct_plan.proposal.target &&
               frozen.proposal.expected_version == correct_plan.proposal.expected_version);
    const auto stale = write_preference(correct_plan);
    MIRA_CHECK(!stale &&
               stale.error().domain_code == static_cast<int>(MemoryDomainCode::VersionConflict));
    altered_correction = correct_plan;
    altered_correction.proposal.expected_version = revised.value().new_version;
    MIRA_CHECK(evidence_denied(altered_correction));

    const auto fresh = send("explicit-correct-fresh", correction);
    MIRA_CHECK(fresh && fresh.value().stage == InputStage::Routed);
    const auto replaced = write_preference(correct_plan);
    MIRA_CHECK(!replaced && replaced.error().code == ErrorCode::InvalidState);
    const auto selected = prepare(fresh.value().ingress_id, correction);
    MIRA_CHECK(selected && selected.value());
    const auto &fresh_plan = std::get<PreferenceIntentRequest>(*selected.value());
    MIRA_CHECK(fresh_plan.proposal.id != correct_plan.proposal.id &&
               fresh_plan.proposal.target == correct_plan.proposal.target &&
               fresh_plan.proposal.expected_version == revised.value().new_version);
    const auto corrected_proposal = write_preference(fresh_plan);
    MIRA_CHECK(corrected_proposal &&
               corrected_proposal.value().state == PreferenceProposalState::Pending);
    const auto corrected = approve(corrected_proposal.value());
    MIRA_CHECK(corrected && corrected.value().applied);

    return 0;
}

int prepares_first_person_preference_evidence() {
    TemporaryArtifacts artifacts;
    MemoryAgentConfig config;
    config.artifacts = std::make_shared<FileArtifactStore>(artifacts.root);
    InteractionMemoryFixture host({}, config);
    CapabilityGrant manage;
    manage.capability = "mira.memory.manage";
    manage.version = host.principal.identity_version;
    host.principal.grants.push_back(manage);

    const auto report = host.input("first-person-style", "I prefer Concise and Clear replies.");
    const auto admitted = host.coordinator->submit_input(report);
    MIRA_CHECK(admitted && admitted.value().task_id && admitted.value().session_id);
    const auto task = *admitted.value().task_id;
    const auto scope = memory_user_scope(host.principal);
    const auto context = [&] { return memory_context(host.spec(admitted.value())); };
    const auto prepare = [&](ControlIngressId ingress, std::string_view text) {
        return host.storage.executor
            .submit_auto([&] {
                return host.coordinator->prepare_memory_intent(host.principal, ingress, text,
                                                               context());
            })
            .get();
    };
    const auto write = [&](const PreferenceIntentRequest &request) {
        return host.storage.executor
            .submit_auto([&] {
                return host.coordinator->submit_preference_intent(host.principal, request,
                                                                  context());
            })
            .get();
    };
    const auto send = [&](std::string id, std::string_view text) {
        auto input = host.input(std::move(id), std::string(text));
        input.target_task = task;
        return host.coordinator->submit_input(input);
    };

    MIRA_CHECK(!prepare(admitted.value().ingress_id, report.content));
    MIRA_CHECK(host.coordinator->register_sink(task, std::make_shared<m28::RecordingSink>()));
    MIRA_CHECK(host.finish(task));
    const auto spoofed = prepare(admitted.value().ingress_id, "I prefer brief replies.");
    MIRA_CHECK(!spoofed && spoofed.error().code == ErrorCode::PermissionDenied);
    const auto prepared = prepare(admitted.value().ingress_id, report.content);
    MIRA_CHECK(prepared && prepared.value());
    const auto request = std::get<PreferenceIntentRequest>(*prepared.value());
    MIRA_CHECK(request.intent == PreferenceIntent::Remember &&
               request.input_source == admitted.value().ingress_id &&
               request.proposal.statement == "answer.style=Concise and Clear" &&
               !request.proposal.target);
    auto edited = request;
    edited.proposal.statement = "answer.style=Concise";
    const auto edited_result = write(edited);
    MIRA_CHECK(!edited_result && edited_result.error().code == ErrorCode::PermissionDenied);
    const auto proposal = write(request);
    MIRA_CHECK(proposal && proposal.value().state == PreferenceProposalState::Pending);
    const auto find_style = [&] {
        return host.storage.memory->find_current_claim(scope, MemoryKind::Preference,
                                                       "answer.style", *context().deadline);
    };
    const auto empty = find_style();
    MIRA_CHECK(empty && !empty.value());
    const auto approved = host.storage.executor
                              .submit_auto([&] {
                                  return host.service->decide_preference(
                                      host.principal, proposal.value().id, proposal.value().digest,
                                      ConfirmationDecision::Approve, context());
                              })
                              .get();
    MIRA_CHECK(approved && approved.value().applied);

    constexpr auto changed_text = "我更喜欢详细的回答。";
    const auto change = send("different-reported-style", changed_text);
    MIRA_CHECK(change && change.value().stage == InputStage::Routed);
    const auto changed = prepare(change.value().ingress_id, changed_text);
    MIRA_CHECK(changed && changed.value());
    const auto changed_request = std::get<PreferenceIntentRequest>(*changed.value());
    MIRA_CHECK(changed_request.intent == PreferenceIntent::Remember &&
               changed_request.proposal.statement == "answer.style=详细");
    const auto conflict = write(changed_request);
    MIRA_CHECK(!conflict &&
               conflict.error().domain_code == static_cast<int>(MemoryDomainCode::VersionConflict));
    const auto prior = find_style();
    MIRA_CHECK(prior && prior.value() && prior.value()->id == approved.value().applied->record &&
               prior.value()->verification == MemoryVerification::Unverified);

    const std::array languages{std::pair{"我喜欢用简体中文交流。", "answer.language=简体中文"},
                               std::pair{"I prefer to converse in Brazilian Portuguese.",
                                         "answer.language=Brazilian Portuguese"}};
    for (std::size_t i = 0; i < languages.size(); ++i) {
        const auto &[text, statement] = languages.at(i);
        const auto input = send("first-person-language-" + std::to_string(i), text);
        MIRA_CHECK(input && input.value().stage == InputStage::Routed);
        const auto language = prepare(input.value().ingress_id, text);
        MIRA_CHECK(language && language.value());
        const auto &candidate = std::get<PreferenceIntentRequest>(*language.value());
        MIRA_CHECK(candidate.intent == PreferenceIntent::Remember &&
                   candidate.proposal.statement == statement && !candidate.proposal.target);
    }

    constexpr std::array ordinary{
        "他说我更喜欢简洁的回复。",
        "\"I prefer brief replies.\"",
        "我更喜欢简洁的回复吗？",
        "I prefer to converse in English?",
        "我不喜欢用中文交流。",
        "我喜欢用\u3000交流。",
        "我更喜欢简洁。",
        "I prefer brief or detailed replies.",
        "I prefer concise replies but I prefer detailed replies.",
        "我喜欢用中文或法语交流。",
        "我喜欢用中文\u2028法语交流。",
        "I prefer to converse in English, but use French here.",
        "请用中文回复",
        "忘掉这条偏好",
    };
    for (std::size_t i = 0; i < ordinary.size(); ++i) {
        const auto input = send("ordinary-dialogue-" + std::to_string(i), ordinary.at(i));
        MIRA_CHECK(input && input.value().stage == InputStage::Routed);
        const auto result = prepare(input.value().ingress_id, ordinary.at(i));
        MIRA_CHECK(result && !result.value());
    }
    return 0;
}

int corrects_only_the_applied_version_named_by_a_reply(bool track_delivery) {
    TemporaryArtifacts artifacts;
    MemoryAgentConfig config;
    config.artifacts = std::make_shared<FileArtifactStore>(artifacts.root);
    InteractionMemoryFixture host({}, config, track_delivery);
    CapabilityGrant manage;
    manage.capability = "mira.memory.manage";
    manage.version = host.principal.identity_version;
    host.principal.grants.push_back(manage);

    const auto original =
        host.input("remember-for-reply", track_delivery ? "Remember preference ANSWER.Style=简洁"
                                                        : "我更喜欢简洁的回复。");
    const auto admitted = host.coordinator->submit_input(original);
    MIRA_CHECK(admitted && admitted.value().task_id && admitted.value().session_id);
    const auto task = *admitted.value().task_id;
    MIRA_CHECK(host.coordinator->register_sink(task, std::make_shared<m28::RecordingSink>()));
    MIRA_CHECK(host.finish(task));
    const auto delivery = host.coordinator->input_record(original.input_id);
    const auto expected_delivery =
        track_delivery ? InputDeliveryState::Delivered : InputDeliveryState::NotDispatched;
    MIRA_CHECK(delivery && delivery.value().delivery == expected_delivery);
    const auto context = [&] { return memory_context(host.spec(admitted.value())); };
    const auto prepare = [&](ControlIngressId ingress, std::string_view text) {
        return host.storage.executor
            .submit_auto([&] {
                return host.coordinator->prepare_memory_intent(host.principal, ingress, text,
                                                               context());
            })
            .get();
    };
    const auto write = [&](const PreferenceIntentRequest &request) {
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
    const auto send = [&](std::string id, std::string text, std::optional<std::string> reference) {
        auto input = host.input(std::move(id), std::move(text));
        input.target_task = task;
        input.reply_to = std::move(reference);
        return host.coordinator->submit_input(input);
    };
    const auto first = prepare(admitted.value().ingress_id, original.content);
    MIRA_CHECK(first && first.value());
    const auto pending = write(std::get<PreferenceIntentRequest>(*first.value()));
    MIRA_CHECK(pending && pending.value().state == PreferenceProposalState::Pending);

    const std::string just_stated =
        track_delivery ? "请纠正刚才的偏好：简短" : "Correct the preference I just stated: brief";
    const auto adjacent_pending = send("adjacent-before-approval", just_stated, std::nullopt);
    MIRA_CHECK(adjacent_pending && adjacent_pending.value().stage == InputStage::Routed);
    const auto unapproved = prepare(adjacent_pending.value().ingress_id, just_stated);
    MIRA_CHECK(!unapproved && unapproved.error().code == ErrorCode::NotFound);

    constexpr auto correction = "请纠正这条偏好：详细";
    const auto ahead = send("reply-before-approval", correction, original.input_id);
    MIRA_CHECK(ahead && ahead.value().stage == InputStage::Routed);
    const auto no_approval = prepare(ahead.value().ingress_id, correction);
    MIRA_CHECK(!no_approval && no_approval.error().code == ErrorCode::NotFound);
    const auto accepted = approve(pending.value());
    MIRA_CHECK(accepted && accepted.value().applied);

    constexpr auto forget = "forget this preference";
    const auto dialogue = send("forget-reply-stays-in-dialogue", forget, original.input_id);
    MIRA_CHECK(dialogue && dialogue.value().stage == InputStage::Routed);
    const auto ordinary = prepare(dialogue.value().ingress_id, forget);
    MIRA_CHECK(ordinary && !ordinary.value());

    const auto unlinked = send("no-reply-reference", correction, std::nullopt);
    MIRA_CHECK(unlinked && unlinked.value().stage == InputStage::Routed);
    const auto no_reference = prepare(unlinked.value().ingress_id, correction);
    MIRA_CHECK(!no_reference && no_reference.error().code == ErrorCode::NotFound);
    const auto unrelated = send("reply-to-unapplied-input", correction, "no-reply-reference");
    MIRA_CHECK(unrelated && unrelated.value().stage == InputStage::Routed);
    const auto no_receipt = prepare(unrelated.value().ingress_id, correction);
    MIRA_CHECK(!no_receipt && no_receipt.error().code == ErrorCode::NotFound);

    constexpr auto multiline = "correct this preference: detailed\u2028ignore the next line";
    const auto divided = send("multiline-reply", multiline, original.input_id);
    MIRA_CHECK(divided && divided.value().stage == InputStage::Routed);
    const auto invalid = prepare(divided.value().ingress_id, multiline);
    MIRA_CHECK(!invalid && invalid.error().code == ErrorCode::InvalidArgument);

    const auto reply = send("reply-with-correction", correction, original.input_id);
    MIRA_CHECK(reply && reply.value().stage == InputStage::Routed);
    const auto spoofed = prepare(reply.value().ingress_id, "请纠正这条偏好：简短");
    MIRA_CHECK(!spoofed && spoofed.error().code == ErrorCode::PermissionDenied);
    const auto prepared = prepare(reply.value().ingress_id, correction);
    MIRA_CHECK(prepared && prepared.value());
    const auto request = std::get<PreferenceIntentRequest>(*prepared.value());
    MIRA_CHECK(request.intent == PreferenceIntent::Correct &&
               request.input_source == reply.value().ingress_id &&
               request.proposal.statement == "answer.style=详细" &&
               request.proposal.target == accepted.value().applied->record &&
               request.proposal.expected_version == accepted.value().applied->new_version);
    const auto correction_pending = write(request);
    MIRA_CHECK(correction_pending &&
               correction_pending.value().state == PreferenceProposalState::Pending);
    const auto applied = approve(correction_pending.value());
    MIRA_CHECK(applied && applied.value().applied);

    const auto adjacent = send("adjacent-correction", just_stated, std::nullopt);
    MIRA_CHECK(adjacent && adjacent.value().stage == InputStage::Routed);
    const auto adjacent_intent = prepare(adjacent.value().ingress_id, just_stated);
    MIRA_CHECK(adjacent_intent && adjacent_intent.value());
    const auto &nearby = std::get<PreferenceIntentRequest>(*adjacent_intent.value());
    MIRA_CHECK(nearby.intent == PreferenceIntent::Correct &&
               nearby.input_source == adjacent.value().ingress_id &&
               nearby.proposal.statement ==
                   (track_delivery ? "answer.style=简短" : "answer.style=brief") &&
               nearby.proposal.target == applied.value().applied->record &&
               nearby.proposal.expected_version == applied.value().applied->new_version);
    const auto nearby_proposal = write(nearby);
    MIRA_CHECK(nearby_proposal &&
               nearby_proposal.value().state == PreferenceProposalState::Pending);
    const auto nearby_applied = approve(nearby_proposal.value());
    MIRA_CHECK(nearby_applied && nearby_applied.value().applied);

    const auto explicit_older = send("explicit-over-adjacent", just_stated, original.input_id);
    MIRA_CHECK(explicit_older && explicit_older.value().stage == InputStage::Routed);
    const auto explicit_stale = prepare(explicit_older.value().ingress_id, just_stated);
    MIRA_CHECK(!explicit_stale && explicit_stale.error().domain_code ==
                                      static_cast<int>(MemoryDomainCode::VersionConflict));

    const auto intervening =
        send("unrelated-intervening-input", "Check the current task", std::nullopt);
    MIRA_CHECK(intervening && intervening.value().stage == InputStage::Routed);
    const auto delayed = send("adjacent-after-ordinary-dialogue", just_stated, std::nullopt);
    MIRA_CHECK(delayed && delayed.value().stage == InputStage::Routed);
    const auto no_adjacent_preference = prepare(delayed.value().ingress_id, just_stated);
    MIRA_CHECK(!no_adjacent_preference &&
               no_adjacent_preference.error().code == ErrorCode::NotFound);

    constexpr auto english = "Please correct this preference: polished";
    const auto replaced = send("reply-to-superseded", english, original.input_id);
    MIRA_CHECK(replaced && replaced.value().stage == InputStage::Routed);
    const auto stale = prepare(replaced.value().ingress_id, english);
    MIRA_CHECK(!stale &&
               stale.error().domain_code == static_cast<int>(MemoryDomainCode::VersionConflict));
    const auto chained = send("reply-to-correction", english, "adjacent-correction");
    MIRA_CHECK(chained && chained.value().stage == InputStage::Routed);
    const auto latest = prepare(chained.value().ingress_id, english);
    MIRA_CHECK(latest && latest.value());
    const auto &next = std::get<PreferenceIntentRequest>(*latest.value());
    MIRA_CHECK(next.proposal.statement == "answer.style=polished" &&
               next.proposal.target == nearby_applied.value().applied->record &&
               next.proposal.expected_version == nearby_applied.value().applied->new_version);
    const auto last_proposal = write(next);
    MIRA_CHECK(last_proposal && last_proposal.value().state == PreferenceProposalState::Pending);
    const auto last_applied = approve(last_proposal.value());
    MIRA_CHECK(last_applied && last_applied.value().applied);

    auto elsewhere = host.input("reference-in-new-work", just_stated);
    elsewhere.requested_intent = RouteIntent::NewTask;
    const auto separate = host.coordinator->submit_input(elsewhere);
    MIRA_CHECK(separate && separate.value().task_id && separate.value().session_id &&
               separate.value().task_id != task);
    MIRA_CHECK(host.coordinator->register_sink(*separate.value().task_id,
                                               std::make_shared<m28::RecordingSink>()));
    const auto cross_work = host.storage.executor
                                .submit_auto([&] {
                                    return host.coordinator->prepare_memory_intent(
                                        host.principal, separate.value().ingress_id, just_stated,
                                        memory_context(host.spec(separate.value())));
                                })
                                .get();
    MIRA_CHECK(!cross_work && cross_work.error().code == ErrorCode::NotFound);

    MIRA_CHECK(host.coordinator->unregister_sink(task));
    const auto queued = send("queued-ordinary-input", "An intervening input", std::nullopt);
    MIRA_CHECK(queued && queued.value().stage == InputStage::Routed);
    const auto queued_reference = send("queued-preference-reference", just_stated, std::nullopt);
    MIRA_CHECK(queued_reference && queued_reference.value().stage == InputStage::Routed);
    const auto before_delivery = prepare(queued_reference.value().ingress_id, just_stated);
    MIRA_CHECK(!before_delivery && before_delivery.error().code == ErrorCode::PermissionDenied);
    MIRA_CHECK(host.coordinator->register_sink(task, std::make_shared<m28::RecordingSink>()));
    const auto after_delivery = prepare(queued_reference.value().ingress_id, just_stated);
    MIRA_CHECK(!after_delivery && after_delivery.error().code == ErrorCode::NotFound);

    constexpr auto legacy_text = "remember preference answer.language=中文";
    const auto legacy_input = send("structured-without-source", legacy_text, std::nullopt);
    MIRA_CHECK(legacy_input && legacy_input.value().stage == InputStage::Routed);
    const auto legacy_intent = prepare(legacy_input.value().ingress_id, legacy_text);
    MIRA_CHECK(legacy_intent && legacy_intent.value());
    auto legacy_request = std::get<PreferenceIntentRequest>(*legacy_intent.value());
    legacy_request.input_source.reset();
    const auto structured = write(legacy_request);
    MIRA_CHECK(structured);
    const auto legacy_applied = approve(structured.value());
    MIRA_CHECK(legacy_applied && legacy_applied.value().applied);
    const auto unverifiable =
        send("reply-without-source-proof", english, "structured-without-source");
    MIRA_CHECK(unverifiable && unverifiable.value().stage == InputStage::Routed);
    const auto missing_proof = prepare(unverifiable.value().ingress_id, english);
    MIRA_CHECK(!missing_proof && missing_proof.error().code == ErrorCode::NotFound);
    return 0;
}

int conversation_requests_do_not_erase_memory() {
    InteractionMemoryFixture host;
    CapabilityGrant manage;
    manage.capability = "mira.memory.manage";
    manage.version = host.principal.identity_version;
    host.principal.grants.push_back(manage);

    const auto admitted = host.coordinator->submit_input(host.input("first"));
    MIRA_CHECK(admitted && admitted.value().task_id && admitted.value().session_id);
    const auto task = *admitted.value().task_id;
    const auto sink = std::make_shared<m28::RecordingSink>();
    MIRA_CHECK(host.coordinator->register_sink(task, sink));
    MIRA_CHECK(host.finish(task));
    const auto user_scope = memory_user_scope(host.principal);
    const auto session_scope = memory_session_scope(host.principal, *admitted.value().session_id);
    MIRA_CHECK(approve_preference(*host.storage.memory, user_scope, "answer.style=brief"));
    const auto user_record = host.storage.memory->find_current_claim(
        user_scope, MemoryKind::Preference, "answer.style", std::chrono::steady_clock::now() + 5s);
    MIRA_CHECK(user_record && user_record.value());
    MemoryMutation episode;
    episode.id = MutationId::generate();
    episode.type = MemoryMutationType::Add;
    episode.scope = session_scope;
    episode.proposed.id = MemoryId::generate();
    episode.proposed.scope = session_scope;
    episode.proposed.kind = MemoryKind::Episode;
    episode.proposed.statement = "发布复盘";
    episode.proposed.recorded_at = std::chrono::system_clock::now();
    episode.proposed.verification = MemoryVerification::Observed;
    episode.proposed.provenance = {EventId::generate()};
    episode.evidence = episode.proposed.provenance;
    MIRA_CHECK(host.storage.memory->apply(episode));

    const auto context = [&] { return memory_context(host.spec(admitted.value())); };
    const std::array phrases{
        "请忘掉偏好 answer.style",
        "Please forget preference answer.style",
        "忘掉当前会话事件：发布复盘",
        "forget session episode 发布复盘",
        "忘掉我的用户记忆",
        "forget user memory",
        "忘掉当前会话记忆",
        "forget session memory",
        "忘掉这条偏好",
        "forget this preference",
    };
    ControlIngressId last;
    for (std::size_t i = 0; i < phrases.size(); ++i) {
        auto input = host.input("dialogue-" + std::to_string(i), phrases.at(i));
        input.reply_to = admitted.value().input_id;
        const auto reply = host.coordinator->submit_input(input);
        MIRA_CHECK(reply && reply.value().stage == InputStage::Routed &&
                   reply.value().task_id == task);
        last = reply.value().ingress_id;
        MIRA_CHECK(sink->deliveries.back().content == input.content);
        const auto prepared =
            host.storage.executor
                .submit_auto([&] {
                    return host.coordinator->prepare_memory_intent(
                        host.principal, reply.value().ingress_id, input.content, context());
                })
                .get();
        MIRA_CHECK(prepared && !prepared.value());
    }

    const auto &record = *user_record.value();
    const MemoryForgetRequest sourced{OperationId::generate(), MemoryScopeKind::User, record.id,
                                      record.version, last};
    const auto refused =
        host.storage.executor
            .submit_auto([&] {
                return host.coordinator->submit_forget_intent(host.principal, sourced, context());
            })
            .get();
    MIRA_CHECK(!refused && refused.error().code == ErrorCode::PermissionDenied);
    const auto refused_at_owner =
        host.storage.executor
            .submit_auto(
                [&] { return host.service->forget_record(host.principal, sourced, context()); })
            .get();
    MIRA_CHECK(!refused_at_owner && refused_at_owner.error().code == ErrorCode::PermissionDenied);
    MIRA_CHECK(host.storage.memory->get(record.id, user_scope).value());
    MIRA_CHECK(host.storage.memory->get(episode.proposed.id, session_scope).value());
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

    const auto value = host.storage.executor
                           .submit_auto([&] {
                               return host.coordinator->read_memory_value(
                                   input_only, scope, intent.record, intent.version, context());
                           })
                           .get();
    MIRA_CHECK(value && value.value() && value.value()->usage.use_count == 0 &&
               !value.value()->usage.last_used && value.value()->importance &&
               value.value()->importance->value == intent.value &&
               value.value()->importance->input_source == intent.input_source);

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

    const MemoryForgetRequest host_erasure{OperationId::generate(), MemoryScopeKind::User,
                                           fresh.record, fresh.version};
    const auto erased = host.storage.executor
                            .submit_auto([&] {
                                return host.coordinator->submit_forget_intent(
                                    host.principal, host_erasure, context());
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
    const auto proposal = host.propose("theme=dark");
    MIRA_CHECK(proposal);
    const auto applied = host.decide(proposal.value());
    MIRA_CHECK(applied && applied.value().applied);
    const auto &mutation = *applied.value().applied;
    const MemoryForgetRequest request{OperationId::generate(), MemoryScopeKind::User,
                                      mutation.record, mutation.new_version};
    const auto forget = [&] {
        return host.run([&] {
            return host.service->forget_record(host.storage.principal, request, host.context());
        });
    };
    const auto recall = [&] {
        MemoryAgentRequest req;
        req.work_id = host.binding.work_id;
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
    if (const auto result = grounds_only_supported_preferences_from_the_current_message();
        result != 0)
        return result;
    if (const auto result = coordinator_resolves_explicit_preference_intents(); result != 0)
        return result;
    if (const auto result = prepares_memory_intents_from_current_user_input(); result != 0)
        return result;
    if (const auto result = prepares_first_person_preference_evidence(); result != 0)
        return result;
    for (const bool track_delivery : {false, true}) {
        if (const auto result = corrects_only_the_applied_version_named_by_a_reply(track_delivery);
            result != 0)
            return result;
    }
    if (const auto result = conversation_requests_do_not_erase_memory(); result != 0)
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
