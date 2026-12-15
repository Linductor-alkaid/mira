#include "host_tool_fixture.hpp"
#include "support/m9_support.hpp"
#include <future>

namespace {
using namespace mira;
using namespace mira::testing;
using namespace std::chrono_literals;

int exercise(bool revoke) {
    WorkflowFixture fixture;
    GatedTool gate;
    auto registration = gate.registration();
    std::promise<void> entered;
    auto ready = entered.get_future();
    auto source = native_module(
        [&](const JsonValue &args, const OperationContext &ctx) {
            if (gate.entries.load() == 0)
                entered.set_value();
            return registration.handler(args, ctx);
        },
        "gate");
    auto &tool = source.manifest.tools.front();
    tool.arguments_schema = registration.spec.parameters_schema;
    tool.result_schema.root = parse_json(R"({"type":"string"})").value();
    expand_module(source, 140);
    auto catalog = ToolCatalog::create(native_trust(), {source}).value();
    std::atomic_bool allowed{true};
    fixture.registry_ =
        catalog->view({}, [&](auto, const auto &, auto *) { return allowed.load(); }).value();
    auto workflow = fixture.make_workflow();
    auto definition = base_definition("catalog-resume");
    definition.schema_version = {1, 1};
    definition.steps = {tool_step("toolref:gate", std::nullopt)};
    definition.steps.front().name = "lookup";
    const auto created =
        workflow->create_run(definition, JsonValue{JsonValue::Object{}}, std::nullopt);
    MIRA_CHECK(created);
    const auto id = created.value().run_id;
    MIRA_CHECK(workflow->start_run(id));
    MIRA_CHECK(ready.wait_for(5s) == std::future_status::ready);
    MIRA_CHECK(workflow->pause_run(id));
    MIRA_CHECK(workflow->wait_run(id, 5s).value().state == WorkflowRunState::Paused);
    allowed.store(!revoke);
    gate.release.store(true);
    auto resumed = workflow->resume_run(id);
    MIRA_CHECK(resumed);
    const auto settled = workflow->wait_run(id, 5s);
    MIRA_CHECK(settled);
    MIRA_CHECK(settled.value().state ==
               (revoke ? WorkflowRunState::Failed : WorkflowRunState::Completed));
    MIRA_CHECK(gate.entries.load() == (revoke ? 1 : 2));
    if (revoke)
        MIRA_CHECK(!workflow->create_run(definition, JsonValue{JsonValue::Object{}}, std::nullopt));
    return 0;
}
} // namespace
int main() {
    MIRA_CHECK(exercise(false) == 0);
    return exercise(true);
}
