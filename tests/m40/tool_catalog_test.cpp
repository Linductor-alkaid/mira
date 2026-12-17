#include "host_tool_fixture.hpp"
#include "support/test.hpp"
#include <mira/tool_module_exposure.hpp>
#include <stdexcept>

using namespace mira;
using namespace mira::testing;

int main() {
    bool allowed = true;
    int calls = 0;
    auto source =
        native_module([&](const JsonValue &, const OperationContext &) -> Result<JsonValue> {
            ++calls;
            if (calls == 2)
                throw std::runtime_error("private");
            if (calls == 3)
                return JsonValue{true};
            if (calls == 4)
                return JsonValue{JsonValue::Object{{"large", std::string(128, 'x')}}};
            if (calls == 5)
                allowed = false;
            return JsonValue{JsonValue::Object{{"status", "ready"}}};
        });
    const auto trust = native_trust();
    MIRA_CHECK(!ToolCatalog::create({}, {source}));
    auto bad = source;
    bad.manifest.origin = ToolModuleOrigin::BuiltIn;
    MIRA_CHECK(!ToolCatalog::create(trust, {bad}));
    bad = source;
    bad.handlers.clear();
    MIRA_CHECK(!ToolCatalog::create(trust, {bad}));
    bad = source;
    bad.manifest.resources = {};
    MIRA_CHECK(!ToolCatalog::create(trust, {bad}));
    bad = source;
    bad.manifest.module_id = "fixture.other";
    auto both = trust;
    both.host_provided_allowlist.push_back("fixture.other");
    MIRA_CHECK(!ToolCatalog::create(both, {source, bad}));
    MIRA_CHECK(!ToolCatalog::create(
        trust, {native_module(source.handlers.begin()->second, "load_tools")}));
    expand_module(source);
    source.manifest.required_capabilities = {"env.screen.capture"};
    auto built = ToolCatalog::create(trust, {source});
    MIRA_CHECK(built);
    auto catalog = built.value();
    EnvironmentCapabilities screen;
    screen.screen_capture = true;
    bool arguments_allowed = true;
    ToolGrant grant = [&](auto module, const ModuleToolSpec &member, const JsonValue *args) {
        return module == "fixture.desktop" && member.name == "read_status" && allowed &&
               (!args || arguments_allowed);
    };
    MIRA_CHECK(!catalog->view(screen, {}));
    MIRA_CHECK(catalog->view({}, grant).value()->exposed_tools().empty());
    auto view = catalog->view(screen, grant).value();
    auto denied = catalog->view(screen, [](auto, auto &, auto *) -> bool { throw 1; }).value();
    MIRA_CHECK(denied->exposed_tools().empty());
    auto tools = view->exposed_tools();
    MIRA_CHECK(tools.size() == 1);
    const auto &tool = tools.front();
    const auto &m = source.manifest;
    MIRA_CHECK(tool.tool_id ==
               derive_module_tool_id(m.module_id, tool_module_manifest_digest(m), tool.wire_name));
    MIRA_CHECK(tool.spec_digest == module_tool_spec_digest(m.module_id, m.tools.front()));
    auto duplicate = make_wait_tool();
    duplicate.spec.wire_name = tool.wire_name;
    MIRA_CHECK(!view->register_tool(duplicate.spec, duplicate.handler));
    ToolProposal proposal;
    proposal.tool_id = tool.tool_id;
    proposal.wire_name = tool.wire_name;
    proposal.tool_version = tool.version;
    proposal.arguments = JsonValue{JsonValue::Object{}};
    auto context = make_control_context();
    auto invoke = [&] {
        proposal.operation_id = OperationId::generate();
        return view->execute(proposal, context);
    };
    allowed = false;
    MIRA_CHECK(view->exposed_tools().empty() && invoke().value().failed && calls == 0);
    allowed = true;
    arguments_allowed = false;
    MIRA_CHECK(invoke().value().failed && calls == 0);
    arguments_allowed = true;
    context.cancellation_requested = [] { return true; };
    MIRA_CHECK(!invoke() && calls == 0);
    context.cancellation_requested = {};
    MIRA_CHECK(!invoke().value().failed && calls == 1);
    MIRA_CHECK(!view->execute(proposal, context) && calls == 1);
    for (int expected = 2; expected <= 5; ++expected) {
        MIRA_CHECK(invoke().value().failed && calls == expected);
    }
    MIRA_CHECK(view->exposed_tools().empty());
    return 0;
}
