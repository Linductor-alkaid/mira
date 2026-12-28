#include "m29_support.hpp"
#include "support/action_dispatch_support.hpp"
#include "support/conversation_loop_support.hpp"

#include <utility>

using namespace mira;
using namespace mira::m28;
using namespace mira::testing;

namespace {
int cancellation_during_request_assembly() {
    for (bool device : {false, true}) {
        ConversationFixture model;
        model.use_provider({});
        auto conversation = model.make_loop({});
        auto environment = std::make_shared<test::FakeEnvironment>();
        AgentLoop agent(environment, *model.gateway_);
        agent.set_tool_registry(model.registry_);
        bool cancelled = false;
        auto context = plain_loop_context();
        context.cancellation_requested = [&] { return cancelled; };
        auto select = [&](const AgentLoopSpec &,
                          const ModelRequest &) -> Result<std::vector<ToolId>> {
            cancelled = true;
            Error error;
            error.code = ErrorCode::Unavailable;
            return error;
        };
        if (device) {
            agent.set_tool_selector(select);
            ModelDoneVerifier verifier;
            const auto result = agent.run(model.spec_, context, verifier);
            MIRA_CHECK(result && result.value().outcome == LoopOutcome::Cancelled);
        } else {
            conversation.set_tool_selector(select);
            const auto result = conversation.run(model.spec_, context);
            MIRA_CHECK(result && result.value().outcome == ConversationOutcome::Cancelled);
        }
        MIRA_CHECK(cancelled && model.provider_->requests().empty());
        MIRA_CHECK(environment->executed_event_count() == 0);
    }
    return 0;
}

int correction_before_or_during_inference() {
    enum class At { Assembly, Response, Repair };
    constexpr std::pair<bool, At> cases[] = {
        {false, At::Assembly}, {true, At::Assembly}, {false, At::Response},
        {true, At::Response},  {true, At::Repair},
    };
    for (const auto &[device, at] : cases) {
        CoordinatorFixture host;
        MIRA_CHECK(host.start());
        const auto principal = make_principal();
        const auto input = host.submit(host.envelope("goal", "original task", principal));
        MIRA_CHECK(input && input.value().task_id);
        ConversationFixture model;
        model.spec_.task_id = *input.value().task_id;
        model.spec_.session_id = *input.value().session_id;
        model.spec_.task_epoch = 0;
        auto script = std::vector{
            text_response(device ? R"({"action":"tap","x":0.5,"y":0.5,"reason":"obsolete"})"
                                 : "obsolete answer"),
            text_response(device ? R"({"action":"done","reason":"corrected goal"})"
                                 : "corrected answer")};
        if (at == At::Assembly)
            script.erase(script.begin());
        if (at == At::Repair)
            script.insert(script.begin(), text_response("malformed"));
        model.use_provider(script);
        ConversationLoopConfig config;
        auto conversation = model.make_loop(config, false);
        AgentLoop agent(host.environment_, *model.gateway_);
        wire_scripted_action_dispatch(agent, model.spec_.session_id);
        const std::shared_ptr<IUserInputSink> sink =
            device ? std::shared_ptr<IUserInputSink>{std::make_shared<AgentLoopInputSink>(agent)}
                   : std::shared_ptr<IUserInputSink>{
                         std::make_shared<ConversationLoopInputSink>(conversation)};
        MIRA_CHECK(host.coordinator_->register_sink(model.spec_.task_id, sink));
        bool corrected = false;
        const auto correct = [&] {
            auto envelope = host.envelope("correction", "use the corrected goal", principal);
            envelope.target_task = model.spec_.task_id;
            const auto result = host.submit(envelope);
            corrected = result && result.value().stage == InputStage::Routed;
        };
        if (at == At::Assembly) {
            auto select = [&](const AgentLoopSpec &,
                              const ModelRequest &) -> Result<std::vector<ToolId>> {
                if (!corrected)
                    correct();
                return std::vector<ToolId>{};
            };
            if (device)
                agent.set_tool_selector(select);
            else
                conversation.set_tool_selector(select);
        } else {
            model.provider_->on_after_response(at == At::Repair ? 1 : 0, correct);
        }
        auto context = plain_loop_context();
        context.task = model.spec_.task_id;
        context.session = model.spec_.session_id;
        if (device) {
            ModelDoneVerifier verifier;
            const auto result = agent.run(model.spec_, context, verifier);
            MIRA_CHECK(result && result.value().outcome == LoopOutcome::Completed);
            MIRA_CHECK(host.environment_->executed_event_count() == 0);
        } else {
            const auto result = conversation.run(model.spec_, context);
            MIRA_CHECK(result);
            MIRA_CHECK(result.value().answer == "corrected answer");
        }
        MIRA_CHECK(corrected);
        const auto calls = model.provider_->requests();
        MIRA_CHECK(calls.size() == script.size());
        MIRA_CHECK(model.provider_->request_text(calls.size() - 1).find("use the corrected goal") !=
                   std::string::npos);
    }
    return 0;
}

int correction_skips_unstarted_tools_and_preserves_native_results() {
    for (bool device : {false, true}) {
        ConversationFixture fixture;
        ConversationLoop conversation = fixture.make_loop({}, false);
        auto environment = std::make_shared<test::FakeEnvironment>();
        AgentLoop agent(environment, *fixture.gateway_);
        AgentLoopInputSink device_sink(agent);
        ConversationLoopInputSink conversation_sink(conversation);
        auto registry = std::make_shared<BuiltinToolRegistry>();
        BuiltinToolSpec tool;
        tool.wire_name = "bounded_work";
        tool.description = "One bounded scripted operation.";
        tool.parameters_schema = JsonSchema{JsonValue::Object{{"type", "object"}}};
        int executions = 0;
        bool delivered = false;
        MIRA_CHECK(registry->register_tool(
            tool, [&](const JsonValue &, const OperationContext &) -> Result<JsonValue> {
                ++executions;
                InputEnvelope input;
                input.input_id = "new-requirement";
                input.content = "stop the remaining old operations";
                delivered = (device ? device_sink.deliver(input, fixture.spec_.task_id)
                                    : conversation_sink.deliver(input, fixture.spec_.task_id))
                                .has_value();
                return JsonValue{JsonValue::Object{{"completed", true}}};
            }));
        auto batch = tool_call_response(tool, "{}", "first-call");
        const auto second = tool_call_response(tool, "{}", "second-call");
        batch.output.push_back(second.output.front());
        fixture.use_provider(
            {batch, text_response(device ? R"({"action":"done","reason":"updated"})" : "updated")});
        agent.set_tool_registry(registry);
        conversation.set_tool_registry(registry);
        if (device) {
            ModelDoneVerifier verifier;
            const auto result = agent.run(fixture.spec_, plain_loop_context(), verifier);
            MIRA_CHECK(result && result.value().outcome == LoopOutcome::Completed);
        } else {
            const auto result = conversation.run(fixture.spec_, plain_loop_context());
            MIRA_CHECK(result && result.value().outcome == ConversationOutcome::Answered);
            MIRA_CHECK(result.value().tool_executions == 1);
        }
        MIRA_CHECK(delivered && executions == 1);
        MIRA_CHECK(fixture.provider_->requests().size() == 2);
        const auto requests = fixture.provider_->requests();
        const auto &request = requests.back();
        std::size_t results = 0;
        for (const auto &item : request.input)
            for (const auto &part : item.content)
                if (std::holds_alternative<ToolResultPart>(part))
                    ++results;
        // AgentLoop renders records into the primary envelope; conversation
        // keeps native calls/results. Both must preserve the skipped receipt.
        if (!device) {
            MIRA_CHECK(results == 2);
            EventQuery query;
            query.session_id = fixture.spec_.session_id;
            const auto page = fixture.events_->read(query);
            MIRA_CHECK(page);
            bool checked_speech = false;
            for (const auto &event : page.value().events) {
                if (event.payload.type != "AssistantSpeech")
                    continue;
                const auto parsed = parse_json(event.payload.data);
                MIRA_CHECK(parsed);
                const auto *detail = parsed.value().find("detail");
                MIRA_CHECK(detail);
                const auto *calls = detail->find("tool_calls");
                if (!calls)
                    continue;
                MIRA_CHECK(calls->is_array() && calls->as_array()->size() == 2);
                const auto *executed = calls->as_array()->at(0).find("status");
                const auto *skipped = calls->as_array()->at(1).find("status");
                MIRA_CHECK(executed && executed->is_string() &&
                           *executed->as_string() == "executed");
                MIRA_CHECK(skipped && skipped->is_string() && *skipped->as_string() == "skipped");
                checked_speech = true;
            }
            MIRA_CHECK(checked_speech);
        }
        MIRA_CHECK(fixture.provider_->request_text(1).find("stop the remaining old operations") !=
                   std::string::npos);
    }
    return 0;
}
class InterruptingEnvironment final : public IEnvironment {
  public:
    EnvironmentCapabilities capabilities() const override { return inner.capabilities(); }
    Result<Observation> observe(const ObservationRequest &request,
                                const OperationContext &context) override {
        ++observations;
        return inner.observe(request, context);
    }
    Result<ExecutionReceipt> execute(const InputSequence &input,
                                     const OperationContext &context) override {
        auto result = inner.execute(input, context);
        if (on_execute)
            on_execute();
        return result;
    }
    Result<void> interrupt(const OperationContext &context) override {
        return inner.interrupt(context);
    }
    test::FakeEnvironment inner;
    int observations = 0;
    std::function<void()> on_execute;
};

int admitted_action_verifies_before_processing_correction() {
    CoordinatorFixture host;
    MIRA_CHECK(host.start());
    const auto principal = make_principal();
    const auto input = host.submit(host.envelope("action-goal", "original goal", principal));
    MIRA_CHECK(input);
    ConversationFixture model;
    model.spec_.task_id = *input.value().task_id;
    model.spec_.session_id = *input.value().session_id;
    model.spec_.task_epoch = 0;
    model.use_provider({text_response(R"({"action":"tap","x":0.5,"y":0.5,"reason":"original"})"),
                        text_response(R"({"action":"done","reason":"corrected"})")});
    auto environment = std::make_shared<InterruptingEnvironment>();
    AgentLoop loop(environment, *model.gateway_);
    model.admission_->activate(model.spec_.task_id, model.spec_.task_epoch);
    wire_scripted_action_dispatch(loop, model.spec_.session_id);
    MIRA_CHECK(host.coordinator_->register_sink(model.spec_.task_id,
                                                std::make_shared<AgentLoopInputSink>(loop)));
    bool delivered = false;
    environment->on_execute = [&] {
        auto correction = host.envelope("action-correction", "the goal has changed", principal);
        correction.target_task = model.spec_.task_id;
        const auto result = host.submit(correction);
        delivered = result && result.value().stage == InputStage::Routed;
    };
    class Satisfied final : public ILoopVerifier {
      public:
        Assessment verify(const Observation &, const DecisionCandidate &,
                          const JournaledActionResult *operation) override {
            return {Verdict::Satisfied,
                    operation && operation->status == ExecutionStatus::Completed};
        }
    } verifier;
    const auto result = loop.run(model.spec_, plain_loop_context(), verifier);
    MIRA_CHECK(result && result.value().outcome == LoopOutcome::Completed);
    MIRA_CHECK(delivered && environment->inner.executed_event_count() == 1);
    MIRA_CHECK(environment->observations == 4);
    MIRA_CHECK(model.provider_->requests().size() == 2);
    MIRA_CHECK(model.provider_->request_text(1).find("the goal has changed") != std::string::npos);
    return 0;
}
int runtime_control_invalidates_late_completion() {
    for (bool pause : {false, true}) {
        for (bool device : {false, true}) {
            CoordinatorFixture host;
            MIRA_CHECK(host.start());
            const auto principal = make_principal();
            const auto input =
                host.submit(host.envelope("control-goal", "original goal", principal));
            MIRA_CHECK(input);
            ConversationFixture model;
            model.spec_.task_id = *input.value().task_id;
            model.spec_.session_id = *input.value().session_id;
            model.spec_.task_epoch = 0;
            model.use_provider({text_response(
                device ? R"({"action":"tap","x":0.5,"y":0.5,"reason":"late"})" : "late answer")});
            auto conversation = model.make_loop({}, false);
            AgentLoop agent(host.environment_, *model.gateway_);
            bool controlled = false;
            model.provider_->on_after_response(0, [&] {
                const auto command = pause ? host.runtime_->pause_task(model.spec_.task_id)
                                           : host.coordinator_->cancel_work(model.spec_.task_id);
                if (command) {
                    const auto outcome = command.value().outcome(std::chrono::seconds(2));
                    controlled = outcome && outcome.value().status == SettlementStatus::Applied;
                }
            });
            auto context = plain_loop_context();
            context.cancellation_requested = [&] {
                const auto current = host.runtime_->task_snapshot(model.spec_.task_id);
                return !current || current.value().epoch != 0 || is_terminal(current.value().state);
            };
            if (device) {
                ModelDoneVerifier verifier;
                const auto result = agent.run(model.spec_, context, verifier);
                MIRA_CHECK(result && result.value().outcome == LoopOutcome::Cancelled);
            } else {
                const auto result = conversation.run(model.spec_, context);
                MIRA_CHECK(result && result.value().outcome == ConversationOutcome::Cancelled);
                MIRA_CHECK(result.value().answer.empty());
            }
            MIRA_CHECK(controlled && host.environment_->executed_event_count() == 0);
            MIRA_CHECK(model.provider_->requests().size() == 1);
        }
    }
    return 0;
}
} // namespace

int main() {
    MIRA_CHECK(cancellation_during_request_assembly() == 0);
    MIRA_CHECK(correction_before_or_during_inference() == 0);
    MIRA_CHECK(runtime_control_invalidates_late_completion() == 0);
    MIRA_CHECK(admitted_action_verifies_before_processing_correction() == 0);
    MIRA_CHECK(correction_skips_unstarted_tools_and_preserves_native_results() == 0);
    return 0;
}
