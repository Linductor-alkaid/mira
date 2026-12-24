// Agent repair via the registry and a scripted model tool call.

#include "support/harness_support.hpp"
#include "support/m10_support.hpp"

#include <mira/agent_loop.hpp>
#include <mira/model_gateway.hpp>

#include <chrono>

namespace {

using namespace mira;
using namespace mira::testing;

[[nodiscard]] Result<ToolProposal> proposal_for(const BuiltinToolRegistry &registry,
                                                const std::string &wire_name,
                                                const JsonValue &arguments) {
    for (const auto &spec : registry.exposed_tools()) {
        if (spec.wire_name != wire_name) {
            continue;
        }
        ToolProposal proposal;
        proposal.provider_call_id = ProviderToolCallId{"m10-" + wire_name};
        proposal.tool_id = spec.tool_id;
        proposal.wire_name = spec.wire_name;
        proposal.tool_version = spec.version;
        proposal.arguments = arguments;
        proposal.arguments_digest = canonical_json_digest(arguments);
        proposal.operation_id = OperationId::generate();
        proposal.has_side_effects = spec.has_side_effects;
        return proposal;
    }
    Error error;
    error.code = ErrorCode::NotFound;
    error.safe_message = "tool is not exposed";
    return error;
}

[[nodiscard]] JsonValue patch_arguments(const WorkflowId &workflow_id, const WorkflowRunId &run_id,
                                        const WorkflowPatchId &patch_id,
                                        const std::vector<WorkflowPatchEntry> &entries) {
    JsonValue::Array entry_values;
    for (const auto &entry : entries) {
        JsonValue::Object object;
        object.emplace_back("target", workflow_patch_target_name(entry.target));
        object.emplace_back("op", workflow_patch_op_name(entry.op));
        object.emplace_back("path", entry.path);
        if (!entry.value.is_null()) {
            object.emplace_back("value", entry.value);
        }
        entry_values.emplace_back(JsonValue{std::move(object)});
    }
    JsonValue::Object root;
    root.emplace_back("workflow_id", workflow_id.to_string());
    root.emplace_back("run_id", run_id.to_string());
    root.emplace_back("patch_id", patch_id.to_string());
    root.emplace_back("patch_entries", JsonValue{std::move(entry_values)});
    return JsonValue{std::move(root)};
}

int patch_workflow_tool_executes_through_the_registry() {
    WorkflowFixture fixture;
    CountingTool counter;
    counter.failures_first = 1;
    MIRA_CHECK(register_registration(*fixture.registry_, counter.registration()));
    auto workflow = fixture.make_workflow();
    for (auto &registration : workflow->operation_tool_registrations()) {
        MIRA_CHECK(
            fixture.registry_->register_tool(std::move(registration.spec), registration.handler));
    }

    auto definition = full_policy_definition("patch-tool");
    definition.steps = {tool_step("counter", std::nullopt)};
    const auto created = workflow->create_run(definition, JsonValue{JsonValue::Object{}},
                                              WorkflowPolicy::Recoverable);
    MIRA_CHECK(created.has_value());
    const auto failed = workflow->execute_run(created.value().run_id, drive_context());
    MIRA_CHECK(failed && failed.value().state == WorkflowRunState::WaitingAgent);

    const auto context = plain_loop_context();
    const auto patch_id = WorkflowPatchId::generate();
    const auto submitted =
        proposal_for(*fixture.registry_, "patch_workflow",
                     patch_arguments(definition.workflow_id, created.value().run_id, patch_id,
                                     {parameter_set("mode", JsonValue{"patched"})}));
    MIRA_CHECK(submitted.has_value());
    auto record = fixture.registry_->execute(submitted.value(), context);
    MIRA_CHECK(record.has_value() && !record.value().failed);
    MIRA_CHECK(record.value().result.find("applied")->as_boolean().value() == true);
    MIRA_CHECK(record.value().result.find("run_patch_epoch")->as_integer().value() == 1);

    // The replay through the tool is the idempotent NoOp.
    const auto replayed =
        proposal_for(*fixture.registry_, "patch_workflow",
                     patch_arguments(definition.workflow_id, created.value().run_id, patch_id,
                                     {parameter_set("mode", JsonValue{"patched"})}));
    MIRA_CHECK(replayed.has_value());
    auto replay = fixture.registry_->execute(replayed.value(), context);
    MIRA_CHECK(replay.has_value() && !replay.value().failed);
    MIRA_CHECK(replay.value().result.find("applied")->as_boolean().value() == false);

    // Finish the parked run after the tool-path assertions.
    MIRA_CHECK(workflow->resume_run(created.value().run_id).has_value());
    MIRA_CHECK(workflow->wait_run(created.value().run_id, std::chrono::seconds(10)).value().state ==
               WorkflowRunState::Completed);

    // Strict runs surface the admission rejection as a failed record: a
    // paused Strict boundary rejects the patch.
    GatedTool strict_gate;
    MIRA_CHECK(register_registration(*fixture.registry_, strict_gate.registration("strict-gate")));
    auto strict_definition = full_policy_definition("patch-tool-strict");
    strict_definition.steps = {tool_step("strict-gate", std::nullopt)};
    const auto strict = workflow->create_run(strict_definition, JsonValue{JsonValue::Object{}},
                                             WorkflowPolicy::Strict);
    MIRA_CHECK(strict.has_value());
    MIRA_CHECK(workflow->start_run(strict.value().run_id).has_value());
    while (strict_gate.entries.load() == 0) {
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    MIRA_CHECK(workflow->pause_run(strict.value().run_id).has_value());
    const auto denied = proposal_for(
        *fixture.registry_, "patch_workflow",
        patch_arguments(strict_definition.workflow_id, strict.value().run_id,
                        WorkflowPatchId::generate(), {parameter_set("mode", JsonValue{"x"})}));
    MIRA_CHECK(denied.has_value());
    auto denied_record = fixture.registry_->execute(denied.value(), context);
    MIRA_CHECK(denied_record.has_value() && denied_record.value().failed);
    strict_gate.release.store(true);
    MIRA_CHECK(workflow->resume_run(strict.value().run_id).has_value());
    MIRA_CHECK(workflow->wait_run(strict.value().run_id, std::chrono::seconds(10)).value().state ==
               WorkflowRunState::Completed);
    return 0;
}

int model_initiated_patch_end_to_end() {
    WorkflowFixture fixture;
    CountingTool counter;
    counter.failures_first = 1;
    MIRA_CHECK(register_registration(*fixture.registry_, counter.registration()));
    auto workflow = fixture.make_workflow();

    BuiltinToolSpec patch_spec;
    for (const auto &registration : workflow->operation_tool_registrations()) {
        if (registration.spec.wire_name == "patch_workflow") {
            patch_spec = registration.spec;
            MIRA_CHECK(fixture.registry_->register_tool(registration.spec, registration.handler));
        }
    }
    MIRA_CHECK(!patch_spec.wire_name.empty());

    auto definition = full_policy_definition("model-intervention");
    definition.steps = {tool_step("counter", std::nullopt)};
    const auto created = workflow->create_run(definition, JsonValue{JsonValue::Object{}},
                                              WorkflowPolicy::Recoverable);
    MIRA_CHECK(created.has_value());
    const auto failed = workflow->execute_run(created.value().run_id, drive_context());
    MIRA_CHECK(failed && failed.value().state == WorkflowRunState::WaitingAgent);
    auto profile = std::make_shared<ModelProfile>(
        make_profile(ProtocolDialect::OpenAIResponsesV1, "https://api.test"));
    ModelRouter router;
    router.register_profile(profile);
    ModelGateway gateway(fixture.executor_, router, nullptr, PriceTable{}, ModelGatewayConfig{});
    auto admission = std::make_shared<SimpleAdmissionGate>();
    gateway.set_admission_gate(admission);
    const std::vector<ModelResponse> script = {
        tool_call_response(patch_spec, to_json_string(patch_arguments(
                                           definition.workflow_id, created.value().run_id,
                                           WorkflowPatchId::generate(),
                                           {parameter_set("mode", JsonValue{"model-patch"})}))),
        text_response(R"json({"action":"done","reason":"patched"})json"),
    };
    gateway.register_provider(std::make_shared<RecordingProvider>(profile, script));

    AgentLoopSpec spec;
    spec.task_id = TaskId::generate();
    spec.session_id = fixture.session_id_;
    spec.task_epoch = 1;
    spec.profile_id = profile->id;
    spec.goal = "repair the failed workflow";
    AgentLoop loop(fixture.environment_, gateway);
    loop.set_event_store(fixture.events_, RuntimeId::generate(), fixture.session_id_);
    loop.set_tool_registry(fixture.registry_);
    admission->activate(spec.task_id, spec.task_epoch);

    OperationContext loop_context;
    loop_context.session = fixture.session_id_;
    loop_context.task = spec.task_id;
    loop_context.started_at = Timestamp::now();
    ModelDoneVerifier verifier;
    auto future = fixture.executor_.submit_auto([&loop, &spec, &loop_context, &verifier] {
        return loop.run(spec, loop_context, verifier);
    });
    const auto loop_result = future.get();
    MIRA_CHECK(loop_result.has_value());
    MIRA_CHECK(loop_result.value().outcome == LoopOutcome::Completed);

    const auto patched = workflow->run_snapshot(created.value().run_id);
    MIRA_CHECK(patched && patched.value().state == WorkflowRunState::WaitingAgent);
    MIRA_CHECK(patched.value().run_patch_epoch == 1);
    MIRA_CHECK(workflow->resume_run(created.value().run_id));
    const auto settled = workflow->wait_run(created.value().run_id, std::chrono::seconds(10));
    MIRA_CHECK(settled.has_value());
    MIRA_CHECK(settled.value().state == WorkflowRunState::Completed);
    MIRA_CHECK(workflow->run_snapshot(created.value().run_id).value().run_patch_epoch == 1);
    MIRA_CHECK(counter.dispatches.load() == 2);
    return 0;
}

} // namespace

int main() {
    int (*const scenarios[])() = {
        patch_workflow_tool_executes_through_the_registry,
        model_initiated_patch_end_to_end,
    };
    for (const auto scenario : scenarios) {
        if (const int code = scenario(); code != 0) {
            return code;
        }
    }
    return 0;
}
