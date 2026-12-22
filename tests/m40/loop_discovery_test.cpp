#include "host_tool_fixture.hpp"
#include "support/action_dispatch_support.hpp"
#include "support/subagent_test_support.hpp"
#include "support/test.hpp"
#include <mira/adapters/simulator/simulator_environment.hpp>

namespace {
using namespace mira;
using namespace mira::testing;
using namespace mira::adapters::simulator;

ModelResponse call(std::string name, std::string args, std::string id) {
    BuiltinToolSpec spec;
    spec.wire_name = name;
    return tool_call_response(spec, args, id);
}

bool has(const ModelRequest &request, std::string name) {
    return std::ranges::find(request.tools, name, &ExposedToolSpec::wire_name) !=
           request.tools.end();
}
int control_alias() {
    ConversationFixture f;
    f.profile_->capabilities.limits.max_tools_per_request = 3;
    auto probe = std::make_shared<SubagentProbe>();
    probe->script = {text_response("unexpected")};
    f.gateway_->register_provider(std::make_shared<SubagentProbeProvider>(*f.profile_, probe));
    auto view = std::make_shared<BuiltinToolRegistry>();
    for (const auto *name : {"one", "two", "three", "load.tools"}) {
        auto tool = make_wait_tool();
        tool.spec.wire_name = name;
        MIRA_CHECK(view->register_tool(tool.spec, tool.handler));
    }
    auto loop = f.make_loop({});
    loop.set_tool_registry(view);
    auto result = loop.run(f.spec_, conversation_context());
    MIRA_CHECK(result && result.value().outcome == ConversationOutcome::Failed);
    MIRA_CHECK(result.value().safe_summary.find("discovery control name collision") !=
               std::string::npos);
    MIRA_CHECK(probe->recorded().empty());
    return 0;
}

int compact_profile() {
    ConversationFixture f;
    f.profile_->capabilities.limits.max_tools_per_request = 3;
    auto probe = std::make_shared<SubagentProbe>();
    probe->resolve_tool_names = true;
    probe->script = {call("load_tools", R"({"names":["wait"]})", "a"),
                     call("wait", R"({"duration_ms":0})", "b"), text_response("first"),
                     text_response("second")};
    f.gateway_->register_provider(std::make_shared<SubagentProbeProvider>(*f.profile_, probe));
    auto module =
        native_module([](const auto &, const auto &) -> Result<JsonValue> { return Error{}; });
    expand_module(module, 4);
    auto catalog = ToolCatalog::create(native_trust(), {module}).value();
    auto view = catalog->view({}, [](auto, auto &, auto *) { return true; }).value();
    auto wait = make_wait_tool();
    MIRA_CHECK(view->register_tool(wait.spec, wait.handler));
    auto loop = f.make_loop({});
    loop.set_tool_registry(view);
    MIRA_CHECK(loop.run(f.spec_, conversation_context()).value().answer == "first");
    f.spec_.task_id = TaskId::generate();
    f.admission_->activate(f.spec_.task_id, f.spec_.task_epoch);
    MIRA_CHECK(loop.run(f.spec_, conversation_context()).value().answer == "second");
    const auto requests = probe->recorded();
    MIRA_CHECK(requests.size() == 4 && requests[0].tools.size() == 2);
    MIRA_CHECK(has(requests[1], "wait") && requests[1].tools.back().tool_id == wait.spec.tool_id);
    MIRA_CHECK(!has(requests[3], "wait") && requests[3].tools.size() == 2);
    return 0;
}

int exercise(bool device) {
    ConversationFixture f;
    auto probe = std::make_shared<SubagentProbe>();
    probe->resolve_tool_names = true;
    f.profile_->capabilities.limits.max_tools_per_request = 4;
    f.gateway_->register_provider(std::make_shared<SubagentProbeProvider>(*f.profile_, probe));
    bool granted = true;
    int calls = 0;
    auto module = native_module([&](const auto &, const auto &) -> Result<JsonValue> {
        ++calls;
        granted = false;
        return JsonValue{JsonValue::Object{{"private", true}}};
    });
    expand_module(module, 140);
    auto catalog = ToolCatalog::create(native_trust(), {module}).value();
    auto view =
        catalog
            ->view({},
                   [&](auto, const auto &tool, auto *) {
                       return tool.name != "extra_1" && (granted || tool.name != "read_status");
                   })
            .value();
    auto wait = make_wait_tool();
    MIRA_CHECK(view->register_tool(wait.spec, wait.handler));
    probe->script = {call("discover_tools", "{}", "a"),
                     call("discover_tools", R"({"query":"read_status"})", "b"),
                     call("load_tools", R"({"names":["extra_1"]})", "c"),
                     call("load_tools", R"({"names":["read_status"]})", "d"),
                     call("read_status", "{}", "e"),
                     text_response(device ? R"({"action":"done","reason":"ok"})" : "done")};
    if (device) {
        auto env = std::make_shared<SimulatorEnvironment>(SimulatorSetup::single_display());
        AgentLoop loop(env, *f.gateway_, {});
        loop.set_event_store(f.events_, f.runtime_, f.spec_.session_id);
        wire_scripted_action_dispatch(loop, f.spec_.session_id, f.events_, f.runtime_);
        loop.set_tool_registry(view);
        f.admission_->activate(f.spec_.task_id, f.spec_.task_epoch);
        ModelDoneVerifier verifier;
        auto result = loop.run(f.spec_, conversation_context(), verifier);
        MIRA_CHECK(result && result.value().outcome == LoopOutcome::Completed);
    } else {
        ConversationLoopConfig config;
        config.limit_mode = ConversationLimitMode::Continuous;
        auto loop = f.make_loop(config);
        loop.set_tool_registry(view);
        auto result = loop.run(f.spec_, conversation_context());
        MIRA_CHECK(result && result.value().outcome == ConversationOutcome::Answered);
    }
    auto requests = probe->recorded();
    MIRA_CHECK(requests.size() == 6 && calls == 1);
    for (std::size_t i = 0; i < requests.size(); ++i) {
        const auto &r = requests[i];
        MIRA_CHECK(r.tools.size() == (i == 4 ? 4 : 3));
        MIRA_CHECK(has(r, "wait") && has(r, "discover_tools") && has(r, "load_tools"));
        MIRA_CHECK(has(r, "read_status") == (i == 4));
    }
    const auto text = [&](std::size_t i) {
        return to_json_string(model_request_to_json(requests[i]));
    };
    MIRA_CHECK(text(1).find("next_offset") != std::string::npos);
    MIRA_CHECK(text(2).find("read_status") != std::string::npos);
    MIRA_CHECK(text(3).find("authorized catalog") != std::string::npos);
    MIRA_CHECK(text(5).find("private") == std::string::npos);
    MIRA_CHECK(view->size() == 141);
    return 0;
}
} // namespace
int main() {
    MIRA_CHECK(control_alias() == 0);
    MIRA_CHECK(compact_profile() == 0);
    MIRA_CHECK(exercise(false) == 0);
    return exercise(true);
}
