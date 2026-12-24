#include "support/subagent_test_support.hpp"
#include "support/test.hpp"

#include <mira/adapters/simulator/simulator_environment.hpp>
#include <mira/runtime.hpp>

#include <algorithm>
#include <chrono>
#include <memory>
#include <string>
#include <vector>

namespace {
using namespace mira;
using namespace std::chrono_literals;
using mira::testing::SubagentProbe;
using mira::testing::SubagentProbeProvider;
using mira::testing::SubagentTestLog;
using mira::testing::text_response;

class RoleProvider final : public IModelProvider {
  public:
    RoleProvider(ModelProfile profile, std::shared_ptr<SubagentProbe> outward,
                 std::shared_ptr<SubagentProbe> decision)
        : profile_(std::move(profile)), outward_(std::move(outward)),
          decision_(std::move(decision)), outward_provider_(profile_, outward_),
          decision_provider_(profile_, decision_) {}

    const ModelProfile &profile() const override { return profile_; }

    Result<ModelResponse> infer(const ModelRequest &request, const OperationContext &context,
                                const ProviderInferOptions &options) override {
        bool outward = false;
        for (const auto &item : request.input) {
            for (const auto &part : item.content) {
                if (const auto *text = std::get_if<TextPart>(&part)) {
                    if (text->text.find("Mira: outward agent.") != std::string::npos)
                        outward = true;
                    if (text->text.find("Mira: decision agent.") != std::string::npos)
                        outward = false;
                }
            }
        }
        return (outward ? static_cast<IModelProvider &>(outward_provider_)
                        : static_cast<IModelProvider &>(decision_provider_))
            .infer(request, context, options);
    }

  private:
    ModelProfile profile_;
    std::shared_ptr<SubagentProbe> outward_;
    std::shared_ptr<SubagentProbe> decision_;
    SubagentProbeProvider outward_provider_;
    SubagentProbeProvider decision_provider_;
};

BuiltinToolSpec send_message_spec() {
    BuiltinToolSpec tool;
    tool.wire_name = "send_message";
    return tool;
}

BuiltinToolSpec create_task_spec() {
    BuiltinToolSpec tool;
    tool.wire_name = "create_task";
    return tool;
}

ModelResponse send_message_call(std::string recipient, std::string content,
                                std::string call_id = OperationId::generate().to_string()) {
    const auto arguments = to_json_string(JsonValue{
        JsonValue::Object{{"recipient", std::move(recipient)}, {"content", std::move(content)}}});
    return mira::testing::tool_call_response(send_message_spec(), arguments, call_id);
}

ModelResponse create_task_call(std::string call_id = OperationId::generate().to_string()) {
    return mira::testing::tool_call_response(
        create_task_spec(), R"({"goal":"Review the release","constraints":[]})", call_id);
}

std::string request_text(const ModelRequest &request) {
    std::string result;
    for (const auto &item : request.input) {
        for (const auto &part : item.content) {
            if (const auto *text = std::get_if<TextPart>(&part)) {
                result += text->text;
                result += '\n';
            }
        }
    }
    return result;
}

struct RoleFixture final {
    mira::testing::ConversationFixture model;
    std::shared_ptr<SubagentProbe> outward = std::make_shared<SubagentProbe>();
    std::shared_ptr<SubagentProbe> decision = std::make_shared<SubagentProbe>();
    std::shared_ptr<SubagentTestLog> roles_log = std::make_shared<SubagentTestLog>();
    std::unique_ptr<MiraRuntime> runtime = std::make_unique<MiraRuntime>();

    Result<void> configure(bool with_tasks = false, std::shared_ptr<IEventStore> task_events = {}) {
        const auto initialized =
            runtime->initialize(std::make_shared<adapters::simulator::SimulatorEnvironment>(), 3s);
        if (!initialized)
            return initialized.error();

        outward->resolve_tool_names = true;
        decision->resolve_tool_names = true;
        AgentRoleRuntimeConfig roles(roles_log);
        roles.loop.router = model.router_;
        roles.loop.providers = {std::make_shared<RoleProvider>(*model.profile_, outward, decision)};
        roles.loop.profile = model.profile_->id;
        roles.loop.tools = model.registry_;
        if (auto configured = runtime->configure_agent_role_runtime(std::move(roles)); !configured)
            return configured.error();

        if (with_tasks) {
            if (!task_events)
                task_events = std::make_shared<SubagentTestLog>();
            model.use_provider({text_response("task result")});
            TaskAgentRuntimeConfig tasks;
            tasks.router = model.router_;
            tasks.providers = {model.provider_};
            tasks.profile = model.profile_->id;
            tasks.tools = model.registry_;
            tasks.events = std::move(task_events);
            tasks.artifacts = std::make_shared<MemoryArtifactStore>();
            if (auto configured = runtime->configure_task_agent_runtime(std::move(tasks));
                !configured)
                return configured.error();
        }
        return {};
    }

    ~RoleFixture() {
        if (runtime)
            (void)runtime->finish_shutdown();
    }
};

int external_input_wakes_outward_and_outward_notifies_decision() {
    RoleFixture fixture;
    fixture.outward->script = {send_message_call("decision", "relevant external fact"),
                               text_response("notified decision")};
    fixture.decision->script = {text_response("decision observed")};
    MIRA_CHECK(fixture.configure());

    const auto receipt =
        fixture.runtime->accept_external_agent_message({"external-1", "hello Mira"});
    MIRA_CHECK(receipt && receipt.value().input_id == "external-1" &&
               receipt.value().outward_sequence == 1);
    MIRA_CHECK(fixture.roles_log->wait("MiraAgentRoleLoopSettled", 2));
    MIRA_CHECK(fixture.outward->recorded().size() == 2);
    MIRA_CHECK(fixture.decision->recorded().size() == 1);
    MIRA_CHECK(request_text(fixture.decision->recorded().front()).find("relevant external fact") !=
               std::string::npos);
    return 0;
}

int role_messages_use_one_path_in_both_directions() {
    RoleFixture fixture;
    fixture.outward->script = {send_message_call("decision", "first fact"),
                               text_response("outward received decision")};
    fixture.decision->script = {send_message_call("outward", "approved action"),
                                text_response("decision complete")};
    MIRA_CHECK(fixture.configure());
    MIRA_CHECK(fixture.runtime->accept_external_agent_message({"external-2", "start"}));
    MIRA_CHECK(fixture.roles_log->wait("MiraAgentRoleLoopSettled", 3));
    MIRA_CHECK(fixture.outward->recorded().size() >= 3);
    MIRA_CHECK(fixture.decision->recorded().size() >= 2);
    MIRA_CHECK(request_text(fixture.outward->recorded().back()).find("approved action") !=
               std::string::npos);
    MIRA_CHECK(fixture.roles_log->count("MiraAgentRoleMessageOffered") == 3);
    return 0;
}

int decision_role_receives_create_task_only_when_task_service_is_configured() {
    RoleFixture fixture;
    auto task_log = std::make_shared<SubagentTestLog>();
    fixture.outward->script = {send_message_call("decision", "please create work"),
                               text_response("requested")};
    fixture.decision->script = {create_task_call(), text_response("task dispatched")};
    MIRA_CHECK(fixture.configure(true, task_log));
    MIRA_CHECK(fixture.runtime->accept_external_agent_message({"external-3", "start task"}));
    MIRA_CHECK(fixture.roles_log->wait("MiraAgentRoleLoopSettled", 2));
    const auto decision_requests = fixture.decision->recorded();
    MIRA_CHECK(decision_requests.size() >= 2);
    MIRA_CHECK(std::ranges::any_of(decision_requests.front().tools, [](const auto &tool) {
        return tool.wire_name == "create_task" && tool.has_side_effects;
    }));
    MIRA_CHECK(task_log->wait("SubagentParentSettled"));
    return 0;
}

int cancellation_stops_current_role_turn_and_allows_a_later_turn() {
    RoleFixture fixture;
    fixture.outward->blocked = true;
    fixture.outward->script = {text_response("cancelled answer"), text_response("second answer")};
    fixture.decision->script = {text_response("unused")};
    MIRA_CHECK(fixture.configure());
    MIRA_CHECK(fixture.runtime->accept_external_agent_message({"external-4", "start"}));
    MIRA_CHECK(fixture.outward->wait_entered());
    MIRA_CHECK(fixture.runtime->cancel_agent_role_turns());
    fixture.outward->release();
    MIRA_CHECK(fixture.roles_log->wait("MiraAgentRoleLoopSettled"));
    fixture.outward->blocked = false;
    MIRA_CHECK(fixture.runtime->accept_external_agent_message({"external-5", "resume"}));
    MIRA_CHECK(fixture.roles_log->wait("MiraAgentRoleLoopSettled", 2));
    MIRA_CHECK(fixture.outward->recorded().size() == 2);
    return 0;
}

int close_rejects_new_external_input() {
    RoleFixture fixture;
    fixture.outward->script = {text_response("answer")};
    MIRA_CHECK(fixture.configure());
    MIRA_CHECK(fixture.runtime->close_agent_role_runtime(3s));
    const auto rejected = fixture.runtime->accept_external_agent_message({"closed", "hello"});
    MIRA_CHECK(!rejected && rejected.error().code == ErrorCode::InvalidState);
    return 0;
}
} // namespace

int main() {
    if (const auto result = external_input_wakes_outward_and_outward_notifies_decision();
        result != 0)
        return result;
    if (const auto result = role_messages_use_one_path_in_both_directions(); result != 0)
        return result;
    if (const auto result =
            decision_role_receives_create_task_only_when_task_service_is_configured();
        result != 0)
        return result;
    if (const auto result = cancellation_stops_current_role_turn_and_allows_a_later_turn();
        result != 0)
        return result;
    return close_rejects_new_external_input();
}
