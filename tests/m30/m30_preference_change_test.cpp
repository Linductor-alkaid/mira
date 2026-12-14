#include "m30_support.hpp"
#include "support/test.hpp"

namespace {
using namespace mira;
using namespace mira::testing;

int binds_reported_changes_to_the_current_preference() {
    const auto artifacts = std::filesystem::temp_directory_path() /
                           ("mira-preference-change-" + Id128::generate().to_string());
    struct Cleanup final {
        std::filesystem::path root;
        ~Cleanup() {
            std::error_code ignored;
            std::filesystem::remove_all(root, ignored);
        }
    } cleanup{artifacts};
    MemoryAgentConfig config;
    config.artifacts = std::make_shared<FileArtifactStore>(artifacts);
    InteractionMemoryFixture host({}, config);
    CapabilityGrant manage;
    manage.capability = "mira.memory.manage";
    manage.version = host.principal.identity_version;
    host.principal.grants.push_back(manage);

    const auto admitted = host.coordinator->submit_input(host.input("preference-change"));
    MIRA_CHECK(admitted && admitted.value().task_id && admitted.value().session_id);
    const auto task = *admitted.value().task_id;
    MIRA_CHECK(host.coordinator->register_sink(task, std::make_shared<m28::RecordingSink>()));
    MIRA_CHECK(host.finish(task));
    const auto scope = memory_user_scope(host.principal);
    const auto context = [&] { return memory_context(host.spec(admitted.value())); };
    const auto send = [&](std::string id, std::string_view text) {
        auto input = host.input(std::move(id), std::string(text));
        input.target_task = task;
        return host.coordinator->submit_input(input);
    };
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
    const auto interpret = [&](const PrincipalContext &principal, ControlIngressId ingress,
                               std::string_view text, const InterpretedPreference &candidate) {
        return host.storage.executor
            .submit_auto([&] {
                return host.coordinator->prepare_interpreted_preference(principal, ingress, text,
                                                                        candidate, context());
            })
            .get();
    };
    const auto evidence = [](std::string_view text, std::string_view value) {
        return PreferenceEvidenceSpan{text.find(value), value.size()};
    };
    const auto approve = [&](const PreferenceProposal &proposal) {
        return host.storage.executor
            .submit_auto([&] {
                return host.service->decide_preference(host.principal, proposal.id, proposal.digest,
                                                       ConfirmationDecision::Approve, context());
            })
            .get();
    };
    const auto find_style = [&] {
        return host.storage.memory->find_current_claim(scope, MemoryKind::Preference,
                                                       "answer.style", *context().deadline);
    };
    constexpr auto first_report = "I prefer Concise and Clear replies.";
    const auto original = send("original-style", first_report);
    MIRA_CHECK(original && original.value().stage == InputStage::Routed);
    const auto original_intent = prepare(original.value().ingress_id, first_report);
    MIRA_CHECK(original_intent && original_intent.value());
    const InterpretedPreference conflicting{
        InterpretedPreferenceField::AnswerStyle, evidence(first_report, "Clear"), {}};
    const auto direct =
        interpret(host.principal, original.value().ingress_id, first_report, conflicting);
    MIRA_CHECK(!direct && direct.error().code == ErrorCode::InvalidArgument);
    const auto original_proposal =
        write(std::get<PreferenceIntentRequest>(*original_intent.value()));
    MIRA_CHECK(original_proposal &&
               original_proposal.value().state == PreferenceProposalState::Pending);
    const auto original_approval = approve(original_proposal.value());
    MIRA_CHECK(original_approval && original_approval.value().applied);
    const auto baseline = find_style();
    MIRA_CHECK(baseline && baseline.value());

    constexpr std::array ordinary{
        "I used to prefer concise replies.",
        "\"I used to prefer concise replies, but now I prefer detailed replies.\"",
        "I used to prefer concise replies, but now I prefer detailed replies?",
        "I used to prefer concise replies, but now I prefer to converse in French.",
        "我以前更喜欢简洁的回复，现在她更喜欢详细的回复。",
    };
    for (std::size_t index = 0; index < ordinary.size(); ++index) {
        const auto input = send("ordinary-dialogue-" + std::to_string(index), ordinary[index]);
        MIRA_CHECK(input && input.value().stage == InputStage::Routed);
        const auto result = prepare(input.value().ingress_id, ordinary[index]);
        MIRA_CHECK(result && !result.value());
    }

    constexpr auto wrong_previous =
        "I used to prefer concise replies, but now I prefer detailed replies.";
    const auto mismatch = send("change-with-partial-predecessor", wrong_previous);
    MIRA_CHECK(mismatch && mismatch.value().stage == InputStage::Routed);
    const auto wrong = prepare(mismatch.value().ingress_id, wrong_previous);
    MIRA_CHECK(!wrong &&
               wrong.error().domain_code == static_cast<int>(MemoryDomainCode::VersionConflict));

    constexpr auto style_change =
        "I used to prefer concise AND clear replies, but now I prefer Detailed replies.";
    const auto transition = send("reported-style-change", style_change);
    MIRA_CHECK(transition && transition.value().stage == InputStage::Routed);
    const auto ready = prepare(transition.value().ingress_id, style_change);
    MIRA_CHECK(ready && ready.value());
    const auto correction = std::get<PreferenceIntentRequest>(*ready.value());
    MIRA_CHECK(correction.intent == PreferenceIntent::Correct &&
               correction.input_source == transition.value().ingress_id &&
               correction.proposal.statement == "answer.style=Detailed" &&
               correction.proposal.target == baseline.value()->id &&
               correction.proposal.expected_version == baseline.value()->version);
    const auto pending = write(correction);
    MIRA_CHECK(pending && pending.value().state == PreferenceProposalState::Pending);
    const auto unchanged = find_style();
    MIRA_CHECK(unchanged && unchanged.value() &&
               unchanged.value()->id == correction.proposal.target &&
               unchanged.value()->version == correction.proposal.expected_version);
    const auto applied_change = approve(pending.value());
    MIRA_CHECK(applied_change && applied_change.value().applied);

    const auto repeated_change = send("reported-style-change-again", style_change);
    MIRA_CHECK(repeated_change && repeated_change.value().stage == InputStage::Routed);
    const auto stale = prepare(repeated_change.value().ingress_id, style_change);
    MIRA_CHECK(!stale &&
               stale.error().domain_code == static_cast<int>(MemoryDomainCode::VersionConflict));

    constexpr std::string_view informal_change =
        "Detailed 是我之前的习惯，往后我觉得分点表达读起来更顺。";
    const auto informal = send("interpreted-style", informal_change);
    MIRA_CHECK(informal && informal.value().stage == InputStage::Routed);
    const auto deterministic = prepare(informal.value().ingress_id, informal_change);
    MIRA_CHECK(deterministic && !deterministic.value());
    const InterpretedPreference style{InterpretedPreferenceField::AnswerStyle,
                                      evidence(informal_change, "分点表达"),
                                      evidence(informal_change, "Detailed")};
    const auto resolve = [&](const InterpretedPreference &candidate) {
        return interpret(host.principal, informal.value().ingress_id, informal_change, candidate);
    };
    auto no_grant = host.principal;
    no_grant.grants.pop_back();
    const auto denied = interpret(no_grant, informal.value().ingress_id, informal_change, style);
    MIRA_CHECK(!denied && denied.error().code == ErrorCode::PermissionDenied);
    const auto spoofed =
        interpret(host.principal, informal.value().ingress_id, "different input", style);
    MIRA_CHECK(!spoofed && spoofed.error().code == ErrorCode::PermissionDenied);

    auto invalid = style;
    invalid.value.byte_count = std::string_view::npos;
    const auto outside = resolve(invalid);
    MIRA_CHECK(!outside && outside.error().code == ErrorCode::InvalidArgument);
    invalid = style;
    ++invalid.value.byte_offset;
    const auto split = resolve(invalid);
    MIRA_CHECK(!split && split.error().code == ErrorCode::InvalidArgument);
    invalid = style;
    invalid.previous_value = style.value;
    const auto overlap = resolve(invalid);
    MIRA_CHECK(!overlap && overlap.error().code == ErrorCode::InvalidArgument);
    invalid = style;
    invalid.field = static_cast<InterpretedPreferenceField>(255);
    const auto unsupported = resolve(invalid);
    MIRA_CHECK(!unsupported && unsupported.error().code == ErrorCode::InvalidArgument);
    invalid = style;
    invalid.previous_value = evidence(informal_change, "之前");
    const auto wrong_value = resolve(invalid);
    MIRA_CHECK(!wrong_value && wrong_value.error().domain_code ==
                                   static_cast<int>(MemoryDomainCode::VersionConflict));

    const auto interpreted = resolve(style);
    MIRA_CHECK(interpreted && interpreted.value().intent == PreferenceIntent::Correct &&
               interpreted.value().input_source == informal.value().ingress_id &&
               interpreted.value().proposal.statement == "answer.style=分点表达" &&
               interpreted.value().proposal.target == applied_change.value().applied->record &&
               interpreted.value().proposal.expected_version ==
                   applied_change.value().applied->new_version);
    auto different_interpretation = style;
    different_interpretation.value = evidence(informal_change, "习惯");
    const auto changed_interpretation = resolve(different_interpretation);
    MIRA_CHECK(!changed_interpretation &&
               changed_interpretation.error().code == ErrorCode::PermissionDenied);
    different_interpretation = style;
    different_interpretation.previous_value = evidence(informal_change, "之前");
    const auto changed_previous = resolve(different_interpretation);
    MIRA_CHECK(!changed_previous && changed_previous.error().code == ErrorCode::PermissionDenied);
    const auto prepared_again = resolve(style);
    MIRA_CHECK(prepared_again &&
               prepared_again.value().proposal.id == interpreted.value().proposal.id &&
               prepared_again.value().proposal.expected_version ==
                   interpreted.value().proposal.expected_version);
    auto tampered = interpreted.value();
    tampered.proposal.statement = "answer.style=改写";
    const auto rejected = write(tampered);
    MIRA_CHECK(!rejected && rejected.error().code == ErrorCode::PermissionDenied);
    const auto review = write(interpreted.value());
    MIRA_CHECK(review && review.value().state == PreferenceProposalState::Pending);
    const auto unchanged_before_review = find_style();
    MIRA_CHECK(unchanged_before_review && unchanged_before_review.value() &&
               unchanged_before_review.value()->id == applied_change.value().applied->record);

    constexpr std::string_view informal_language = "日常沟通我用中文最顺手。";
    const auto informal_report = send("interpreted-language", informal_language);
    MIRA_CHECK(informal_report && informal_report.value().stage == InputStage::Routed);
    const InterpretedPreference report{
        InterpretedPreferenceField::ConversationLanguage, evidence(informal_language, "中文"), {}};
    const auto remembered =
        interpret(host.principal, informal_report.value().ingress_id, informal_language, report);
    MIRA_CHECK(remembered && remembered.value().intent == PreferenceIntent::Remember &&
               remembered.value().proposal.statement == "answer.language=中文" &&
               !remembered.value().proposal.target);
    const auto remembered_review = write(remembered.value());
    MIRA_CHECK(remembered_review &&
               remembered_review.value().state == PreferenceProposalState::Pending);
    const auto superseded_source = resolve(style);
    MIRA_CHECK(!superseded_source && superseded_source.error().code == ErrorCode::PermissionDenied);

    constexpr auto language_change = "我以前喜欢用简体中文交流，但现在我喜欢用英语交流。";
    const auto without_baseline = send("language-change-without-record", language_change);
    MIRA_CHECK(without_baseline && without_baseline.value().stage == InputStage::Routed);
    const auto absent = prepare(without_baseline.value().ingress_id, language_change);
    MIRA_CHECK(!absent && absent.error().code == ErrorCode::NotFound);
    MIRA_CHECK(approve_preference(*host.storage.memory, scope, "answer.language=简体中文"));
    const auto with_baseline = send("language-change-with-record", language_change);
    MIRA_CHECK(with_baseline && with_baseline.value().stage == InputStage::Routed);
    const auto language = prepare(with_baseline.value().ingress_id, language_change);
    MIRA_CHECK(language && language.value());
    const auto language_request = std::get<PreferenceIntentRequest>(*language.value());
    const auto saved_language = host.storage.memory->find_current_claim(
        scope, MemoryKind::Preference, "answer.language", *context().deadline);
    MIRA_CHECK(saved_language && saved_language.value());
    MIRA_CHECK(language_request.intent == PreferenceIntent::Correct &&
               language_request.proposal.statement == "answer.language=英语" &&
               language_request.proposal.target == saved_language.value()->id &&
               language_request.proposal.expected_version == saved_language.value()->version);
    return 0;
}

} // namespace

int main() try {
    return binds_reported_changes_to_the_current_preference();
} catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
} catch (...) {
    std::cerr << "preference change test raised an unknown exception\n";
    return 1;
}
