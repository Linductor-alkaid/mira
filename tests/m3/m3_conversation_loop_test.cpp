// ConversationLoop tests (DEC-047, issue #73 / MIRA-20261004-001): the
// no-observation conversational loop over a scripted gateway — plain text
// answers, canonical tool round trips riding ToolCallPart/ToolResultPart,
// fail-closed refusal/registry/budget paths, cancellation, recovery budgets
// and turn limits. The same file pins the parse_decision Text-mode semantics
// and the contract/wire-encoding shape of the new canonical tool parts.

#include "support/harness_support.hpp"

#include "support/test.hpp"

#include <mira/conversation_loop.hpp>
#include <mira/event_store.hpp>
#include <mira/model_contracts.hpp>
#include <mira/model_dialect.hpp>
#include <mira/model_digest.hpp>
#include <mira/model_gateway.hpp>
#include <mira/model_schema.hpp>
#include <mira/model_tool.hpp>

#include <kairo/executor.hpp>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "support/conversation_loop_support.hpp"

namespace {

using namespace mira;
using namespace mira::testing;

int conversation_stream_options_are_forwarded() {
    ConversationFixture fixture;
    fixture.profile_->capabilities.generation.reasoning_effort = ParamMapping::OmitIfUnset;
    auto answer = text_response("canonical answer");
    answer.usage.input_tokens = 123;
    answer.usage.quality = UsageQuality::ProviderReported;
    fixture.use_provider({answer});
    ConversationLoopConfig config;
    config.reasoning_effort = ReasoningEffort::High;
    config.inference.stream = true;
    std::string preview;
    config.inference.preview_sink = [&](const auto &, const auto &snapshot) {
        preview = snapshot.text;
    };
    auto loop = fixture.make_loop(config);
    auto result = loop.run(fixture.spec_, conversation_context());
    MIRA_CHECK(result && result.value().answer == "canonical answer");
    MIRA_CHECK(preview == "fixture preview");
    MIRA_CHECK(result.value().last_usage.input_tokens == 123);
    MIRA_CHECK(fixture.provider_->requests()[0].generation.reasoning_effort ==
               ReasoningEffort::High);
    return 0;
}

int stream_failure_never_triggers_implicit_replay() {
    const auto violation = make_model_error(ModelDomainCode::StreamLifecycleViolation, "broken");
    const auto unrelated = make_model_error(ModelDomainCode::ProtocolViolation,
                                            "invalid Messages SSE lifecycle or budget");
    for (int scenario = 0; scenario < 5; ++scenario) {
        ConversationFixture fixture;
        ConversationLoopConfig config;
        config.inference.stream = scenario != 1;
        if (scenario == 2)
            config.max_recoveries = 0;
        std::vector<Error> failures{scenario == 3 ? unrelated : violation};
        if (scenario == 4)
            failures.push_back(violation);
        fixture.use_flaky_provider(failures, {text_response("recovered")});
        auto loop = fixture.make_loop(config);
        auto result = loop.run(fixture.spec_, conversation_context());
        MIRA_CHECK(result && fixture.flaky_infer_calls() == 1);
        MIRA_CHECK(result.value().total_turns == 1 && result.value().recoveries == 0);
        MIRA_CHECK(result.value().outcome == ConversationOutcome::Failed);
    }
    return 0;
}

int plain_text_answer_settles_immediately() {
    ConversationFixture fixture;
    fixture.use_provider({text_response("the answer is 42")});
    auto loop = fixture.make_loop(ConversationLoopConfig{});
    const auto result = loop.run(fixture.spec_, conversation_context());
    MIRA_CHECK(result.has_value());
    MIRA_CHECK(result.value().outcome == ConversationOutcome::Answered);
    MIRA_CHECK(result.value().answer == "the answer is 42");
    // Buffered evidence can correlate events, not confirm durable settlement.
    MIRA_CHECK(!result.value().settlement_event.is_nil() && !result.value().settlement_receipt);
    MIRA_CHECK(result.value().turns.size() == 1);
    MIRA_CHECK(result.value().turns.front().summary == "answer");
    MIRA_CHECK(result.value().recoveries == 0);

    const auto types = session_event_types(*fixture.events_, fixture.spec_.session_id);
    MIRA_CHECK(!types.empty());
    MIRA_CHECK(types.back() == "ConversationSettled");
    MIRA_CHECK(std::find(types.begin(), types.end(), "ToolExecuted") == types.end());
    return 0;
}

int signed_thinking_replayed_before_tool_results() {
    // DEC-051/DEC-052 contrast case: the Messages dialect is the only one
    // whose encoder accepts thinking replay, so its tool rounds replay the
    // signed thinking before the call/result round trip.
    ConversationFixture fixture(ProtocolDialect::AnthropicMessagesV1);
    auto first = tool_call_response(fixture.echo_spec(), R"({"message":"ping"})");
    first.output.insert(first.output.begin(), ThinkingPart{"plan", "signed", false});
    first.output.insert(first.output.begin() + 1,
                        MessageOutput{ModelRole::Assistant, {OutputTextPart{"comment", {}}}});
    fixture.use_provider({first, text_response("done")});
    auto loop = fixture.make_loop(ConversationLoopConfig{});
    const auto result = loop.run(fixture.spec_, conversation_context());
    MIRA_CHECK(result && result.value().outcome == ConversationOutcome::Answered);
    const auto requests = fixture.provider_->requests();
    MIRA_CHECK(requests.size() == 2);
    auto found =
        std::find_if(requests[1].input.begin(), requests[1].input.end(), [](const auto &item) {
            return !item.content.empty() &&
                   std::holds_alternative<ThinkingPart>(item.content.front());
        });
    MIRA_CHECK(found != requests[1].input.end() && found->role == ModelRole::Assistant);
    MIRA_CHECK(found->content.size() == 3);
    MIRA_CHECK(std::get<ThinkingPart>(found->content[0]).signature == "signed");
    MIRA_CHECK(std::get<TextPart>(found->content[1]).text == "comment");
    MIRA_CHECK(std::holds_alternative<ToolCallPart>(found->content[2]));
    MIRA_CHECK(std::next(found) != requests[1].input.end() &&
               std::holds_alternative<ToolResultPart>(std::next(found)->content[0]));
    return 0;
}

int chat_reasoning_stays_observability_only_in_tool_rounds() {
    // DEC-052: Chat Completions responses may carry ThinkingPart output, but
    // their encoder rejects thinking replay, so tool rounds must replay only
    // the canonical call/result items and still encode cleanly.
    ConversationFixture fixture(ProtocolDialect::OpenAIChatCompletionsV1);
    auto first = tool_call_response(fixture.echo_spec(), R"json({"message": "ping"})json");
    first.output.insert(first.output.begin(), ThinkingPart{"chain of thought", "", false});
    fixture.use_provider({first, text_response("final after tool")});
    auto loop = fixture.make_loop(ConversationLoopConfig{});
    const auto result = loop.run(fixture.spec_, conversation_context());
    MIRA_CHECK(result && result.value().outcome == ConversationOutcome::Answered);
    MIRA_CHECK(result.value().answer == "final after tool");
    MIRA_CHECK(result.value().turns.size() == 2);
    MIRA_CHECK(result.value().tool_executions == 1);
    MIRA_CHECK(fixture.seen_arguments().size() == 1);

    const auto requests = fixture.provider_->requests();
    MIRA_CHECK(requests.size() == 2);
    // No thinking may enter the tool-round history for this dialect.
    std::size_t call_parts = 0;
    std::size_t result_parts = 0;
    for (const auto &item : requests[1].input) {
        for (const auto &part : item.content) {
            MIRA_CHECK(!std::holds_alternative<ThinkingPart>(part));
            if (std::holds_alternative<ToolCallPart>(part)) {
                ++call_parts;
                MIRA_CHECK(item.role == ModelRole::Assistant);
            } else if (std::holds_alternative<ToolResultPart>(part)) {
                ++result_parts;
                MIRA_CHECK(item.role == ModelRole::User);
            }
        }
    }
    MIRA_CHECK(call_parts == 1 && result_parts == 1);

    // The replayed round trip encodes successfully on the chat dialect: the
    // request is never rejected because of a ThinkingPart.
    NullArtifactSource artifacts;
    auto encoded =
        ChatCompletionsV1Mapper{}.encode_request(requests[1], *fixture.profile_, false, artifacts);
    MIRA_CHECK(encoded.has_value());
    return 0;
}

int tool_round_trip_replays_canonical_parts() {
    ConversationFixture fixture;
    const auto arguments = parse_json(R"json({"message": "ping"})json");
    MIRA_CHECK(arguments.has_value());
    fixture.use_provider({
        tool_call_response(fixture.echo_spec(), R"json({"message": "ping"})json"),
        text_response("final answer after the tool"),
    });
    auto loop = fixture.make_loop(ConversationLoopConfig{});
    const auto result = loop.run(fixture.spec_, conversation_context());
    MIRA_CHECK(result.has_value());
    MIRA_CHECK(result.value().outcome == ConversationOutcome::Answered);
    MIRA_CHECK(result.value().answer == "final answer after the tool");
    MIRA_CHECK(result.value().turns.size() == 2);
    MIRA_CHECK(result.value().tool_executions == 1);
    MIRA_CHECK(result.value().turns.front().summary == "tool:echo");
    MIRA_CHECK(result.value().turns.back().summary == "answer");

    // The handler saw exactly the resolved arguments.
    MIRA_CHECK(fixture.seen_arguments().size() == 1);
    MIRA_CHECK(to_json_string(fixture.seen_arguments().front()) ==
               to_json_string(arguments.value()));

    // The first request exposed the tool; the second carried the canonical
    // round trip (assistant call echo + user result) as native parts.
    const auto requests = fixture.provider_->requests();
    MIRA_CHECK(requests.size() == 2);
    MIRA_CHECK(requests.front().tools.size() == 1);
    MIRA_CHECK(requests.front().tools.front().wire_name == "echo");

    const ToolCallPart *call_part = nullptr;
    const ToolResultPart *result_part = nullptr;
    std::optional<ModelRole> call_role;
    std::optional<ModelRole> result_role;
    for (const auto &item : requests[1].input) {
        for (const auto &part : item.content) {
            if (const auto *call = std::get_if<ToolCallPart>(&part)) {
                call_part = call;
                call_role = item.role;
            } else if (const auto *record = std::get_if<ToolResultPart>(&part)) {
                result_part = record;
                result_role = item.role;
            }
        }
    }
    MIRA_CHECK(call_part != nullptr);
    MIRA_CHECK(call_role.has_value() && *call_role == ModelRole::Assistant);
    MIRA_CHECK(call_part->provider_call_id.value == "call-1");
    MIRA_CHECK(call_part->wire_name == "echo");
    MIRA_CHECK(to_json_string(call_part->arguments) == to_json_string(arguments.value()));
    MIRA_CHECK(call_part->arguments_digest == digest_string(to_json_string(arguments.value())));
    MIRA_CHECK(result_part != nullptr);
    MIRA_CHECK(result_role.has_value() && *result_role == ModelRole::User);
    MIRA_CHECK(result_part->provider_call_id.value == "call-1");
    MIRA_CHECK(!result_part->failed);
    const auto *echoed = result_part->result.find("echo");
    MIRA_CHECK(echoed != nullptr);
    MIRA_CHECK(to_json_string(*echoed) == to_json_string(arguments.value()));

    const auto types = session_event_types(*fixture.events_, fixture.spec_.session_id);
    MIRA_CHECK(std::count(types.begin(), types.end(), "ToolExecuted") == 1);
    const auto page = fixture.events_->read({fixture.spec_.session_id, std::nullopt});
    MIRA_CHECK(page);
    for (const auto &event : page.value().events) {
        if (event.payload.type != "ToolExecuted")
            continue;
        MIRA_CHECK(event.payload.data.find("ping") == std::string::npos);
        const auto data = parse_json(event.payload.data);
        const auto *detail = data ? data.value().find("detail") : nullptr;
        MIRA_CHECK(detail && detail->find("has_side_effects") &&
                   detail->find("has_side_effects")->as_boolean() ==
                       fixture.echo_spec().has_side_effects);
        const auto *id = detail->find("operation_id");
        MIRA_CHECK(id && id->as_string() && !id->as_string()->empty());
    }
    MIRA_CHECK(!types.empty() && types.back() == "ConversationSettled");
    return 0;
}

int default_config_routes_against_default_profile_limits() {
    // F2 regression pin: the shipped ConversationLoopConfig defaults must
    // produce requests whose whole-run output envelope (per-turn tokens x
    // turns+recoveries+1) stays under the profile's default output limit, so
    // a plain default-config run routes and answers instead of failing the
    // route query.
    ConversationFixture fixture;
    fixture.use_provider({text_response("routed with defaults")});
    MIRA_CHECK(fixture.profile_->capabilities.limits.max_output_tokens == 16'384);
    auto loop = fixture.make_loop(ConversationLoopConfig{});
    const auto result = loop.run(fixture.spec_, conversation_context());
    MIRA_CHECK(result.has_value());
    MIRA_CHECK(result.value().outcome == ConversationOutcome::Answered);
    MIRA_CHECK(result.value().answer == "routed with defaults");
    MIRA_CHECK(fixture.provider_->requests().size() == 1);
    return 0;
}

int tool_proposals_without_registry_fail_closed() {
    ConversationFixture fixture;
    fixture.use_provider({
        tool_call_response(fixture.echo_spec(), R"json({"message": "ping"})json"),
    });
    auto loop = fixture.make_loop(ConversationLoopConfig{}, /*with_tools=*/false);
    const auto result = loop.run(fixture.spec_, conversation_context());
    MIRA_CHECK(result.has_value());
    MIRA_CHECK(result.value().outcome == ConversationOutcome::Failed);
    // Acceptance (issue #73): the failure names the missing registry, fails
    // on the first model call and spends no recovery budget.
    MIRA_CHECK(result.value().safe_summary.find("tool registry") != std::string::npos);
    MIRA_CHECK(fixture.provider_->requests().size() == 1);
    MIRA_CHECK(result.value().turns.size() == 1);
    MIRA_CHECK(result.value().recoveries == 0);
    // Nothing may execute without a registry.
    MIRA_CHECK(fixture.seen_arguments().empty());
    const auto types = session_event_types(*fixture.events_, fixture.spec_.session_id);
    MIRA_CHECK(std::find(types.begin(), types.end(), "ToolExecuted") == types.end());
    MIRA_CHECK(!types.empty() && types.back() == "ConversationSettled");
    return 0;
}

int tool_execution_budget_is_enforced() {
    ConversationFixture fixture;
    fixture.use_provider({
        tool_call_response(fixture.echo_spec(), R"json({"message": "one"})json", "call-1"),
        tool_call_response(fixture.echo_spec(), R"json({"message": "two"})json", "call-2"),
    });
    ConversationLoopConfig config;
    config.max_tool_executions = 1;
    auto loop = fixture.make_loop(config);
    const auto result = loop.run(fixture.spec_, conversation_context());
    MIRA_CHECK(result.has_value());
    MIRA_CHECK(result.value().outcome == ConversationOutcome::Failed);
    MIRA_CHECK(result.value().safe_summary.find("tool execution budget") != std::string::npos);
    MIRA_CHECK(fixture.seen_arguments().size() == 1);
    return 0;
}

int refusal_fails_closed() {
    ConversationFixture fixture;
    fixture.use_provider({refused_response()});
    auto loop = fixture.make_loop(ConversationLoopConfig{});
    const auto result = loop.run(fixture.spec_, conversation_context());
    MIRA_CHECK(result.has_value());
    MIRA_CHECK(result.value().outcome == ConversationOutcome::Failed);
    MIRA_CHECK(result.value().safe_summary.find("no policy bypass") != std::string::npos);
    MIRA_CHECK(result.value().answer.empty());
    return 0;
}

int terminal_provider_status_never_requests_another_answer() {
    auto failed = text_response("not an answer");
    failed.status = ModelCompletionStatus::Failed;
    for (const auto &terminal : {content_filtered_response(), failed}) {
        ConversationFixture fixture;
        fixture.use_provider({terminal, text_response("never sent")});
        auto loop = fixture.make_loop(ConversationLoopConfig{});
        const auto result = loop.run(fixture.spec_, conversation_context());
        MIRA_CHECK(result && result.value().outcome == ConversationOutcome::Failed);
        const auto expected = terminal.status == ModelCompletionStatus::Failed ? "model call failed"
                                                                               : "no policy bypass";
        MIRA_CHECK(result.value().safe_summary.find(expected) != std::string::npos);
        MIRA_CHECK(result.value().answer.empty() && result.value().recoveries == 0);
        MIRA_CHECK(fixture.provider_->requests().size() == 1);
    }
    return 0;
}

int cancellation_precedes_input_refresh() {
    ConversationFixture fixture;
    fixture.use_provider({text_response("obsolete answer")});
    ConversationLoopConfig config;
    config.max_recoveries = 0;
    auto loop = fixture.make_loop(config);
    std::atomic<bool> cancelled{false};
    fixture.provider_->on_after_response(0, [&] {
        (void)loop.enqueue_user_message("correction");
        cancelled = true;
    });
    auto result = loop.run(fixture.spec_, conversation_context([&] { return cancelled.load(); }));
    MIRA_CHECK(result && result.value().outcome == ConversationOutcome::Cancelled);
    MIRA_CHECK(result.value().recoveries == 0 && result.value().answer.empty());
    MIRA_CHECK(fixture.provider_->requests().size() == 1);
    return 0;
}

int correction_cannot_revive_a_rejected_model_call() {
    for (bool refreshable : {true, false}) {
        ConversationFixture fixture;
        fixture.use_provider({text_response("obsolete answer"), text_response("new answer")});
        std::atomic<bool> revised{false};
        fixture.gateway_->set_context_supplier(
            [&](const ModelRequest &, const OperationContext &) -> Result<ModelContextSnapshot> {
                ModelContextSnapshot snapshot;
                snapshot.current = [&, revision = revised.load()] { return revised == revision; };
                snapshot.refreshable = [refreshable] { return refreshable; };
                return snapshot;
            });
        auto loop = fixture.make_loop(ConversationLoopConfig{});
        fixture.provider_->on_after_response(0, [&] {
            revised = true;
            (void)loop.enqueue_user_message("correction");
        });
        const auto result = loop.run(fixture.spec_, conversation_context());
        MIRA_CHECK(result &&
                   result.value().outcome == (refreshable ? ConversationOutcome::Answered
                                                          : ConversationOutcome::Cancelled));
        MIRA_CHECK(result.value().answer == (refreshable ? "new answer" : ""));
        MIRA_CHECK(result.value().recoveries == (refreshable ? 1U : 0U));
        MIRA_CHECK(fixture.provider_->requests().size() == (refreshable ? 2U : 1U));
    }
    return 0;
}

int pre_cancelled_context_settles_cancelled() {
    ConversationFixture fixture;
    fixture.use_provider({text_response("never sent")});
    auto loop = fixture.make_loop(ConversationLoopConfig{});
    const auto result = loop.run(fixture.spec_, conversation_context([] { return true; }));
    MIRA_CHECK(result.has_value());
    MIRA_CHECK(result.value().outcome == ConversationOutcome::Cancelled);
    // Cancellation trips before any model call leaves the loop.
    MIRA_CHECK(fixture.provider_->requests().empty());
    const auto types = session_event_types(*fixture.events_, fixture.spec_.session_id);
    MIRA_CHECK(!types.empty() && types.back() == "ConversationSettled");
    return 0;
}

int admission_rejection_settles_cancelled() {
    ConversationFixture fixture;
    fixture.use_provider({text_response("never admitted")});
    ConversationLoop loop(*fixture.gateway_, ConversationLoopConfig{});
    // No admission activation: the gateway rejects the request as cancelled
    // (unadmitted epoch == takeover/cancel semantics) before dispatch.
    const auto result = loop.run(fixture.spec_, conversation_context());
    MIRA_CHECK(result.has_value());
    MIRA_CHECK(result.value().outcome == ConversationOutcome::Cancelled);
    MIRA_CHECK(fixture.provider_->requests().empty());
    return 0;
}

int empty_answer_recovers_then_fails_closed() {
    ConversationFixture fixture;
    fixture.use_provider({text_response(""), text_response("")});
    ConversationLoopConfig config;
    config.max_recoveries = 1;
    auto loop = fixture.make_loop(config);
    const auto result = loop.run(fixture.spec_, conversation_context());
    MIRA_CHECK(result.has_value());
    MIRA_CHECK(result.value().outcome == ConversationOutcome::Failed);
    MIRA_CHECK(result.value().recoveries == 1);
    MIRA_CHECK(result.value().turns.size() == 2);
    MIRA_CHECK(result.value().safe_summary.find("no answer text") != std::string::npos);
    // The recovery retry carried explicit feedback asking for text.
    const auto second_text = fixture.provider_->request_text(1);
    MIRA_CHECK(second_text.find("The previous reply carried no answer text") != std::string::npos);
    return 0;
}

int truncated_reply_recovers_with_short_answer_guidance() {
    // An incomplete reply (status Incomplete, no text, no reported reason)
    // must not be recovered with the generic "answer with text" feedback: the
    // model would produce the same long output and truncate again. The retry
    // asks for concise plain text instead, and a short answer settles the
    // loop. DEC-066: the guidance names no cause the provider did not report
    // - it says the reply did not complete, not that it hit a token limit.
    ConversationFixture fixture;
    ModelResponse truncated;
    truncated.contract_version = SchemaVersion{1, 0};
    truncated.status = ModelCompletionStatus::Incomplete;
    truncated.usage.input_tokens = 10;
    truncated.usage.output_tokens = 5;
    truncated.usage.quality = UsageQuality::ProviderReported;
    fixture.use_provider({truncated, text_response("已打开最推荐的美食视频。")});
    ConversationLoopConfig config;
    config.max_recoveries = 1;
    auto loop = fixture.make_loop(config);
    const auto result = loop.run(fixture.spec_, conversation_context());
    MIRA_CHECK(result.has_value());
    MIRA_CHECK(result.value().outcome == ConversationOutcome::Answered);
    MIRA_CHECK(result.value().recoveries == 1);
    MIRA_CHECK(result.value().turns.size() == 2);
    const auto second_text = fixture.provider_->request_text(1);
    MIRA_CHECK(second_text.find("did not complete") != std::string::npos);
    MIRA_CHECK(second_text.find("output-token limit") == std::string::npos);
    MIRA_CHECK(second_text.find("concise plain-text") != std::string::npos);
    return 0;
}

int turn_budget_exhaustion_settles_max_turns() {
    ConversationFixture fixture;
    fixture.use_provider({
        tool_call_response(fixture.echo_spec(), R"json({"message": "one"})json", "call-1"),
        tool_call_response(fixture.echo_spec(), R"json({"message": "two"})json", "call-2"),
    });
    ConversationLoopConfig config;
    config.max_turns = 2;
    auto loop = fixture.make_loop(config);
    const auto result = loop.run(fixture.spec_, conversation_context());
    MIRA_CHECK(result.has_value());
    MIRA_CHECK(result.value().outcome == ConversationOutcome::MaxTurns);
    MIRA_CHECK(result.value().turns.size() == 2);
    MIRA_CHECK(result.value().safe_summary.find("turn budget exhausted") != std::string::npos);
    MIRA_CHECK(fixture.seen_arguments().size() == 2);
    return 0;
}

int text_only_turn_budget_exhaustion_settles_max_turns() {
    ConversationFixture fixture;
    // Two empty answers burn both recoveries inside two turns; the turn
    // budget then expires before a terminal answer (text-only variant that
    // does not depend on the tool round-trip path).
    fixture.use_provider({text_response(""), text_response("")});
    ConversationLoopConfig config;
    config.max_turns = 2;
    auto loop = fixture.make_loop(config);
    const auto result = loop.run(fixture.spec_, conversation_context());
    MIRA_CHECK(result.has_value());
    MIRA_CHECK(result.value().outcome == ConversationOutcome::MaxTurns);
    MIRA_CHECK(result.value().turns.size() == 2);
    MIRA_CHECK(result.value().recoveries == 2);
    MIRA_CHECK(result.value().safe_summary.find("turn budget exhausted") != std::string::npos);
    return 0;
}

int empty_goal_is_rejected() {
    ConversationFixture fixture;
    fixture.use_provider({text_response("unused")});
    auto loop = fixture.make_loop(ConversationLoopConfig{});
    auto spec = fixture.spec_;
    spec.goal.clear();
    const auto result = loop.run(spec, conversation_context());
    MIRA_CHECK(!result.has_value());
    MIRA_CHECK(result.error().code == ErrorCode::InvalidArgument);
    MIRA_CHECK(fixture.provider_->requests().empty());
    return 0;
}

int no_loop_retry_without_unsent_evidence() {
    for (auto code : {ModelDomainCode::RateLimited, ModelDomainCode::ProviderOverloaded,
                      ModelDomainCode::TransportFailed}) {
        ConversationFixture fixture;
        fixture.use_flaky_provider({make_model_error(code, "no trace", true)},
                                   {text_response("must not run")});
        auto loop = fixture.make_loop(ConversationLoopConfig{});
        const auto result = loop.run(fixture.spec_, conversation_context());
        MIRA_CHECK(result && result.value().outcome == ConversationOutcome::Failed);
        MIRA_CHECK(result.value().recoveries == 0 && fixture.flaky_infer_calls() == 1);
        MIRA_CHECK(result.value().safe_summary.find("model call failed") != std::string::npos);
    }
    return 0;
}

int gateway_give_up_is_final() {
    ModelGatewayConfig gateway_config;
    gateway_config.retry_budget.max_attempts = 1;
    ConversationFixture fixture(ProtocolDialect::OpenAIResponsesV1, gateway_config);
    fixture.use_flaky_provider({make_model_error(ModelDomainCode::ModelDeadlineExceeded,
                                                 "network stage deadline", true, std::nullopt)},
                               {text_response("deadline recovered answer")});
    auto loop = fixture.make_loop(ConversationLoopConfig{});
    const auto result = loop.run(fixture.spec_, conversation_context());
    MIRA_CHECK(result.has_value());
    MIRA_CHECK(result.value().outcome == ConversationOutcome::Failed);
    MIRA_CHECK(result.value().recoveries == 0 && fixture.flaky_infer_calls() == 1);
    return 0;
}

int non_retryable_deadline_failure_fails_closed() {
    // Without the retryable hint the same deadline code stays terminal: no
    // recovery is spent and exactly one request leaves.
    ConversationFixture fixture;
    fixture.use_flaky_provider({make_model_error(ModelDomainCode::ModelDeadlineExceeded,
                                                 "total deadline", false, std::nullopt)},
                               {text_response("never reached")});
    auto loop = fixture.make_loop(ConversationLoopConfig{});
    const auto result = loop.run(fixture.spec_, conversation_context());
    MIRA_CHECK(result.has_value());
    MIRA_CHECK(result.value().outcome == ConversationOutcome::Failed);
    MIRA_CHECK(result.value().recoveries == 0);
    MIRA_CHECK(fixture.flaky_infer_calls() == 1);
    MIRA_CHECK(result.value().safe_summary.find("model call failed") != std::string::npos);
    return 0;
}

// ---------------------------------------------------------------------------
// parse_decision Text-mode semantics (DEC-047)
// ---------------------------------------------------------------------------

[[nodiscard]] ModelRequest parse_probe_request(OutputMode mode) {
    ModelRequest request;
    request.contract_version = SchemaVersion{1, 0};
    request.request_id = ModelRequestId::generate();
    request.operation_id = OperationId::generate();
    request.task_id = TaskId::generate();
    request.profile_id = ModelProfileId::generate();
    ModelInputItem system_item;
    system_item.role = ModelRole::System;
    TextPart system_text;
    system_text.text = "answer briefly";
    system_item.content.emplace_back(std::move(system_text));
    request.input.push_back(std::move(system_item));
    request.output_contract.mode = mode;
    request.data_policy.store = false;
    return request;
}

[[nodiscard]] ModelResponse tool_call_output_response(bool with_commentary) {
    ModelResponse response;
    response.contract_version = SchemaVersion{1, 0};
    response.status = ModelCompletionStatus::Completed;
    ToolCallOutput call;
    call.provider_call_id = ProviderToolCallId{"call-1"};
    call.tool_id = ToolId::generate();
    call.provider_name = "echo";
    call.arguments = parse_json(R"json({"message": "hi"})json").value();
    call.arguments_digest = digest_string(to_json_string(call.arguments));
    response.output.emplace_back(std::move(call));
    if (with_commentary) {
        MessageOutput note;
        note.role = ModelRole::Assistant;
        OutputTextPart text;
        text.text = "let me check with a tool first";
        note.content.emplace_back(std::move(text));
        response.output.emplace_back(std::move(note));
    }
    return response;
}

int text_mode_tool_calls_parse_as_proposals() {
    // Text mode: a completed tool call is a proposal batch, not an ambiguity.
    const auto request = parse_probe_request(OutputMode::Text);
    auto plain = parse_decision(request, tool_call_output_response(false));
    MIRA_CHECK(plain.outcome == DecisionParseOutcome::ToolProposals);

    // Commentary text alongside the call does not make it terminal; the call
    // still wins (DEC-047).
    auto commented = parse_decision(request, tool_call_output_response(true));
    MIRA_CHECK(commented.outcome == DecisionParseOutcome::ToolProposals);

    // Regression guard: structured modes keep mixing ambiguous.
    auto strict = parse_probe_request(OutputMode::StrictJsonSchema);
    strict.output_contract.schema_id = SchemaId::generate();
    strict.output_contract.schema = JsonSchema{parse_json(R"json({
        "type": "object",
        "properties": {"action": {"type": "string"}},
        "required": ["action"],
        "additionalProperties": false
    })json")
                                                   .value()};
    strict.output_contract.canonical_schema_digest =
        canonical_json_digest(strict.output_contract.schema.root);
    auto mixed = parse_decision(strict, tool_call_output_response(true));
    MIRA_CHECK(mixed.outcome == DecisionParseOutcome::Ambiguous);
    return 0;
}

// ---------------------------------------------------------------------------
// Canonical tool part contracts
// ---------------------------------------------------------------------------

struct SampleToolRound final {
    ToolProposal proposal;
    ToolExecutionRecord record;
    ModelInputItem call_item;
    ModelInputItem result_item;
};

[[nodiscard]] SampleToolRound make_sample_round() {
    SampleToolRound round;
    round.proposal.provider_call_id = ProviderToolCallId{"call-9"};
    round.proposal.tool_id = ToolId::generate();
    round.proposal.wire_name = "echo";
    round.proposal.arguments = parse_json(R"json({"message": "ping"})json").value();
    round.proposal.arguments_digest = digest_string(to_json_string(round.proposal.arguments));

    round.record.provider_call_id = round.proposal.provider_call_id;
    round.record.tool_id = round.proposal.tool_id;
    round.record.result = JsonValue(JsonValue::Object{{"echo", round.proposal.arguments}});

    round.call_item = make_tool_call_item(round.proposal);
    round.result_item = make_tool_result_item(round.record);
    return round;
}

[[nodiscard]] ModelRequest request_with_tool_round(const SampleToolRound &round) {
    ModelRequest request;
    request.contract_version = SchemaVersion{1, 0};
    request.request_id = ModelRequestId::generate();
    request.operation_id = OperationId::generate();
    request.task_id = TaskId::generate();
    request.profile_id = ModelProfileId::generate();
    ModelInputItem system_item;
    system_item.role = ModelRole::System;
    TextPart system_text;
    system_text.text = "answer briefly";
    system_item.content.emplace_back(std::move(system_text));
    ModelInputItem user_item;
    user_item.role = ModelRole::User;
    TextPart user_text;
    user_text.text = "hello";
    user_item.content.emplace_back(std::move(user_text));
    request.input = {std::move(system_item), std::move(user_item), round.call_item,
                     round.result_item};
    request.output_contract.mode = OutputMode::Text;
    request.data_policy.store = false;
    return request;
}

int canonical_tool_item_builders_and_validation() {
    const auto round = make_sample_round();

    MIRA_CHECK(round.call_item.role == ModelRole::Assistant);
    MIRA_CHECK(round.call_item.provenance.source == "mira.tool-call-echo.v1");
    MIRA_CHECK(round.call_item.content.size() == 1);
    const auto *call = std::get_if<ToolCallPart>(&round.call_item.content.front());
    MIRA_CHECK(call != nullptr);
    MIRA_CHECK(call->provider_call_id.value == "call-9");
    MIRA_CHECK(call->wire_name == "echo");
    MIRA_CHECK(to_json_string(call->arguments) == to_json_string(round.proposal.arguments));
    MIRA_CHECK(call->arguments_digest == round.proposal.arguments_digest);

    MIRA_CHECK(round.result_item.role == ModelRole::User);
    MIRA_CHECK(round.result_item.provenance.source == "mira.tool-result.v1");
    MIRA_CHECK(round.result_item.content.size() == 1);
    const auto *record = std::get_if<ToolResultPart>(&round.result_item.content.front());
    MIRA_CHECK(record != nullptr);
    MIRA_CHECK(record->provider_call_id.value == "call-9");
    MIRA_CHECK(record->tool_id == round.proposal.tool_id);
    MIRA_CHECK(to_json_string(record->result) == to_json_string(round.record.result));
    MIRA_CHECK(!record->failed);

    // The well-formed round trip passes request validation.
    auto request = request_with_tool_round(round);
    MIRA_CHECK(validate_model_request(request).has_value());

    // Arguments digest mismatch fails closed.
    auto mismatched = request;
    {
        auto &item = mismatched.input[2];
        auto *part = std::get_if<ToolCallPart>(&item.content.front());
        MIRA_CHECK(part != nullptr);
        part->arguments = parse_json(R"json({"message": "tampered"})json").value();
    }
    MIRA_CHECK(!validate_model_request(mismatched).has_value());

    // Empty call id / wire name fail closed.
    auto empty_id = request;
    {
        auto *part = std::get_if<ToolCallPart>(&empty_id.input[2].content.front());
        part->provider_call_id = ProviderToolCallId{};
    }
    MIRA_CHECK(!validate_model_request(empty_id).has_value());

    // Failed results must carry a bounded safe summary.
    auto failed_without_summary = request;
    {
        auto *part = std::get_if<ToolResultPart>(&failed_without_summary.input[3].content.front());
        part->failed = true;
    }
    MIRA_CHECK(!validate_model_request(failed_without_summary).has_value());

    auto oversize_summary = request;
    {
        auto *part = std::get_if<ToolResultPart>(&oversize_summary.input[3].content.front());
        part->failed = true;
        part->safe_error_summary = std::string(2049, 'x');
    }
    MIRA_CHECK(!validate_model_request(oversize_summary).has_value());

    // Results without an artifact reference stay under the inline limit.
    auto oversize_result = request;
    {
        auto *part = std::get_if<ToolResultPart>(&oversize_result.input[3].content.front());
        JsonValue::Array bulky;
        for (int index = 0; index < 20000; ++index) {
            bulky.emplace_back(std::string(64, 'x'));
        }
        part->result = JsonValue(std::move(bulky));
    }
    MIRA_CHECK(!validate_model_request(oversize_result).has_value());
    return 0;
}

int tool_part_json_round_trip() {
    const auto round = make_sample_round();
    const auto request = request_with_tool_round(round);

    const auto json = model_request_to_json(request);
    auto parsed = parse_json(to_json_string(json));
    MIRA_CHECK(parsed.has_value());
    auto restored = model_request_from_json(parsed.value());
    MIRA_CHECK(restored.has_value());
    MIRA_CHECK(restored.value().input.size() == request.input.size());

    const auto &call_out = restored.value().input[2];
    MIRA_CHECK(call_out.role == ModelRole::Assistant);
    MIRA_CHECK(call_out.provenance.source == "mira.tool-call-echo.v1");
    const auto *call = std::get_if<ToolCallPart>(&call_out.content.front());
    MIRA_CHECK(call != nullptr);
    MIRA_CHECK(call->provider_call_id.value == "call-9");
    MIRA_CHECK(call->wire_name == "echo");
    MIRA_CHECK(to_json_string(call->arguments) == to_json_string(round.proposal.arguments));
    MIRA_CHECK(call->arguments_digest == round.proposal.arguments_digest);

    const auto &result_out = restored.value().input[3];
    MIRA_CHECK(result_out.role == ModelRole::User);
    MIRA_CHECK(result_out.provenance.source == "mira.tool-result.v1");
    const auto *record = std::get_if<ToolResultPart>(&result_out.content.front());
    MIRA_CHECK(record != nullptr);
    MIRA_CHECK(record->provider_call_id.value == "call-9");
    MIRA_CHECK(record->tool_id == round.proposal.tool_id);
    MIRA_CHECK(to_json_string(record->result) == to_json_string(round.record.result));
    MIRA_CHECK(record->failed == round.record.failed);
    MIRA_CHECK(record->safe_error_summary == round.record.safe_error_summary);

    // The canonical prompt digest covers the new parts and is stable.
    std::vector<ModelInputItem> without_round(request.input.begin(), request.input.begin() + 2);
    MIRA_CHECK(prompt_digest(request.input) != prompt_digest(without_round));
    MIRA_CHECK(prompt_digest(request.input) == prompt_digest(request.input));
    return 0;
}

int dialects_encode_tool_round_trip_and_reject_mixing() {
    const auto round = make_sample_round();
    auto request = request_with_tool_round(round);

    NullArtifactSource artifacts;
    ResponsesV1Mapper responses;
    ChatCompletionsV1Mapper chat;

    const auto responses_profile = std::make_shared<ModelProfile>(
        make_profile(ProtocolDialect::OpenAIResponsesV1, "https://api.test"));
    const auto chat_profile = std::make_shared<ModelProfile>(
        make_profile(ProtocolDialect::OpenAIChatCompletionsV1, "https://api.test"));

    // Responses dialect: native function_call / function_call_output items.
    auto wire = responses.encode_request(request, *responses_profile, false, artifacts);
    MIRA_CHECK(wire.has_value());
    const auto *input_array = wire.value().find("input");
    MIRA_CHECK(input_array != nullptr && input_array->is_array() &&
               input_array->as_array() != nullptr);
    const JsonValue *call_wire = nullptr;
    const JsonValue *output_wire = nullptr;
    for (const auto &element : *input_array->as_array()) {
        const auto *type = element.find("type");
        if (type == nullptr || !type->is_string()) {
            continue;
        }
        if (*type->as_string() == "function_call") {
            call_wire = &element;
        } else if (*type->as_string() == "function_call_output") {
            output_wire = &element;
        }
    }
    MIRA_CHECK(call_wire != nullptr);
    MIRA_CHECK(call_wire->find("call_id") != nullptr &&
               call_wire->find("call_id")->as_string() != nullptr &&
               *call_wire->find("call_id")->as_string() == "call-9");
    MIRA_CHECK(call_wire->find("name") != nullptr &&
               *call_wire->find("name")->as_string() == "echo");
    MIRA_CHECK(call_wire->find("arguments") != nullptr &&
               *call_wire->find("arguments")->as_string() ==
                   to_json_string(round.proposal.arguments));
    MIRA_CHECK(output_wire != nullptr);
    MIRA_CHECK(output_wire->find("call_id") != nullptr &&
               *output_wire->find("call_id")->as_string() == "call-9");
    MIRA_CHECK(output_wire->find("output") != nullptr &&
               output_wire->find("output")->as_string() != nullptr);
    const auto envelope = parse_json(*output_wire->find("output")->as_string());
    MIRA_CHECK(envelope.has_value());
    const auto *status = envelope.value().find("status");
    MIRA_CHECK(status != nullptr && status->is_string() && *status->as_string() == "ok");
    const auto *result_value = envelope.value().find("result");
    MIRA_CHECK(result_value != nullptr);
    MIRA_CHECK(to_json_string(*result_value) == to_json_string(round.record.result));

    // Chat Completions dialect: assistant tool_calls + tool role messages.
    auto chat_wire = chat.encode_request(request, *chat_profile, false, artifacts);
    MIRA_CHECK(chat_wire.has_value());
    const auto *messages = chat_wire.value().find("messages");
    MIRA_CHECK(messages != nullptr && messages->is_array() && messages->as_array() != nullptr);
    const JsonValue *assistant_wire = nullptr;
    const JsonValue *tool_wire = nullptr;
    for (const auto &element : *messages->as_array()) {
        const auto *role = element.find("role");
        if (role == nullptr || !role->is_string()) {
            continue;
        }
        if (*role->as_string() == "assistant" && element.find("tool_calls") != nullptr) {
            assistant_wire = &element;
        } else if (*role->as_string() == "tool") {
            tool_wire = &element;
        }
    }
    MIRA_CHECK(assistant_wire != nullptr);
    MIRA_CHECK(assistant_wire->find("content") != nullptr &&
               !assistant_wire->find("content")->is_string());
    const auto *tool_calls = assistant_wire->find("tool_calls");
    MIRA_CHECK(tool_calls != nullptr && tool_calls->is_array() &&
               tool_calls->as_array() != nullptr && tool_calls->as_array()->size() == 1);
    const auto &entry = tool_calls->as_array()->front();
    MIRA_CHECK(entry.find("id") != nullptr && *entry.find("id")->as_string() == "call-9");
    MIRA_CHECK(entry.find("type") != nullptr && *entry.find("type")->as_string() == "function");
    const auto *function = entry.find("function");
    MIRA_CHECK(function != nullptr);
    MIRA_CHECK(function->find("name") != nullptr && *function->find("name")->as_string() == "echo");
    MIRA_CHECK(function->find("arguments") != nullptr &&
               *function->find("arguments")->as_string() ==
                   to_json_string(round.proposal.arguments));
    MIRA_CHECK(tool_wire != nullptr);
    MIRA_CHECK(tool_wire->find("tool_call_id") != nullptr &&
               *tool_wire->find("tool_call_id")->as_string() == "call-9");
    MIRA_CHECK(tool_wire->find("content") != nullptr &&
               tool_wire->find("content")->as_string() != nullptr);
    const auto chat_envelope = parse_json(*tool_wire->find("content")->as_string());
    MIRA_CHECK(chat_envelope.has_value());
    const auto *chat_status = chat_envelope.value().find("status");
    MIRA_CHECK(chat_status != nullptr && *chat_status->as_string() == "ok");
    const auto *chat_result = chat_envelope.value().find("result");
    MIRA_CHECK(chat_result != nullptr);
    MIRA_CHECK(to_json_string(*chat_result) == to_json_string(round.record.result));

    // Mixed items (tool part next to text) fail closed in both dialects.
    ModelInputItem mixed_item;
    mixed_item.role = ModelRole::Assistant;
    mixed_item.content.emplace_back(round.call_item.content.front());
    TextPart stray;
    stray.text = "mixed in";
    mixed_item.content.emplace_back(std::move(stray));
    auto mixed_request = request;
    mixed_request.input.push_back(mixed_item);
    auto mixed_responses =
        responses.encode_request(mixed_request, *responses_profile, false, artifacts);
    MIRA_CHECK(!mixed_responses.has_value());
    MIRA_CHECK(mixed_responses.error().domain == "mira.model");
    MIRA_CHECK(mixed_responses.error().code == ErrorCode::InvalidArgument);
    auto mixed_chat = chat.encode_request(mixed_request, *chat_profile, false, artifacts);
    MIRA_CHECK(!mixed_chat.has_value());

    // Profiles without the function-tools capability fail closed too.
    auto no_tools_profile = std::make_shared<ModelProfile>(*responses_profile);
    no_tools_profile->capabilities.function_tools =
        CapabilityFlag{false, CapabilityEvidence::Configured, ""};
    auto denied = responses.encode_request(request, *no_tools_profile, false, artifacts);
    MIRA_CHECK(!denied.has_value());
    MIRA_CHECK(denied.error().code == ErrorCode::UnsupportedCapability);
    return 0;
}

} // namespace

int truncated_text_continues_from_the_cut() {
    ConversationFixture fixture;
    fixture.use_provider(
        {incomplete_response(IncompleteReason::MaxOutputTokens, "partial answer so far"),
         text_response("and now the remainder.")});
    auto loop = fixture.make_loop(ConversationLoopConfig{});
    const auto result = loop.run(fixture.spec_, conversation_context());
    MIRA_CHECK(result.has_value());
    MIRA_CHECK(result.value().outcome == ConversationOutcome::Answered);
    MIRA_CHECK(result.value().recoveries == 0);
    MIRA_CHECK(result.value().output_continuations == 1);
    const auto second_text = fixture.provider_->request_text(1);
    MIRA_CHECK(second_text.find("partial answer so far") != std::string::npos);
    // DEC-088: the continuation feedback anchors at the cut so the model
    // resumes the exact tail. The whole partial text fits the anchor window.
    MIRA_CHECK(second_text.find("Continue from: \"partial answer so far\"") != std::string::npos);
    return 0;
}

// The anchor is cut from raw bytes; on multi-byte scripts the slice can land
// inside a code point. The feedback must carry valid UTF-8 only - dangling
// continuation bytes are dropped, never shipped to the provider.
int multibyte_anchor_stays_valid_utf8() {
    // 20 three-byte code points push the anchor window deep into a valid CJK
    // run, so the raw byte slice starts mid code point.
    std::string head;
    for (int i = 0; i < 20; ++i) {
        head += "甲";
    }
    head += "桌面自动化说明文档";
    ConversationFixture fixture;
    fixture.use_provider(
        {incomplete_response(IncompleteReason::MaxOutputTokens, head), text_response("remainder")});
    auto loop = fixture.make_loop(ConversationLoopConfig{});
    const auto result = loop.run(fixture.spec_, conversation_context());
    MIRA_CHECK(result.has_value());
    MIRA_CHECK(result.value().outcome == ConversationOutcome::Answered);
    const auto second_text = fixture.provider_->request_text(1);
    const auto anchor_at = second_text.find("Continue from: \"");
    MIRA_CHECK(anchor_at != std::string::npos);
    const std::string anchor = second_text.substr(anchor_at + strlen("Continue from: \""));
    MIRA_CHECK(!anchor.empty());
    // No dangling continuation byte may lead the anchor (0x80..0xBF).
    MIRA_CHECK((static_cast<unsigned char>(anchor.front()) & 0xC0) != 0x80);
    // The final code points of the tail survive the cut unharmed.
    MIRA_CHECK(second_text.find("文档") != std::string::npos);
    return 0;
}

int tool_call_cutoff_discarded_without_execution() {
    ConversationFixture fixture;
    ToolCallOutput cut;
    cut.provider_call_id = ProviderToolCallId{"cut-call"};
    cut.tool_id = fixture.echo_spec().tool_id;
    cut.provider_name = fixture.echo_spec().wire_name;
    cut.arguments = parse_json(R"json({"message": "tru"})json").value();
    fixture.use_provider(
        {incomplete_response(IncompleteReason::MaxOutputTokens, "", std::move(cut)),
         text_response("answered directly instead.")});
    auto loop = fixture.make_loop(ConversationLoopConfig{});
    const auto result = loop.run(fixture.spec_, conversation_context());
    MIRA_CHECK(result.has_value());
    MIRA_CHECK(result.value().outcome == ConversationOutcome::Answered);
    MIRA_CHECK(result.value().tool_executions == 0);
    MIRA_CHECK(fixture.seen_arguments().empty());
    MIRA_CHECK(result.value().output_continuations == 1);
    const auto second_text = fixture.provider_->request_text(1);
    MIRA_CHECK(second_text.find("discarded and NOT executed") != std::string::npos);
    return 0;
}

int deliberation_only_truncation_asks_for_short_text() {
    ConversationFixture fixture;
    fixture.use_provider({incomplete_response(IncompleteReason::MaxOutputTokens, ""),
                          text_response("blocked: screen sharing not authorized.")});
    auto loop = fixture.make_loop(ConversationLoopConfig{});
    const auto result = loop.run(fixture.spec_, conversation_context());
    MIRA_CHECK(result.has_value());
    MIRA_CHECK(result.value().outcome == ConversationOutcome::Answered);
    MIRA_CHECK(result.value().recoveries == 0);
    MIRA_CHECK(result.value().output_continuations == 1);
    const auto second_text = fixture.provider_->request_text(1);
    MIRA_CHECK(second_text.find("Skip lengthy deliberation") != std::string::npos);
    return 0;
}

int continuation_budget_exhaustion_settles_output_limit() {
    ConversationFixture fixture;
    fixture.use_provider({incomplete_response(IncompleteReason::MaxOutputTokens, ""),
                          incomplete_response(IncompleteReason::MaxOutputTokens, ""),
                          incomplete_response(IncompleteReason::MaxOutputTokens, "")});
    auto loop = fixture.make_loop(ConversationLoopConfig{});
    const auto result = loop.run(fixture.spec_, conversation_context());
    MIRA_CHECK(result.has_value());
    MIRA_CHECK(result.value().outcome == ConversationOutcome::Failed);
    MIRA_CHECK(result.value().output_continuations == 2);
    MIRA_CHECK(result.value().safe_summary.find("output-limit continuation budget exhausted") !=
               std::string::npos);
    // DEC-065: the terminal truncation reason is a structured fact, not a
    // text anchor (the full matrix lives in m3_conversation_truncation_test).
    MIRA_CHECK(result.value().terminal_incomplete_reason == IncompleteReason::MaxOutputTokens);
    return 0;
}

int main() {
    MIRA_CHECK(cancellation_precedes_input_refresh() == 0);
    MIRA_CHECK(correction_cannot_revive_a_rejected_model_call() == 0);
    if (const int code = stream_failure_never_triggers_implicit_replay(); code != 0)
        return code;
    if (signed_thinking_replayed_before_tool_results())
        return 1;
    if (chat_reasoning_stays_observability_only_in_tool_rounds())
        return 1;
    if (auto status = conversation_stream_options_are_forwarded())
        return status;
    if (const int code = plain_text_answer_settles_immediately(); code != 0) {
        return code;
    }
    if (const int code = default_config_routes_against_default_profile_limits(); code != 0) {
        return code;
    }
    if (const int code = tool_round_trip_replays_canonical_parts(); code != 0) {
        return code;
    }
    if (const int code = tool_proposals_without_registry_fail_closed(); code != 0) {
        return code;
    }
    if (const int code = tool_execution_budget_is_enforced(); code != 0) {
        return code;
    }
    if (const int code = refusal_fails_closed(); code != 0) {
        return code;
    }
    if (const int code = terminal_provider_status_never_requests_another_answer(); code != 0) {
        return code;
    }
    if (const int code = pre_cancelled_context_settles_cancelled(); code != 0) {
        return code;
    }
    if (const int code = admission_rejection_settles_cancelled(); code != 0) {
        return code;
    }
    if (const int code = empty_answer_recovers_then_fails_closed(); code != 0) {
        return code;
    }
    if (const int code = truncated_text_continues_from_the_cut(); code != 0) {
        return code;
    }
    if (const int code = multibyte_anchor_stays_valid_utf8(); code != 0) {
        return code;
    }
    if (const int code = tool_call_cutoff_discarded_without_execution(); code != 0) {
        return code;
    }
    if (const int code = deliberation_only_truncation_asks_for_short_text(); code != 0) {
        return code;
    }
    if (const int code = continuation_budget_exhaustion_settles_output_limit(); code != 0) {
        return code;
    }
    if (const int code = truncated_reply_recovers_with_short_answer_guidance(); code != 0) {
        return code;
    }
    if (const int code = text_only_turn_budget_exhaustion_settles_max_turns(); code != 0) {
        return code;
    }
    if (const int code = turn_budget_exhaustion_settles_max_turns(); code != 0) {
        return code;
    }
    if (const int code = empty_goal_is_rejected(); code != 0) {
        return code;
    }
    if (const int code = no_loop_retry_without_unsent_evidence(); code != 0) {
        return code;
    }
    if (const int code = gateway_give_up_is_final(); code != 0) {
        return code;
    }
    if (const int code = non_retryable_deadline_failure_fails_closed(); code != 0) {
        return code;
    }
    if (const int code = text_mode_tool_calls_parse_as_proposals(); code != 0) {
        return code;
    }
    if (const int code = canonical_tool_item_builders_and_validation(); code != 0) {
        return code;
    }
    if (const int code = tool_part_json_round_trip(); code != 0) {
        return code;
    }
    return dialects_encode_tool_round_trip_and_reject_mixing();
}
