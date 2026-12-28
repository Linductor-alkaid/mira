#include "support/action_dispatch_support.hpp"
// AgentLoop tool closure and user-message tests (DEC-015, DEC-016, issue #8).
// The recording provider serves canonical ModelResponses so the assertions
// see exactly what the model saw, including tool exposure and fed-back results.

#include "support/harness_support.hpp"

#include "support/test.hpp"

#include <mira/adapters/simulator/simulator_environment.hpp>
#include <mira/agent_loop.hpp>
#include <mira/conversation_log.hpp>
#include <mira/event_store.hpp>
#include <mira/model_gateway.hpp>
#include <mira/tool_executor.hpp>

#include <kairo/executor.hpp>

#include <atomic>
#include <memory>
#include <string>
#include <vector>

namespace {

using namespace mira;
using namespace mira::adapters::simulator;
using namespace mira::testing;

class ToolLoopFixture final {
  public:
    ToolLoopFixture() {
        kairo::ExecutorConfig executor_config;
        executor_config.min_threads = 2;
        executor_config.max_threads = 2;
        executor_config.queue_capacity = 32;
        executor_.initialize(executor_config);
        environment_ = std::make_shared<SimulatorEnvironment>(SimulatorSetup::single_display());
        profile_ = std::make_shared<ModelProfile>(
            make_profile(ProtocolDialect::OpenAIResponsesV1, "https://api.test"));
        router_.register_profile(profile_);
        gateway_ = std::make_unique<ModelGateway>(executor_, router_, nullptr, PriceTable{},
                                                  ModelGatewayConfig{});
        admission_ = std::make_shared<SimpleAdmissionGate>();
        gateway_->set_admission_gate(admission_);

        const auto registration = make_wait_tool();
        wait_spec_ = registration.spec;
        (void)registry_->register_tool(registration.spec, registration.handler);

        spec_.task_id = TaskId::generate();
        spec_.session_id = SessionId::generate();
        spec_.task_epoch = 1;
        spec_.profile_id = profile_->id;
        spec_.goal = "send the daily report";
    }

    ~ToolLoopFixture() { (void)executor_.shutdown(true); }

    void use_provider(std::vector<ModelResponse> script) {
        provider_ = std::make_shared<RecordingProvider>(profile_, std::move(script));
        gateway_->register_provider(provider_);
    }

    [[nodiscard]] std::unique_ptr<AgentLoop> make_loop(const AgentLoopConfig &config,
                                                       bool with_tools = true) {
        auto loop = std::make_unique<AgentLoop>(environment_, *gateway_, config);
        loop->set_event_store(events_, runtime_, spec_.session_id);
        wire_scripted_action_dispatch(*loop, spec_.session_id, events_, runtime_);
        if (with_tools) {
            loop->set_tool_registry(registry_);
        }
        admission_->activate(spec_.task_id, spec_.task_epoch);
        return loop;
    }

    kairo::Executor executor_;
    std::shared_ptr<SimulatorEnvironment> environment_;
    std::shared_ptr<ModelProfile> profile_;
    ModelRouter router_;
    std::unique_ptr<ModelGateway> gateway_;
    std::shared_ptr<SimpleAdmissionGate> admission_;
    std::shared_ptr<RecordingProvider> provider_;
    std::shared_ptr<BuiltinToolRegistry> registry_ = std::make_shared<BuiltinToolRegistry>();
    BuiltinToolSpec wait_spec_;
    std::shared_ptr<MemoryEventStore> events_ = std::make_shared<MemoryEventStore>();
    RuntimeId runtime_ = RuntimeId::generate();
    AgentLoopSpec spec_;

    [[nodiscard]] const BuiltinToolSpec &wait_spec() const { return wait_spec_; }
};

int repair_failure_does_not_restart_reasoning() {
    enum class Failure { Gateway, Refusal, Filter };
    for (auto failure : {Failure::Gateway, Failure::Refusal, Failure::Filter}) {
        ToolLoopFixture fixture;
        std::vector<ModelResponse> script{text_response(R"({"action":"detonate","reason":"bad"})")};
        // An exhausted script returns a non-retryable gateway error.
        if (failure != Failure::Gateway) {
            script.push_back(failure == Failure::Refusal ? refused_response()
                                                         : content_filtered_response());
            script.push_back(text_response(R"({"action":"done","reason":"must not be reached"})"));
        }
        fixture.use_provider(std::move(script));
        auto loop = fixture.make_loop(AgentLoopConfig{});
        auto result = loop->run(fixture.spec_, plain_loop_context());
        MIRA_CHECK(result && result.value().outcome == LoopOutcome::Failed);
        MIRA_CHECK(fixture.provider_->requests().size() == 2);
        MIRA_CHECK(result.value().repairs == 1 && result.value().recoveries == 0);
        MIRA_CHECK(result.value().safe_summary.starts_with(
            failure == Failure::Gateway ? "model call failed" : "model refused or was filtered"));
    }
    return 0;
}

int correction_during_repair() {
    for (bool cancel : {false, true}) {
        ToolLoopFixture fixture;
        const auto done = text_response(R"({"action":"done","reason":"ok"})");
        fixture.use_provider(
            {text_response(R"({"action":"detonate","reason":"bad"})"), done, done});
        AgentLoopConfig config;
        auto loop = fixture.make_loop(config);
        std::atomic<bool> cancelled{false};
        auto context = plain_loop_context();
        context.cancellation_requested = [&] { return cancelled.load(); };
        fixture.provider_->on_after_response(1, [&] {
            (void)loop->enqueue_user_message("corrected goal");
            cancelled = cancel;
        });
        auto result = loop->run(fixture.spec_, context);
        MIRA_CHECK(result && result.value().repairs == 1);
        MIRA_CHECK(result.value().outcome ==
                   (cancel ? LoopOutcome::Cancelled : LoopOutcome::Completed));
        MIRA_CHECK(result.value().recoveries == (cancel ? 0U : 1U));
        MIRA_CHECK(fixture.provider_->requests().size() == (cancel ? 2U : 3U));
        if (!cancel)
            MIRA_CHECK(fixture.provider_->request_text(2).find("corrected goal") !=
                       std::string::npos);
    }
    return 0;
}

int repair_keeps_the_step_deadline_and_cannot_dispatch_tools() {
    ToolLoopFixture fixture;
    fixture.use_provider({text_response(R"({"action":"detonate","reason":"bad"})"),
                          tool_call_response(fixture.wait_spec(), R"({"duration_ms":1})"),
                          text_response(R"({"action":"done","reason":"ok"})")});
    std::vector<OperationContext> calls;
    fixture.gateway_->set_context_supplier(
        [&](const ModelRequest &, const OperationContext &context) -> Result<ModelContextSnapshot> {
            calls.push_back(context);
            return ModelContextSnapshot{};
        });
    auto loop = fixture.make_loop(AgentLoopConfig{});
    auto result = loop->run(fixture.spec_, plain_loop_context());
    MIRA_CHECK(result && result.value().outcome == LoopOutcome::Completed);
    MIRA_CHECK(result.value().repairs == 1 && result.value().recoveries == 1);
    MIRA_CHECK(calls.size() == 3 && calls[0].deadline && calls[0].deadline == calls[1].deadline);
    MIRA_CHECK(calls[0].operation == calls[1].operation);
    MIRA_CHECK(fixture.provider_->request_text(2).find("waited_ms") == std::string::npos);
    return 0;
}

int expired_task_does_not_observe() {
    ToolLoopFixture fixture;
    fixture.use_provider({});
    auto loop = fixture.make_loop(AgentLoopConfig{});
    auto context = plain_loop_context();
    context.deadline = Timestamp::now().monotonic;
    auto result = loop->run(fixture.spec_, context);
    MIRA_CHECK(result && result.value().outcome == LoopOutcome::Failed);
    MIRA_CHECK(fixture.environment_->observation_count() == 0 &&
               fixture.provider_->requests().empty());
    return 0;
}

int tool_feedback_preserves_pending_input() {
    ToolLoopFixture fixture;
    fixture.use_provider({
        text_response(R"({"action":"type","text":"private-value","reason":"fill field"})"),
        tool_call_response(fixture.wait_spec(), R"({"duration_ms":1})"),
        text_response(R"({"action":"done","effect_confirmed":true,"reason":"checked"})"),
    });
    auto loop = fixture.make_loop({});
    const auto result = loop->run(fixture.spec_, plain_loop_context());
    MIRA_CHECK(result && result.value().outcome == LoopOutcome::Completed);
    MIRA_CHECK(fixture.environment_->executed_inputs().size() == 1);
    MIRA_CHECK(fixture.provider_->requests().size() == 3);
    const auto text = fixture.provider_->request_text(2);
    MIRA_CHECK(text.find("Previous input (completed)") != std::string::npos);
    MIRA_CHECK(text.find("fill field") != std::string::npos);
    MIRA_CHECK(text.find("private-value") == std::string::npos);
    MIRA_CHECK(text.find("waited_ms") != std::string::npos);
    MIRA_CHECK(result.value().steps.front().phase == StepPhase::Verified);
    return 0;
}

int tool_round_trips_through_the_loop() {
    ToolLoopFixture fixture;
    fixture.use_provider({
        tool_call_response(fixture.wait_spec(), R"json({"duration_ms": 20})json"),
        text_response(R"json({"action":"done","reason":"report sent"})json"),
    });
    auto loop = fixture.make_loop(AgentLoopConfig{});
    const auto result = loop->run(fixture.spec_, plain_loop_context());
    MIRA_CHECK(result);
    MIRA_CHECK(result.value().outcome == LoopOutcome::Completed);
    MIRA_CHECK(result.value().steps.size() == 2);
    MIRA_CHECK(result.value().steps.front().action_summary == "tool:wait");

    // The first request exposed exactly the registered tool.
    const auto first = fixture.provider_->requests().front();
    MIRA_CHECK(first.tools.size() == 1);
    MIRA_CHECK(first.tools.front().wire_name == "wait");
    MIRA_CHECK(first.tools.front().tool_id == fixture.wait_spec().tool_id);

    // The second request carried the bounded tool result back to the model.
    const auto second_text = fixture.provider_->request_text(1);
    MIRA_CHECK(second_text.find("Tool results from the previous turn") != std::string::npos);
    MIRA_CHECK(second_text.find("waited_ms") != std::string::npos);
    return 0;
}

int tool_batch_stops_at_the_next_dispatch_boundary() {
    enum class Interrupt { Deadline, Cancel, Correction, None };
    struct Case {
        Interrupt mode;
        bool last = false;
    };
    for (auto [mode, last] :
         {Case{Interrupt::Deadline}, Case{Interrupt::Cancel}, Case{Interrupt::Correction},
          Case{Interrupt::None}, Case{Interrupt::Deadline, true}, Case{Interrupt::Cancel, true}}) {
        ToolLoopFixture fixture;
        AgentLoopConfig config;
        auto loop = fixture.make_loop(config);
        auto context = plain_loop_context();
        bool cancelled = false;
        context.cancellation_requested = [&] { return cancelled; };
        auto tool = fixture.wait_spec();
        tool.tool_id = ToolId::generate();
        tool.wire_name = "record";
        std::vector<OperationId> calls;
        MIRA_CHECK(fixture.registry_->register_tool(
            tool, [&](const JsonValue &, const OperationContext &invocation) -> Result<JsonValue> {
                calls.push_back(invocation.operation);
                // The synchronous first handler changes the original run context. No clock race.
                if (mode == Interrupt::Deadline)
                    context.deadline = Timestamp::now().monotonic;
                if (mode == Interrupt::Cancel)
                    cancelled = true;
                if (mode == Interrupt::Correction)
                    (void)loop->enqueue_user_message("skip the rest");
                return JsonValue{JsonValue::Object{}};
            }));
        const std::string args = R"({"duration_ms":1})";
        auto batch = tool_call_response(tool, args);
        if (!last)
            batch.output.push_back(tool_call_response(tool, args, "call-2").output.front());
        fixture.use_provider({batch, text_response(R"({"action":"done","reason":"ok"})")});
        const auto result = loop->run(fixture.spec_, context);
        MIRA_CHECK(result);
        MIRA_CHECK(calls.size() == (mode == Interrupt::None ? 2U : 1U));
        const bool continued = mode == Interrupt::Correction || mode == Interrupt::None;
        MIRA_CHECK(result.value().outcome == (continued                   ? LoopOutcome::Completed
                                              : mode == Interrupt::Cancel ? LoopOutcome::Cancelled
                                                                          : LoopOutcome::Failed));
        MIRA_CHECK(fixture.provider_->requests().size() == (continued ? 2U : 1U));
        if (mode == Interrupt::Correction) {
            MIRA_CHECK(fixture.provider_->request_text(1).find("superseded") != std::string::npos);
            MIRA_CHECK(result.value().steps.front().note == "executed 1 of 2 tool proposal(s)");
        }
        if (calls.size() == 2)
            MIRA_CHECK(calls[0] != calls[1]);
        const auto page = fixture.events_->read({fixture.spec_.session_id, std::nullopt});
        MIRA_CHECK(page);
        std::size_t executed = 0, skipped = 0;
        for (const auto &event : page.value().events) {
            if (event.payload.type == "ToolSkipped")
                ++skipped;
            if (event.payload.type != "ToolExecuted")
                continue;
            const auto detail = parse_json(event.payload.data).value();
            MIRA_CHECK(executed < calls.size());
            MIRA_CHECK(*detail.find("detail")->find("operation_id")->as_string() ==
                       calls[executed].to_string());
            ++executed;
        }
        if (last) {
            MIRA_CHECK(result.value().steps.size() == 1);
            MIRA_CHECK(result.value().steps.front().action_summary == "tool:record");
            MIRA_CHECK(result.value().safe_summary ==
                       (mode == Interrupt::Cancel ? "cancellation requested" : "deadline expired"));
        }
        MIRA_CHECK(executed == calls.size() &&
                   skipped == (mode == Interrupt::Correction ? 1U : 0U));
    }
    return 0;
}

int repeated_call_identity(bool conflict) {
    ToolLoopFixture fixture;
    int calls = 0;
    auto handler = [&](const JsonValue &, const OperationContext &) -> Result<JsonValue> {
        ++calls;
        return JsonValue{JsonValue::Object{}};
    };
    auto first = fixture.wait_spec();
    first.tool_id = ToolId::generate();
    first.wire_name = "first";
    auto second = first;
    second.tool_id = ToolId::generate();
    second.wire_name = "second";
    MIRA_CHECK(fixture.registry_->register_tool(first, handler));
    MIRA_CHECK(fixture.registry_->register_tool(second, handler));
    const std::string args = R"({"duration_ms":20})";
    auto response = tool_call_response(first, args);
    response.output.push_back(tool_call_response(conflict ? second : first, args).output.front());
    fixture.use_provider({response, text_response(R"({"action":"done","reason":"ok"})")});
    auto loop = fixture.make_loop(AgentLoopConfig{});
    auto result = loop->run(fixture.spec_, plain_loop_context());
    MIRA_CHECK(calls == (conflict ? 0 : 1));
    MIRA_CHECK(result &&
               result.value().outcome == (conflict ? LoopOutcome::Failed : LoopOutcome::Completed));
    MIRA_CHECK(fixture.provider_->requests().size() == (conflict ? 1U : 2U));
    return 0;
}

int tool_proposals_without_registry_fail_closed() {
    ToolLoopFixture fixture;
    fixture.use_provider({
        tool_call_response(fixture.wait_spec(), R"json({"duration_ms": 20})json"),
    });
    auto loop = fixture.make_loop(AgentLoopConfig{}, /*with_tools=*/false);
    const auto result = loop->run(fixture.spec_, plain_loop_context());
    MIRA_CHECK(result);
    // Without a registry no tool is exposed, so the proposal is rejected at
    // resolution upstream and the loop settles Failed without dispatching.
    MIRA_CHECK(result.value().outcome == LoopOutcome::Failed);
    MIRA_CHECK(result.value().safe_summary.find("no usable decision") != std::string::npos);
    return 0;
}

int failed_tool_results_feed_back_to_the_model() {
    ToolLoopFixture fixture;
    // duration_ms above the schema maximum: a model-attributable failure that
    // must come back as a failed record instead of settling the loop.
    fixture.use_provider({
        tool_call_response(fixture.wait_spec(), R"json({"duration_ms": 99999})json"),
        text_response(R"json({"action":"done","reason":"recovered"})json"),
    });
    auto loop = fixture.make_loop(AgentLoopConfig{});
    const auto result = loop->run(fixture.spec_, plain_loop_context());
    MIRA_CHECK(result);
    MIRA_CHECK(result.value().outcome == LoopOutcome::Completed);
    const auto second_text = fixture.provider_->request_text(1);
    MIRA_CHECK(second_text.find("failed") != std::string::npos);
    MIRA_CHECK(second_text.find("schema validation") != std::string::npos);
    MIRA_CHECK(result.value().steps.front().action_summary == "tool:wait");
    return 0;
}

int receipts_reach_the_model_without_loop_truncation() {
    ToolLoopFixture fixture;
    auto tool = fixture.wait_spec();
    tool.tool_id = ToolId::generate();
    tool.wire_name = "read_report";
    MIRA_CHECK(
        fixture.registry_->register_tool(tool, [](const auto &, const auto &) -> Result<JsonValue> {
            return JsonValue{std::string(3000, 'a') + "end-of-report"};
        }));
    auto batch = tool_call_response(tool, R"({"duration_ms":1})", "first");
    for (const auto *id : {"second", "third", "fourth"})
        batch.output.push_back(tool_call_response(tool, R"({"duration_ms":1})", id).output.front());
    fixture.use_provider({std::move(batch), text_response(R"({"action":"done","reason":"ok"})")});
    auto loop = fixture.make_loop({});
    const auto result = loop->run(fixture.spec_, plain_loop_context());
    MIRA_CHECK(result && result.value().outcome == LoopOutcome::Completed);
    const auto feedback = fixture.provider_->request_text(1);
    const auto last = feedback.find("call fourth");
    MIRA_CHECK(last != std::string::npos &&
               feedback.find("end-of-report", last) != std::string::npos);
    return 0;
}

int tool_work_continues_until_verified() {
    ToolLoopFixture fixture;
    std::vector<ModelResponse> script;
    for (int i = 0; i < 40; ++i)
        script.push_back(tool_call_response(fixture.wait_spec(), R"({"duration_ms":1})",
                                            "call-" + std::to_string(i)));
    script.push_back(text_response(R"({"action":"done","reason":"ok"})"));
    fixture.use_provider(std::move(script));
    auto loop = fixture.make_loop({});
    const auto result = loop->run(fixture.spec_, plain_loop_context());
    MIRA_CHECK(result && result.value().outcome == LoopOutcome::Completed);
    MIRA_CHECK(result.value().steps.size() == 41);
    for (const auto &request : fixture.provider_->requests())
        MIRA_CHECK(!request.generation.max_output_tokens && request.budget.max_requests == 0);
    return 0;
}

int user_messages_inject_at_step_boundaries() {
    ToolLoopFixture fixture;
    fixture.use_provider({
        tool_call_response(fixture.wait_spec(), R"json({"duration_ms": 10})json"),
        text_response(R"json({"action":"done","reason":"adjusted and sent"})json"),
    });
    // Pre-run message reaches request 0; the hook fires while the loop sits
    // inside the first model call, so its message only reaches request 1
    // (DEC-016: queue drains at step boundaries).
    AgentLoopConfig config;
    config.max_pending_user_messages = 2;
    auto loop = fixture.make_loop(config);
    MIRA_CHECK(loop->enqueue_user_message("send it over DingTalk"));
    fixture.provider_->on_after_response(
        0, [&loop] { (void)loop->enqueue_user_message("and skip the attachment"); });
    const auto result = loop->run(fixture.spec_, plain_loop_context());
    MIRA_CHECK(result);
    MIRA_CHECK(result.value().outcome == LoopOutcome::Completed);

    const auto first_text = fixture.provider_->request_text(0);
    const auto second_text = fixture.provider_->request_text(1);
    MIRA_CHECK(first_text.find("User follow-up: send it over DingTalk") != std::string::npos);
    MIRA_CHECK(first_text.find("and skip the attachment") == std::string::npos);
    MIRA_CHECK(second_text.find("User follow-up: send it over DingTalk") != std::string::npos);
    MIRA_CHECK(second_text.find("User follow-up: and skip the attachment") != std::string::npos);

    // Both injections and the outcome are reconstructable from the store.
    const auto view = build_conversation_view(*fixture.events_, fixture.spec_.session_id);
    MIRA_CHECK(view);
    MIRA_CHECK(view.value().size() == 3);
    MIRA_CHECK(view.value()[0].kind == ConversationEntry::Kind::UserMessage);
    MIRA_CHECK(view.value()[0].text == "send it over DingTalk");
    MIRA_CHECK(view.value()[1].kind == ConversationEntry::Kind::UserMessage);
    MIRA_CHECK(view.value()[1].text == "and skip the attachment");
    MIRA_CHECK(view.value()[2].kind == ConversationEntry::Kind::LoopOutcome);
    MIRA_CHECK(view.value()[2].text.find("Completed") != std::string::npos);

    // Empty messages and an over-full queue are rejected (RULE-08).
    const auto empty = loop->enqueue_user_message("");
    MIRA_CHECK(!empty && empty.error().code == ErrorCode::InvalidArgument);
    MIRA_CHECK(empty.error().domain == "mira.agent_loop");
    MIRA_CHECK(loop->enqueue_user_message("fills the queue"));
    MIRA_CHECK(loop->enqueue_user_message("fills the queue again"));
    const auto overflow = loop->enqueue_user_message("overflows");
    MIRA_CHECK(!overflow && overflow.error().code == ErrorCode::ResourceExhausted);
    MIRA_CHECK(overflow.error().domain == "mira.agent_loop");
    return 0;
}

int conversation_events_without_tools() {
    ToolLoopFixture fixture;
    fixture.use_provider({
        text_response(R"json({"action":"done","reason":"goal achieved"})json"),
    });
    auto loop = fixture.make_loop(AgentLoopConfig{}, /*with_tools=*/false);
    const auto result = loop->run(fixture.spec_, plain_loop_context());
    MIRA_CHECK(result);
    MIRA_CHECK(result.value().outcome == LoopOutcome::Completed);
    const auto view = build_conversation_view(*fixture.events_, fixture.spec_.session_id);
    MIRA_CHECK(view);
    MIRA_CHECK(view.value().size() == 1);
    MIRA_CHECK(view.value()[0].kind == ConversationEntry::Kind::LoopOutcome);
    return 0;
}

} // namespace

int main() {
    MIRA_CHECK(tool_feedback_preserves_pending_input() == 0);
    MIRA_CHECK(receipts_reach_the_model_without_loop_truncation() == 0);
    MIRA_CHECK(repair_failure_does_not_restart_reasoning() == 0);
    MIRA_CHECK(correction_during_repair() == 0);
    MIRA_CHECK(repair_keeps_the_step_deadline_and_cannot_dispatch_tools() == 0);
    MIRA_CHECK(expired_task_does_not_observe() == 0);
    MIRA_CHECK(tool_batch_stops_at_the_next_dispatch_boundary() == 0);
    MIRA_CHECK(repeated_call_identity(true) == 0);
    MIRA_CHECK(repeated_call_identity(false) == 0);
    if (const int code = tool_round_trips_through_the_loop(); code != 0) {
        return code;
    }
    if (const int code = tool_proposals_without_registry_fail_closed(); code != 0) {
        return code;
    }
    if (const int code = failed_tool_results_feed_back_to_the_model(); code != 0) {
        return code;
    }
    if (const int code = tool_work_continues_until_verified(); code != 0) {
        return code;
    }
    if (const int code = user_messages_inject_at_step_boundaries(); code != 0) {
        return code;
    }
    return conversation_events_without_tools();
}
