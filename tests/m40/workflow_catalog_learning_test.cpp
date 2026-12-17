#include "host_tool_fixture.hpp"
#include "support/workflow_persistence.hpp"

#include <mira/workflow_tools.hpp>

#include <atomic>
#include <chrono>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

using namespace mira;
using namespace mira::testing;

// M40-07b. Rebuild every owner between attempts. Only the workflow definition
// and the host's audit expectations survive outside the SQLite store.
int main() {
    const auto root = temp_dir("catalog-recovery");
    auto definition = base_definition("catalog-learning");
    definition.schema_version = {1, 1};
    definition.default_policy = WorkflowPolicy::Recoverable;
    definition.steps = {tool_step("toolref:primary", std::nullopt)};
    auto &step = definition.steps.front();
    step.name = "lookup";
    step.arguments = parse_json(R"({"tool":"toolref:primary"})").value();
    WorkflowPatchEntry replace;
    replace.target = WorkflowPatchTarget::StepArguments;
    replace.op = WorkflowPatchOp::Set;
    replace.path = step.id.to_string();
    replace.value = parse_json(R"({"tool":"backup"})").value();
    const auto patch_id = WorkflowPatchId::generate();
    std::string failed_run, recovered_run;
    std::atomic<int> primary_calls{0}, backup_calls{0};
    enum class Attempt { Fail, Recover, Revoked };
    const auto drive = [&](PersistenceHarness &harness, Attempt attempt) -> int {
        auto source = native_module(
            [&](const auto &, const auto &) -> Result<JsonValue> {
                ++primary_calls;
                Error error;
                error.code = ErrorCode::PlatformError;
                error.domain = "mira.test";
                error.safe_message = "primary unavailable";
                return error;
            },
            "primary");
        auto backup = source.manifest.tools.front();
        backup.name = "backup";
        source.manifest.tools.push_back(backup);
        source.handlers.emplace("backup", [&](const auto &, const auto &) -> Result<JsonValue> {
            ++backup_calls;
            return JsonValue{JsonValue::Object{{"ok", true}}};
        });
        const auto catalog = ToolCatalog::create(native_trust(), {source});
        MIRA_CHECK(catalog);
        const auto allowed = std::make_shared<std::atomic_bool>(true);
        const auto view = catalog.value()->view({}, [allowed](auto, const auto &member, auto *) {
            return member.name == "primary" || allowed->load();
        });
        MIRA_CHECK(view);
        auto &workflow = *harness.workflow;
        workflow.set_tool_registry(view.value());
        const bool strict = attempt == Attempt::Fail;
        const auto run = workflow.create_run(
            definition, JsonValue{}, strict ? WorkflowPolicy::Strict : WorkflowPolicy::Recoverable);
        MIRA_CHECK(run);
        const auto id = run.value().run_id;
        auto context = drive_context();
        context.session = harness.session;
        const auto result = workflow.execute_run(id, context);
        MIRA_CHECK(result);
        if (strict) {
            MIRA_CHECK(result.value().state == WorkflowRunState::Failed);
            failed_run = id.to_string();
            return 0;
        }
        MIRA_CHECK(result.value().state == WorkflowRunState::WaitingAgent);
        const auto continuation = workflow.agent_continuation(id);
        MIRA_CHECK(continuation);
        bool found_failure = false, found_recovery = false;
        for (const auto &record : continuation.value().relevant_lessons) {
            MIRA_CHECK(record.statement.find("backup") == std::string::npos);
            MIRA_CHECK(record.statement.find("primary unavailable") == std::string::npos);
            const auto json = parse_json(record.statement);
            MIRA_CHECK(json);
            if (record.kind == MemoryKind::Episode) {
                const auto episode = workflow_episode_from_json(json.value());
                MIRA_CHECK(episode);
                found_failure |=
                    episode.value().run_id == failed_run && episode.value().outcome == "failed";
            } else if (record.kind == MemoryKind::RecoveryLesson) {
                const auto lesson = recovery_lesson_from_json(json.value());
                MIRA_CHECK(lesson && lesson.value().recovered_run_id == recovered_run);
                MIRA_CHECK(lesson.value().recovery.size() == 1);
                const auto &action = lesson.value().recovery.front();
                MIRA_CHECK(action.patch_id == patch_id.to_string());
                MIRA_CHECK(action.patch_digest ==
                           workflow_patch_digest(patch_id, {replace}).to_string());
                MIRA_CHECK(action.targets == std::vector<std::string>{"step_arguments"});
                found_recovery = true;
            }
        }
        MIRA_CHECK(found_failure);
        MIRA_CHECK(found_recovery == (attempt == Attempt::Revoked));
        if (attempt == Attempt::Revoked) {
            // Revoke after retrieval, with the same live view that admitted the run.
            MIRA_CHECK(view.value()->exposed_tools().size() == 2);
            allowed->store(false);
            const auto rejected = workflow.patch_run(id, WorkflowPatchId::generate(), {replace});
            MIRA_CHECK(!rejected && rejected.error().code == ErrorCode::NotFound);
            MIRA_CHECK(workflow.run_snapshot(id).value().state == WorkflowRunState::WaitingAgent);
            MIRA_CHECK(workflow.cancel_run(id));
            return 0;
        }
        const auto patched = workflow.patch_run(id, patch_id, {replace});
        MIRA_CHECK(patched && patched.value().applied);
        MIRA_CHECK(workflow.resume_run(id));
        const auto settled = workflow.wait_run(id, std::chrono::seconds(5));
        MIRA_CHECK(settled && settled.value().state == WorkflowRunState::Completed);
        MIRA_CHECK(backup_calls.load() == 1);
        MIRA_CHECK(workflow.record_recovery_lesson(id));
        recovered_run = id.to_string();
        return 0;
    };
    for (const auto attempt : {Attempt::Fail, Attempt::Recover, Attempt::Revoked}) {
        PersistenceHarness harness(root);
        const int status = drive(harness, attempt);
        harness.close();
        MIRA_CHECK(status == 0);
    }
    MIRA_CHECK(primary_calls.load() == 3 && backup_calls.load() == 1);
    std::error_code ignored;
    std::filesystem::remove_all(root, ignored);
    return 0;
}
