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

int resolves_earlier_preferences_by_exact_quote(bool track_delivery) {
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
    return 0;
}

} // namespace

int main() try {
    for (const bool track_delivery : {false, true}) {
        if (const auto result = resolves_earlier_preferences_by_exact_quote(track_delivery);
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
