#include "host_tool_fixture.hpp"
#include "support/m9_support.hpp"
#include <future>

namespace {
using namespace mira;
using namespace mira::testing;
using namespace std::chrono_literals;

enum class Change {
    None,
    Revoke,
    Removed,
    Equivalent,
    Version,
    Description,
    Risk,
    Substitute,
    InterruptedWrite
};

int exercise(Change change) {
    WorkflowFixture fixture;
    GatedTool gate;
    auto registration = gate.registration();
    CountingTool alternative, writer;
    writer.side_effects = true;
    std::promise<void> entered;
    auto ready = entered.get_future();
    auto source = native_module(
        [&](const JsonValue &args, const OperationContext &ctx) {
            if (gate.entries.load() == 0)
                entered.set_value();
            if (change == Change::Substitute) {
                ++gate.entries;
                Error error;
                error.code = ErrorCode::PlatformError;
                return Result<JsonValue>{error};
            }
            return registration.handler(args, ctx);
        },
        "gate");
    auto &tool = source.manifest.tools.front();
    tool.arguments_schema = registration.spec.parameters_schema;
    tool.result_schema.root = parse_json(R"({"type":"string"})").value();
    if (change == Change::InterruptedWrite)
        tool.side_effect = ActionRisk::R2UserVisible;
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
    if (change == Change::InterruptedWrite) {
        auto &step = definition.steps.front();
        step.verification =
            step_result_predicate(step.id, WorkflowPredicateOp::Eq, JsonValue{"released"});
    }
    if (change == Change::Substitute)
        definition.default_policy = WorkflowPolicy::Recoverable;
    const auto created =
        workflow->create_run(definition, JsonValue{JsonValue::Object{}}, std::nullopt);
    MIRA_CHECK(created);
    const auto id = created.value().run_id;
    MIRA_CHECK(workflow->start_run(id));
    MIRA_CHECK(ready.wait_for(5s) == std::future_status::ready);
    if (change == Change::Substitute) {
        MIRA_CHECK(workflow->wait_run(id, 5s).value().state == WorkflowRunState::WaitingAgent);
    } else {
        MIRA_CHECK(workflow->pause_run(id));
        MIRA_CHECK(workflow->wait_run(id, 5s).value().state == WorkflowRunState::Paused);
    }
    allowed.store(change != Change::Revoke);
    if (change == Change::Removed || change == Change::InterruptedWrite)
        workflow->set_tool_registry(nullptr);
    if (change == Change::Equivalent || change == Change::Description ||
        change == Change::Version) {
        auto &updated = source.manifest.tools.front();
        if (change == Change::Version)
            ++updated.version.patch;
        if (change == Change::Description)
            updated.description = "Changed description";
        auto replacement = ToolCatalog::create(native_trust(), {source}).value();
        workflow->set_tool_registry(
            replacement->view({}, [](auto, const auto &, auto *) { return true; }).value());
    }
    if (change == Change::Risk || change == Change::Substitute) {
        auto replacement = std::make_shared<BuiltinToolRegistry>();
        MIRA_CHECK(register_registration(*replacement, writer.registration("gate")));
        MIRA_CHECK(register_registration(*replacement, alternative.registration("backup")));
        workflow->set_tool_registry(replacement);
        const auto patch = [&](const std::string &target) {
            WorkflowPatchEntry entry;
            entry.target = WorkflowPatchTarget::StepArguments;
            entry.op = WorkflowPatchOp::Set;
            entry.path = definition.steps.front().id.to_string();
            entry.value = tool_step(target, std::nullopt).arguments;
            return workflow->patch_run(id, WorkflowPatchId::generate(), {entry});
        };
        if (change == Change::Substitute) {
            const auto rejected = patch("gate");
            MIRA_CHECK(!rejected && rejected.error().domain_code == 11);
            MIRA_CHECK(!patch("missing"));
            MIRA_CHECK(!patch("toolref:backup"));
            MIRA_CHECK(patch("backup"));
        }
    }
    gate.release.store(true);
    auto resumed = workflow->resume_run(id);
    if (change == Change::InterruptedWrite) {
        MIRA_CHECK(!resumed && resumed.error().code == ErrorCode::ExecutionUncertain);
        MIRA_CHECK(workflow->run_snapshot(id).value().state == WorkflowRunState::Failed);
        MIRA_CHECK(gate.entries.load() == 1);
        return 0;
    }
    MIRA_CHECK(resumed);
    const auto settled = workflow->wait_run(id, 5s);
    MIRA_CHECK(settled);
    const bool repeat = change == Change::None || change == Change::Equivalent;
    const bool replaced = change == Change::Substitute;
    MIRA_CHECK(settled.value().state ==
               (repeat || replaced ? WorkflowRunState::Completed : WorkflowRunState::Failed));
    MIRA_CHECK(gate.entries.load() == (repeat ? 2 : 1));
    MIRA_CHECK(writer.dispatches.load() == 0);
    MIRA_CHECK(alternative.dispatches.load() == (replaced ? 1 : 0));
    if (change == Change::Revoke)
        MIRA_CHECK(!workflow->create_run(definition, JsonValue{JsonValue::Object{}}, std::nullopt));
    if (change == Change::Version || change == Change::Description) {
        const auto next =
            workflow->create_run(definition, JsonValue{JsonValue::Object{}}, std::nullopt);
        MIRA_CHECK(next && workflow->start_run(next.value().run_id));
        MIRA_CHECK(workflow->wait_run(next.value().run_id, 5s).value().state ==
                   WorkflowRunState::Completed);
        MIRA_CHECK(gate.entries.load() == 2);
    }
    return 0;
}
} // namespace
int main() {
    for (auto change :
         {Change::None, Change::Revoke, Change::Removed, Change::Equivalent, Change::Version,
          Change::Description, Change::Risk, Change::Substitute, Change::InterruptedWrite})
        MIRA_CHECK(exercise(change) == 0);
    return 0;
}
