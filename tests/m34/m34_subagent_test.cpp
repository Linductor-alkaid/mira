#include "support/subagent_test_support.hpp"
#include "support/test.hpp"

namespace {
using namespace mira;
using namespace mira::testing;

int child_result_wakes_parent_and_preserves_history() {
    ConversationFixture fixture;
    AdmittedTask task{fixture};
    auto log = std::make_shared<SubagentTestLog>();
    auto artifacts = std::make_shared<MemoryArtifactStore>();
    auto probe = std::make_shared<SubagentProbe>();
    probe->blocked = true;
    SubagentCoordinator owner(fixture.executor_, task.snapshot, log, artifacts, fixture.runtime_);
    MIRA_CHECK(owner.register_profile(subagent_profile(probe)));
    const auto tools = register_subagent_tools(owner, *fixture.registry_);
    MIRA_CHECK(tools.size() == 3);
    fixture.use_provider(
        {tool_call_response(tools[0], R"({"profile":"reader","prompt":"private child prompt"})"),
         text_response("waiting for the child"), text_response("final integrated answer")});
    auto started = task.start(owner);
    MIRA_CHECK(started);
    MIRA_CHECK(probe->wait_entered());
    MIRA_CHECK(log->wait("SubagentParentWaiting"));
    MIRA_CHECK(started.value().wait_for(0ms) != std::future_status::ready);
    probe->release();
    MIRA_CHECK(started.value().wait_for(3s) == std::future_status::ready);
    const auto result = started.value().get();
    MIRA_CHECK(result && result.value().outcome == ConversationOutcome::Answered);
    MIRA_CHECK(result.value().answer == "final integrated answer");
    MIRA_CHECK(result.value().total_turns == 3);
    const auto requests = fixture.provider_->requests();
    MIRA_CHECK(requests.size() == 3);
    MIRA_CHECK(task.snapshot.epoch == 0 && requests.front().task_id == task.snapshot.id);
    MIRA_CHECK(requests.front().input.front().provenance.source == "mira.task.system.v1");
    const auto prompt = fixture.provider_->request_text(0);
    MIRA_CHECK(prompt.find("Request: Review the release") != std::string::npos);
    MIRA_CHECK(prompt.find("Task constraint: Check the archive") != std::string::npos);
    MIRA_CHECK(prompt.find("Task constraint: Keep the originals") != std::string::npos);
    const auto current = task.runtime.task_snapshot(task.snapshot.id);
    MIRA_CHECK(current && current.value().state == TaskState::Observing &&
               current.value().control_sequence > task.snapshot.control_sequence &&
               !current.value().terminal_outcome);
    MIRA_CHECK(requests[2].input.size() == 6);
    MIRA_CHECK(std::holds_alternative<ToolCallPart>(requests[2].input[2].content.front()));
    MIRA_CHECK(std::holds_alternative<ToolResultPart>(requests[2].input[3].content.front()));
    MIRA_CHECK(requests[2].input[4].role == ModelRole::Assistant);
    MIRA_CHECK(requests[2].input[5].role == ModelRole::User);
    MIRA_CHECK(requests[2].input[5].provenance.source == "mira.conversation-loop.continuation.v1");
    MIRA_CHECK(fixture.provider_->request_text(2).find("child finding") != std::string::npos);
    const auto child_requests = probe->recorded();
    MIRA_CHECK(child_requests.size() == 1 && child_requests[0].tools.empty());
    MIRA_CHECK(child_requests[0].task_id != task.snapshot.id);
    MIRA_CHECK(child_requests[0].input.front().provenance.source == "test.child.system.v1");
    MIRA_CHECK(log->count("SubagentResultClaimed") == 1);
    MIRA_CHECK(log->count("SubagentResultUsedForJudgment") == 1);
    const auto handle = spawned_handle(*log, task.snapshot.session_id);
    MIRA_CHECK(handle);
    const auto snapshot = owner.get(*handle);
    MIRA_CHECK(snapshot && snapshot.value().claimed && snapshot.value().used_for_judgment &&
               snapshot.value().result_artifact);
    MIRA_CHECK(snapshot.value().status == SubagentStatus::Answered);
    const auto artifact = artifacts->open(*snapshot.value().result_artifact);
    MIRA_CHECK(artifact && artifact.value().size() == std::string("child finding").size());
    EventQuery query;
    query.session_id = task.snapshot.session_id;
    const auto page = log->read(query);
    MIRA_CHECK(page);
    // DEC-104: the parent's AssistantSpeech events carry the model-produced
    // tool call arguments (spawn prompt included, classified Internal); no
    // other event type may quote them, and the child's own answer text never
    // reaches the parent session's events at all.
    bool spawn_prompt_in_speech = false;
    for (const auto &event : page.value().events) {
        if (event.payload.type == "AssistantSpeech") {
            if (event.payload.data.find("private child prompt") != std::string::npos) {
                spawn_prompt_in_speech = true;
            }
        } else {
            MIRA_CHECK(event.payload.data.find("private child prompt") == std::string::npos);
        }
        MIRA_CHECK(event.payload.data.find("child finding") == std::string::npos);
    }
    MIRA_CHECK(spawn_prompt_in_speech);
    MIRA_CHECK(owner.close());
    MIRA_CHECK(owner.close());
    return 0;
}

int claimed_result_is_not_used_when_parent_request_audit_fails() {
    ConversationFixture fixture;
    AdmittedTask task{fixture};
    auto log = std::make_shared<SubagentTestLog>();
    auto artifacts = std::make_shared<MemoryArtifactStore>();
    auto probe = std::make_shared<SubagentProbe>();
    log->fail_after("SubagentResultClaimed", "SubagentResultUsedForJudgment");
    SubagentCoordinator owner(fixture.executor_, task.snapshot, log, artifacts, fixture.runtime_);
    MIRA_CHECK(owner.register_profile(subagent_profile(probe)));
    const auto tools = register_subagent_tools(owner, *fixture.registry_);
    fixture.use_provider(
        {tool_call_response(tools[0], R"({"profile":"reader","prompt":"private child prompt"})"),
         text_response("waiting for the child"), text_response("must not reach the provider")});
    auto started = task.start(owner);
    MIRA_CHECK(started);
    MIRA_CHECK(started.value().wait_for(3s) == std::future_status::ready);
    const auto result = started.value().get();
    MIRA_CHECK(!result && result.error().code == ErrorCode::DataLoss);
    const auto handle = spawned_handle(*log, task.snapshot.session_id);
    MIRA_CHECK(handle);
    const auto snapshot = owner.get(*handle);
    MIRA_CHECK(snapshot && snapshot.value().claimed && !snapshot.value().used_for_judgment);
    MIRA_CHECK(log->count("SubagentResultClaimed") == 1);
    MIRA_CHECK(log->count("SubagentResultUsedForJudgment") == 0);
    MIRA_CHECK(fixture.provider_->requests().size() == 2);
    MIRA_CHECK(owner.close().error().code == ErrorCode::DataLoss);
    return 0;
}

int only_one_execution_can_claim_an_admitted_task() {
    ConversationFixture fixture;
    AdmittedTask task{fixture};
    auto log = std::make_shared<SubagentTestLog>();
    auto artifacts = std::make_shared<MemoryArtifactStore>();
    fixture.use_provider({text_response("internal report")});
    // A stale identity cannot take the task. Snapshot content is not an input channel.
    auto stale = task.snapshot;
    ++stale.epoch;
    SubagentCoordinator wrong(fixture.executor_, stale, log, artifacts, fixture.runtime_);
    MIRA_CHECK(!task.start(wrong) && wrong.close());
    MIRA_CHECK(fixture.provider_->requests().empty());
    auto edited = task.snapshot;
    edited.user_constraints = {"invented constraint"};
    SubagentCoordinator first(fixture.executor_, edited, log, artifacts, fixture.runtime_);
    SubagentCoordinator duplicate(fixture.executor_, task.snapshot, log, artifacts,
                                  fixture.runtime_);
    auto started = task.start(first);
    MIRA_CHECK(started);
    const auto refused = task.start(duplicate);
    MIRA_CHECK(!refused && refused.error().code == ErrorCode::InvalidState && duplicate.close());
    const auto late = task.runtime.reject_task_start(task.snapshot.id, refused.error());
    MIRA_CHECK(late && late.value().outcome(3s).value().status == SettlementStatus::NoOp);
    MIRA_CHECK(started.value().wait_for(3s) == std::future_status::ready);
    MIRA_CHECK(started.value().get().value().outcome == ConversationOutcome::Answered);
    MIRA_CHECK(first.close() && fixture.provider_->requests().size() == 1);
    MIRA_CHECK(fixture.provider_->request_text(0).find("invented constraint") == std::string::npos);
    MIRA_CHECK(fixture.provider_->request_text(0).find("Check the archive") != std::string::npos);
    return 0;
}

int multiple_children_progress_without_default_pool_workers() {
    ConversationFixture fixture;
    AdmittedTask task{fixture};
    auto log = std::make_shared<SubagentTestLog>();
    auto artifacts = std::make_shared<MemoryArtifactStore>();
    auto probe = std::make_shared<SubagentProbe>();
    SubagentCoordinator owner(fixture.executor_, task.snapshot, log, artifacts, fixture.runtime_);
    MIRA_CHECK(owner.register_profile(subagent_profile(probe)));
    const auto tools = register_subagent_tools(owner, *fixture.registry_);
    auto response = tool_call_response(tools[0], R"({"profile":"reader","prompt":"a"})", "a");
    auto second = tool_call_response(tools[0], R"({"profile":"reader","prompt":"b"})", "b");
    response.output.push_back(second.output.front());
    fixture.use_provider(
        {response, text_response("joined"), text_response("joined"), text_response("joined")});
    // Claiming the task is a Runtime control command. Hold the first tool calls
    // until both default workers are occupied, then run the parent and children.
    std::promise<void> dispatch;
    log->on_append = [gate = dispatch.get_future().share()](const AppendRequest &event) {
        if (event.payload.type == "AssistantSpeech")
            gate.wait();
    };
    const auto started = task.start(owner);
    MIRA_CHECK(started);
    std::promise<void> release;
    const auto gate = release.get_future().share();
    std::promise<void> first_entered;
    std::promise<void> other_entered;
    auto first_ready = first_entered.get_future();
    auto other_ready = other_entered.get_future();
    auto first = fixture.executor_.submit_auto([gate, &first_entered] {
        first_entered.set_value();
        gate.wait();
    });
    auto other = fixture.executor_.submit_auto([gate, &other_entered] {
        other_entered.set_value();
        gate.wait();
    });
    const bool busy = first_ready.wait_for(3s) == std::future_status::ready &&
                      other_ready.wait_for(3s) == std::future_status::ready;
    dispatch.set_value();
    const auto ready = started.value().wait_for(3s) == std::future_status::ready;
    release.set_value();
    first.get();
    other.get();
    MIRA_CHECK(busy && ready);
    const auto result = started.value().get();
    MIRA_CHECK(result && result.value().outcome == ConversationOutcome::Answered);
    MIRA_CHECK(probe->recorded().size() == 2);
    MIRA_CHECK(log->count("SubagentSettled") == 2 && log->count("SubagentResultClaimed") == 2);
    MIRA_CHECK(owner.close());
    return 0;
}

int child_failures_are_structured() {
    for (int mode = 0; mode < 2; ++mode) {
        ConversationFixture fixture;
        AdmittedTask task{fixture};
        auto log = std::make_shared<SubagentTestLog>();
        auto probe = std::make_shared<SubagentProbe>();
        probe->throws = mode == 0;
        probe->fails = mode == 1;
        SubagentCoordinator owner(fixture.executor_, task.snapshot, log,
                                  std::make_shared<MemoryArtifactStore>(), fixture.runtime_);
        MIRA_CHECK(owner.register_profile(subagent_profile(probe)));
        const auto tools = register_subagent_tools(owner, *fixture.registry_);
        fixture.use_provider(
            {tool_call_response(tools[0], R"({"profile":"reader","prompt":"test"})"),
             text_response("handled failure"), text_response("handled failure")});
        const auto started = task.start(owner);
        MIRA_CHECK(started && started.value().wait_for(3s) == std::future_status::ready);
        MIRA_CHECK(started.value().get());
        const auto handle = spawned_handle(*log, task.snapshot.session_id);
        MIRA_CHECK(handle);
        const auto snapshot = owner.get(*handle);
        MIRA_CHECK(snapshot && snapshot.value().status == SubagentStatus::Failed);
        MIRA_CHECK(snapshot.value().answer.empty());
        MIRA_CHECK(snapshot.value().safe_summary.find("private") == std::string::npos);
        bool saw_failure = false;
        for (const auto &request : fixture.provider_->requests()) {
            const auto text = to_json_string(model_request_to_json(request));
            saw_failure = saw_failure || text.find("subagent-result") != std::string::npos;
        }
        MIRA_CHECK(saw_failure);
        MIRA_CHECK(owner.close());
    }
    return 0;
}
} // namespace

int main() {
    for (const auto test :
         {child_result_wakes_parent_and_preserves_history,
          only_one_execution_can_claim_an_admitted_task,
          claimed_result_is_not_used_when_parent_request_audit_fails,
          multiple_children_progress_without_default_pool_workers, child_failures_are_structured}) {
        if (const auto result = test(); result != 0)
            return result;
    }
    return 0;
}
