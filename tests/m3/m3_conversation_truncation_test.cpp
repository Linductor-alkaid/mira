// A provider cutoff is feedback, never a harness terminal. (DEC-303)
#include "support/conversation_loop_support.hpp"

#include "support/test.hpp"

#include <mira/conversation_loop.hpp>
#include <mira/event_store.hpp>
#include <mira/model_contracts.hpp>

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace {

using namespace mira;
using namespace mira::testing;

struct SettledFacts final {
    bool has_counter = false;
    std::int64_t continuations = -1;
    bool has_reason = false;
};

[[nodiscard]] SettledFacts settled_facts(const ConversationFixture &fixture) {
    SettledFacts facts;
    const auto detail = settled_detail(*fixture.events_, fixture.spec_.session_id);
    if (!detail.has_value()) {
        return facts;
    }
    if (const auto *counter = detail.value().find("output_continuations")) {
        facts.has_counter = true;
        facts.continuations = counter->as_integer().value_or(-1);
    }
    facts.has_reason = detail.value().find("incomplete_reason") != nullptr;
    return facts;
}

int cutoffs_do_not_hide_the_real_terminal() {
    for (int mode : {0, 1, 2}) {
        ConversationFixture fixture;
        auto partial = incomplete_response(IncompleteReason::MaxOutputTokens, "fragment");
        auto incomplete_call =
            tool_call_response(fixture.echo_spec(), R"({"message":"do not dispatch"})");
        incomplete_call.status = ModelCompletionStatus::Incomplete;
        incomplete_call.incomplete_reason = IncompleteReason::MaxOutputTokens;
        fixture.use_provider({partial, partial, partial, incomplete_call,
                              mode == 1 ? refused_response() : text_response("done")});
        bool cancelled = false;
        if (mode == 2)
            fixture.provider_->on_after_response(3, [&] { cancelled = true; });
        auto loop = fixture.make_loop({});
        const auto result =
            loop.run(fixture.spec_, conversation_context([&] { return cancelled; }));
        MIRA_CHECK(result &&
                   result.value().outcome == (mode == 0   ? ConversationOutcome::Answered
                                              : mode == 1 ? ConversationOutcome::Failed
                                                          : ConversationOutcome::Cancelled));
        MIRA_CHECK(fixture.seen_arguments().empty());
        MIRA_CHECK(mode == 0 ? result.value().answer.ends_with("done")
                             : result.value().answer.empty());
        const auto facts = settled_facts(fixture);
        MIRA_CHECK(facts.has_counter && !facts.has_reason &&
                   facts.continuations == (mode == 2 ? 3 : 4));
    }
    return 0;
}

int an_incomplete_output_is_never_the_answer() {
    // A cutoff the provider attributed to the context window: the fragment it
    // returned must not be settled as the answer. The loop recovers with
    // cause-aware guidance and the retry answers.
    ConversationFixture fixture;
    fixture.use_provider({incomplete_response(IncompleteReason::ContextWindow, "partial answer"),
                          text_response("the complete answer")});
    auto loop = fixture.make_loop(ConversationLoopConfig{});
    const auto result = loop.run(fixture.spec_, conversation_context());
    MIRA_CHECK(result.has_value());
    MIRA_CHECK(result.value().outcome == ConversationOutcome::Answered);
    MIRA_CHECK(result.value().answer == "the complete answer");
    MIRA_CHECK(result.value().recoveries == 1);
    // The fragment never became the answer and never became a terminal
    // reason: the run answered on the retry.
    MIRA_CHECK(result.value().answer.find("partial answer") == std::string::npos);
    MIRA_CHECK(result.value().turns.size() == 2);
    MIRA_CHECK(result.value().turns.front().summary != "answer");
    MIRA_CHECK(result.value().turns.back().summary == "answer");
    // The retry names the cause the provider reported.
    const auto retry_text = fixture.provider_->request_text(1);
    MIRA_CHECK(retry_text.find("context window") != std::string::npos);
    MIRA_CHECK(retry_text.find("output-token limit") == std::string::npos);
    const auto facts = settled_facts(fixture);
    MIRA_CHECK(facts.has_counter && facts.continuations == 0);
    MIRA_CHECK(!facts.has_reason);
    return 0;
}

} // namespace
int main() {
    MIRA_CHECK(cutoffs_do_not_hide_the_real_terminal() == 0);
    return an_incomplete_output_is_never_the_answer();
}
