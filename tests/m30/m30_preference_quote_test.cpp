#include "m30_support.hpp"
#include "support/test.hpp"

#include <mira/artifact_store.hpp>

namespace {
using namespace mira;
using namespace mira::testing;

struct TemporaryArtifacts final {
    std::filesystem::path root = std::filesystem::temp_directory_path() /
                                 ("mira-preference-quote-" + Id128::generate().to_string());
    ~TemporaryArtifacts() {
        std::error_code ignored;
        std::filesystem::remove_all(root, ignored);
    }
};

int resolves_earlier_preferences_by_quote_or_phrase(bool track_delivery) {
    TemporaryArtifacts artifacts;
    MemoryAgentConfig config;
    config.artifacts = std::make_shared<FileArtifactStore>(artifacts.root);
    InteractionMemoryFixture host({}, config, track_delivery);
    CapabilityGrant manage;
    manage.capability = "mira.memory.manage";
    manage.version = host.principal.identity_version;
    host.principal.grants.push_back(manage);

    const auto original = host.input("original-style", track_delivery ? "I prefer concise replies."
                                                                      : "我更喜欢简洁的回复。");
    const std::string correction =
        track_delivery ? "Correct the earlier preference \"I prefer concise replies.\": detailed"
                       : "请纠正之前的偏好「我更喜欢简洁的回复。」：详细";
    const auto admitted = host.coordinator->submit_input(original);
    MIRA_CHECK(admitted && admitted.value().task_id && admitted.value().session_id);
    const auto task = *admitted.value().task_id;
    MIRA_CHECK(host.coordinator->register_sink(task, std::make_shared<m28::RecordingSink>()));
    MIRA_CHECK(host.finish(task));
    const auto context = [&] { return memory_context(host.spec(admitted.value())); };
    const auto prepare = [&](ControlIngressId ingress, std::string_view text) {
        return host.storage.executor
            .submit_auto([&] {
                return host.coordinator->prepare_memory_intent(host.principal, ingress, text,
                                                               context());
            })
            .get();
    };
    const auto apply = [&](const PreferenceIntentRequest &request) {
        return host.storage.executor
            .submit_auto([&]() -> Result<PreferenceProposal> {
                const auto prepared =
                    host.coordinator->submit_preference_intent(host.principal, request, context());
                if (!prepared)
                    return prepared.error();
                return host.service->decide_preference(host.principal, prepared.value().id,
                                                       prepared.value().digest,
                                                       ConfirmationDecision::Approve, context());
            })
            .get();
    };
    const auto send = [&](std::string id, std::string text,
                          std::optional<std::string> reply = std::nullopt) {
        auto input = host.input(std::move(id), std::move(text));
        input.target_task = task;
        input.reply_to = std::move(reply);
        return host.coordinator->submit_input(input);
    };
    const auto first = prepare(admitted.value().ingress_id, original.content);
    MIRA_CHECK(first && first.value());
    const auto written = apply(std::get<PreferenceIntentRequest>(*first.value()));
    MIRA_CHECK(written && written.value().applied);

    constexpr auto language_text = "我喜欢用中文交流。";
    const auto second = send("another-preference", language_text);
    MIRA_CHECK(second && second.value().stage == InputStage::Routed);
    const auto language = prepare(second.value().ingress_id, language_text);
    MIRA_CHECK(language && language.value());
    const auto other = apply(std::get<PreferenceIntentRequest>(*language.value()));
    MIRA_CHECK(other && other.value().applied);
    const auto conversation = send("intervening-ordinary-input", "Check the current task");
    MIRA_CHECK(conversation && conversation.value().stage == InputStage::Routed);

    const auto quoted = send("exact-quote", correction);
    MIRA_CHECK(quoted && quoted.value().stage == InputStage::Routed);
    const auto selected = prepare(quoted.value().ingress_id, correction);
    MIRA_CHECK(selected && selected.value());
    const auto &request = std::get<PreferenceIntentRequest>(*selected.value());
    MIRA_CHECK(request.intent == PreferenceIntent::Correct &&
               request.input_source == quoted.value().ingress_id &&
               request.proposal.target == written.value().applied->record &&
               request.proposal.expected_version == written.value().applied->new_version &&
               request.proposal.statement ==
                   (track_delivery ? "answer.style=detailed" : "answer.style=详细"));

    const auto wrong_id = send("quote-with-wrong-reply", correction, "another-preference");
    MIRA_CHECK(wrong_id && wrong_id.value().stage == InputStage::Routed);
    const auto mismatched = prepare(wrong_id.value().ingress_id, correction);
    MIRA_CHECK(!mismatched && mismatched.error().code == ErrorCode::NotFound);

    const auto repeated = send("repeat-original-words", original.content);
    MIRA_CHECK(repeated && repeated.value().stage == InputStage::Routed);
    const auto ambiguous_input = send("ambiguous-quote", correction);
    MIRA_CHECK(ambiguous_input && ambiguous_input.value().stage == InputStage::Routed);
    const auto ambiguous = prepare(ambiguous_input.value().ingress_id, correction);
    MIRA_CHECK(!ambiguous && ambiguous.error().domain_code ==
                                 static_cast<int>(MemoryDomainCode::VersionConflict));
    const auto anchored = send("quote-with-exact-reply", correction, original.input_id);
    MIRA_CHECK(anchored && anchored.value().stage == InputStage::Routed);
    const auto exact = prepare(anchored.value().ingress_id, correction);
    MIRA_CHECK(exact && exact.value());
    const auto &chosen = std::get<PreferenceIntentRequest>(*exact.value());
    MIRA_CHECK(chosen.proposal.target == request.proposal.target &&
               chosen.proposal.expected_version == request.proposal.expected_version);
    const auto corrected = apply(chosen);
    MIRA_CHECK(corrected && corrected.value().applied);

    const auto stale = send("old-version-in-window", correction, original.input_id);
    MIRA_CHECK(stale && stale.value().stage == InputStage::Routed);
    const auto outdated = prepare(stale.value().ingress_id, correction);
    MIRA_CHECK(!outdated &&
               outdated.error().domain_code == static_cast<int>(MemoryDomainCode::VersionConflict));
    const auto expired = send("old-source-outside-window", correction, original.input_id);
    MIRA_CHECK(expired && expired.value().stage == InputStage::Routed);
    const auto outside = prepare(expired.value().ingress_id, correction);
    MIRA_CHECK(!outside && outside.error().code == ErrorCode::NotFound);

    const std::string missing_stop =
        track_delivery ? "Correct the earlier preference \"I prefer concise replies\": detailed"
                       : "纠正之前的偏好「我更喜欢简洁的回复」：详细";
    const auto inexact = send("quote-without-original-punctuation", missing_stop);
    MIRA_CHECK(inexact && inexact.value().stage == InputStage::Routed);
    const auto no_bytes_match = prepare(inexact.value().ingress_id, missing_stop);
    MIRA_CHECK(!no_bytes_match && no_bytes_match.error().code == ErrorCode::NotFound);

    constexpr auto malformed = "纠正之前的偏好「原句」详细";
    const auto broken = send("invalid-quote-syntax", malformed);
    MIRA_CHECK(broken && broken.value().stage == InputStage::Routed);
    const auto invalid = prepare(broken.value().ingress_id, malformed);
    MIRA_CHECK(!invalid && invalid.error().code == ErrorCode::InvalidArgument);

    constexpr auto notice_text = "remember preference notices.frequency=weekly";
    const auto notice = send("before-delivery-gap", notice_text);
    MIRA_CHECK(notice && notice.value().stage == InputStage::Routed);
    const auto notice_intent = prepare(notice.value().ingress_id, notice_text);
    MIRA_CHECK(notice_intent && notice_intent.value());
    const auto notice_written = apply(std::get<PreferenceIntentRequest>(*notice_intent.value()));
    MIRA_CHECK(notice_written && notice_written.value().applied);

    MIRA_CHECK(host.coordinator->unregister_sink(task));
    const auto waiting = send("delayed-input", "An unacknowledged statement");
    MIRA_CHECK(waiting && waiting.value().stage == InputStage::Routed);
    constexpr auto across_gap =
        "纠正之前的偏好「remember preference notices.frequency=weekly」：daily";
    const auto queued = send("quote-across-delivery-gap", across_gap);
    MIRA_CHECK(queued && queued.value().stage == InputStage::Routed);
    MIRA_CHECK(host.coordinator->register_sink(task, std::make_shared<m28::RecordingSink>()));
    const auto disconnected = prepare(queued.value().ingress_id, across_gap);
    MIRA_CHECK(!disconnected && disconnected.error().code == ErrorCode::NotFound);

    const std::string preference = track_delivery
                                       ? "remember preference note.style=short friendly replies"
                                       : "记住偏好 note.style=简洁友好的书面回复";
    const std::string phrase_correction =
        track_delivery ? "Correct the preference mentioning \"SHORT FRIENDLY\": detailed"
                       : "纠正提到的偏好「简洁友好」：详细";
    const auto source = send("phrase-source", preference);
    MIRA_CHECK(source && source.value().stage == InputStage::Routed);
    const auto original_preference = prepare(source.value().ingress_id, preference);
    MIRA_CHECK(original_preference && original_preference.value());
    const auto applied = apply(std::get<PreferenceIntentRequest>(*original_preference.value()));
    MIRA_CHECK(applied && applied.value().applied);

    const std::string competing_preference =
        track_delivery ? "remember preference report.style=short friendly summaries"
                       : "记住偏好 report.style=简洁友好的总结";
    const auto intervening = send("not-applied", competing_preference);
    MIRA_CHECK(intervening && intervening.value().stage == InputStage::Routed);
    const auto unapproved = prepare(intervening.value().ingress_id, competing_preference);
    MIRA_CHECK(unapproved && unapproved.value());
    const auto pending =
        host.storage.executor
            .submit_auto([&] {
                return host.coordinator->submit_preference_intent(
                    host.principal, std::get<PreferenceIntentRequest>(*unapproved.value()),
                    context());
            })
            .get();
    MIRA_CHECK(pending && pending.value().state == PreferenceProposalState::Pending);

    const auto phrase_input = send("unique-phrase", phrase_correction);
    MIRA_CHECK(phrase_input && phrase_input.value().stage == InputStage::Routed);
    const auto phrase = prepare(phrase_input.value().ingress_id, phrase_correction);
    MIRA_CHECK(phrase && phrase.value());
    const auto &phrase_request = std::get<PreferenceIntentRequest>(*phrase.value());
    MIRA_CHECK(phrase_request.proposal.target == applied.value().applied->record &&
               phrase_request.proposal.expected_version == applied.value().applied->new_version &&
               phrase_request.proposal.statement ==
                   (track_delivery ? "note.style=detailed" : "note.style=详细"));

    const std::string incomplete =
        track_delivery ? "correct the preference mentioning \"short friend\": detailed"
                       : "纠正提到的偏好「简洁书面」：详细";
    const auto incomplete_input = send("incomplete-phrase", incomplete);
    MIRA_CHECK(incomplete_input && incomplete_input.value().stage == InputStage::Routed);
    const auto incomplete_match = prepare(incomplete_input.value().ingress_id, incomplete);
    MIRA_CHECK(!incomplete_match && incomplete_match.error().code == ErrorCode::NotFound);

    constexpr auto punctuation = "纠正提到的偏好「……」：详细";
    const auto punctuation_input = send("punctuation-only-phrase", punctuation);
    MIRA_CHECK(punctuation_input && punctuation_input.value().stage == InputStage::Routed);
    const auto no_units = prepare(punctuation_input.value().ingress_id, punctuation);
    MIRA_CHECK(!no_units && no_units.error().code == ErrorCode::InvalidArgument);

    const auto competing_source = send("second-phrase-source", competing_preference);
    MIRA_CHECK(competing_source && competing_source.value().stage == InputStage::Routed);
    const auto competing = prepare(competing_source.value().ingress_id, competing_preference);
    MIRA_CHECK(competing && competing.value());
    const auto second_applied = apply(std::get<PreferenceIntentRequest>(*competing.value()));
    MIRA_CHECK(second_applied && second_applied.value().applied);

    const auto conflict = send("ambiguous-phrase", phrase_correction);
    MIRA_CHECK(conflict && conflict.value().stage == InputStage::Routed);
    const auto multiple = prepare(conflict.value().ingress_id, phrase_correction);
    MIRA_CHECK(!multiple &&
               multiple.error().domain_code == static_cast<int>(MemoryDomainCode::VersionConflict));
    const auto explicit_source = send("anchored-phrase", phrase_correction, "phrase-source");
    MIRA_CHECK(explicit_source && explicit_source.value().stage == InputStage::Routed);
    const auto resolved = prepare(explicit_source.value().ingress_id, phrase_correction);
    MIRA_CHECK(resolved && resolved.value());
    const auto chosen_phrase = std::get<PreferenceIntentRequest>(*resolved.value());
    MIRA_CHECK(chosen_phrase.proposal.target == phrase_request.proposal.target &&
               chosen_phrase.proposal.expected_version == phrase_request.proposal.expected_version);
    const auto phrase_applied = apply(chosen_phrase);
    MIRA_CHECK(phrase_applied && phrase_applied.value().applied);

    const auto superseded = send("stale-phrase-source", phrase_correction, "phrase-source");
    MIRA_CHECK(superseded && superseded.value().stage == InputStage::Routed);
    const auto stale_phrase = prepare(superseded.value().ingress_id, phrase_correction);
    MIRA_CHECK(!stale_phrase && stale_phrase.error().domain_code ==
                                    static_cast<int>(MemoryDomainCode::VersionConflict));

    const auto outside_phrase = send("outside-phrase-window", phrase_correction, "phrase-source");
    MIRA_CHECK(outside_phrase && outside_phrase.value().stage == InputStage::Routed);
    const auto old_phrase = prepare(outside_phrase.value().ingress_id, phrase_correction);
    MIRA_CHECK(!old_phrase && old_phrase.error().code == ErrorCode::NotFound);
    return 0;
}

} // namespace

int main() try {
    for (const bool track_delivery : {false, true}) {
        if (const auto result = resolves_earlier_preferences_by_quote_or_phrase(track_delivery);
            result != 0)
            return result;
    }
    return 0;
} catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
} catch (...) {
    std::cerr << "preference quote test raised an unknown exception\n";
    return 1;
}
