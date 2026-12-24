#include "support/subagent_test_support.hpp"
#include "../m28/m28_support.hpp"
#include "support/test.hpp"

#include <mira/adapters/simulator/simulator_environment.hpp>
#include <mira/runtime.hpp>

#include <atomic>
#include <chrono>
#include <memory>

namespace {
using namespace mira;
using namespace std::chrono_literals;
using mira::testing::SubagentProbe;
using mira::testing::SubagentProbeProvider;
using mira::testing::text_response;

int runtime_owns_task_role_activation() {
    MiraRuntime runtime;
    MIRA_CHECK(runtime.initialize());
    auto session =
        runtime.open_session(std::make_shared<adapters::simulator::SimulatorEnvironment>());
    MIRA_CHECK(session && session.value().command.outcome(3s));

    auto submitted = runtime.submit_task(session.value().id, {"Inspect the environment", {}});
    MIRA_CHECK(submitted);
    const auto admitted = submitted.value().command.outcome(3s);
    MIRA_CHECK(admitted && admitted.value().task);

    auto profile = std::make_shared<ModelProfile>(
        mira::testing::make_profile(ProtocolDialect::OpenAIResponsesV1, "https://api.test"));
    ModelRouter router;
    router.register_profile(profile);
    auto probe = std::make_shared<SubagentProbe>();
    probe->script = {text_response("task finding")};
    auto provider = std::make_shared<SubagentProbeProvider>(*profile, probe);

    TaskAgentRuntimeConfig config;
    config.router = std::move(router);
    config.providers = {provider};
    config.profile = profile->id;
    config.events = std::make_shared<MemoryEventStore>();
    config.artifacts = std::make_shared<MemoryArtifactStore>();
    MIRA_CHECK(runtime.configure_task_agent_runtime(std::move(config)));
    const auto activated = runtime.activate_task_agent(TaskAgentActivationRequest{
        admitted.value().task->id, TaskAgentTrigger::Decision, {}});
    MIRA_CHECK(activated && activated.value().trigger == TaskAgentTrigger::Decision);
    MIRA_CHECK(activated.value().result.wait_for(3s) == std::future_status::ready);
    const auto result = activated.value().result.get();
    MIRA_CHECK(result && result.value().outcome == ConversationOutcome::Answered);
    MIRA_CHECK(runtime.close_task_agent_runtime(3s));
    MIRA_CHECK(runtime.finish_shutdown().clean);
    return 0;
}



int interaction_entry_does_not_activate_task_agent() {
    m28::CoordinatorFixture fixture;
    auto profile = std::make_shared<ModelProfile>(
        mira::testing::make_profile(ProtocolDialect::OpenAIResponsesV1, "https://api.test"));
    ModelRouter router;
    router.register_profile(profile);
    auto probe = std::make_shared<SubagentProbe>();
    auto provider = std::make_shared<SubagentProbeProvider>(*profile, probe);

    TaskAgentRuntimeConfig config;
    config.router = std::move(router);
    config.providers = {provider};
    config.profile = profile->id;
    config.events = fixture.events_;
    config.artifacts = std::make_shared<MemoryArtifactStore>();
    MIRA_CHECK(fixture.runtime_->configure_task_agent_runtime(std::move(config)));
    MIRA_CHECK(fixture.start());

    auto principal = m28::make_principal();
    auto input = fixture.envelope("external-entry", "Inspect the environment", principal);
    input.requested_intent = RouteIntent::NewTask;
    const auto submitted = fixture.submit(input);
    MIRA_CHECK(submitted && submitted.value().task_id);

    // The interaction boundary admits and records the input, but it does not
    // turn an external message into a task-agent activation. The future
    // external-agent/decision-agent handoff must be the caller of the task
    // activation boundary.
    const auto task = fixture.runtime_->task_snapshot(*submitted.value().task_id);
    MIRA_CHECK(task && task.value().state == TaskState::Idle);
    MIRA_CHECK(probe->recorded().empty());
    MIRA_CHECK(fixture.runtime_->close_task_agent_runtime(3s));
    return 0;
}

AgentRoleRuntimeConfig role_config(mira::testing::ConversationFixture &fixture,
                                   const std::shared_ptr<IEventStore> &events) {
    AgentRoleRuntimeConfig config{events};
    auto &loop = config.loop.emplace();
    loop.router = fixture.router_;
    loop.providers = {fixture.provider_};
    loop.profile = fixture.profile_->id;
    loop.tools = fixture.registry_;
    return config;
}

TaskAgentRuntimeConfig task_config(mira::testing::ConversationFixture &fixture,
                                   const std::shared_ptr<IEventStore> &log) {
    TaskAgentRuntimeConfig config;
    config.router = fixture.router_;
    config.providers = {fixture.provider_};
    config.profile = fixture.profile_->id;
    config.tools = fixture.registry_;
    config.events = log;
    config.artifacts = std::make_shared<MemoryArtifactStore>();
    return config;
}

int internal_roles_handoff_without_public_entry_or_implicit_task() {
    mira::testing::ConversationFixture fixture;
    fixture.use_provider({mira::testing::tool_call_response(fixture.echo_spec(),
                                                            R"({"message":"private tool data"})"),
                          text_response("task finding"), text_response("decision noted")});
    mira::testing::AdmittedTask task(fixture);
    auto &runtime = task.runtime;
    auto log = std::make_shared<mira::testing::SubagentTestLog>();
    std::string offered;
    log->on_append = [&](const AppendRequest &request) {
        if (request.payload.type == "MiraAgentRoleDecisionOffered" &&
            request.task_id == task.snapshot.id)
            offered = request.payload.data;
    };
    MIRA_CHECK(runtime.configure_agent_role_runtime(role_config(fixture, log)));
    MIRA_CHECK(runtime.configure_task_agent_runtime(task_config(fixture, log)));
    const auto accepted = runtime.accept_external_agent_message({"m-1", "hello from outside"});
    MIRA_CHECK(accepted && !accepted.value().offered_to_decision);
    MIRA_CHECK(runtime.offer_agent_signal_to_decision({"m-1", "relevant external fact"}));
    const auto outward = runtime.agent_role_context(AgentRole::Outward);
    const auto decision = runtime.agent_role_context(AgentRole::Decision);
    MIRA_CHECK(outward.message_count == 1 && outward.message_ids.front() == "m-1");
    MIRA_CHECK(decision.message_count == 1 && decision.message_ids.front() == "m-1");
    const auto task_before = runtime.task_snapshot(task.snapshot.id);
    MIRA_CHECK(task_before && task_before.value().state == TaskState::Idle);
    MIRA_CHECK(fixture.provider_->requests().empty());

    const auto activated =
        runtime.dispatch_decision_task({task.snapshot.id, TaskAgentTrigger::Immediate, {}});
    MIRA_CHECK(activated && activated.value().trigger == TaskAgentTrigger::Decision);
    MIRA_CHECK(activated.value().result.wait_for(3s) == std::future_status::ready);
    const auto result = activated.value().result.get();
    MIRA_CHECK(result && result.value().outcome == ConversationOutcome::Answered);
    const auto inbox = runtime.agent_role_context(AgentRole::Decision);
    MIRA_CHECK(inbox.message_count == 2 && inbox.message_ids.front() == "m-1");
    MIRA_CHECK(fixture.provider_->requests().size() == 2);
    MIRA_CHECK(runtime.agent_role_context(AgentRole::Outward).message_count == 1);
    MIRA_CHECK(offered.find(inbox.message_ids.back()) != std::string::npos);
    MIRA_CHECK(offered.find("task finding") == std::string::npos);
    MIRA_CHECK(offered.find("private tool data") == std::string::npos);
    const auto turn = runtime.advance_decision_agent(inbox.message_ids.back());
    MIRA_CHECK(turn && turn.value().wait_for(3s) == std::future_status::ready);
    MIRA_CHECK(turn.value().get() && fixture.provider_->requests().size() == 3);
    const auto input = fixture.provider_->request_text(2);
    MIRA_CHECK(input.find(task.snapshot.id.to_string()) != std::string::npos);
    MIRA_CHECK(input.find("task finding") != std::string::npos);
    MIRA_CHECK(input.find(inbox.message_ids.back()) != std::string::npos);
    MIRA_CHECK(input.find(R"("source_role":"task")") != std::string::npos);
    MIRA_CHECK(input.find(R"("loop_outcome":"Answered")") != std::string::npos);
    MIRA_CHECK(input.find(R"("task_state":"Observing")") != std::string::npos);
    MIRA_CHECK(input.find(R"("tool_executions":1)") != std::string::npos);
    MIRA_CHECK(input.find("private tool data") == std::string::npos);
    MIRA_CHECK(input.find("hello from outside") == std::string::npos);
    const auto actual = runtime.task_snapshot(task.snapshot.id);
    MIRA_CHECK(actual && actual.value().state == TaskState::Observing);
    MIRA_CHECK(!actual.value().terminal_outcome && !actual.value().completion_evidence);
    MIRA_CHECK(runtime.finish_shutdown().clean);
    return 0;
}

int cancellation_during_parent_settlement_suppresses_report() {
    mira::testing::ConversationFixture fixture;
    fixture.use_provider({text_response("late finding")});
    std::atomic<bool> cancelled{false};
    mira::testing::AdmittedTask task(fixture);
    auto log = std::make_shared<mira::testing::SubagentTestLog>();
    log->on_append = [&](const AppendRequest &request) {
        if (request.payload.type == "SubagentParentSettled")
            cancelled.store(true);
    };
    MIRA_CHECK(task.runtime.configure_agent_role_runtime(role_config(fixture, log)));
    MIRA_CHECK(task.runtime.configure_task_agent_runtime(task_config(fixture, log)));
    OperationContext context;
    context.cancellation_requested = [&] { return cancelled.load(); };
    const auto activated = task.runtime.activate_task_agent(task.snapshot.id, context);
    MIRA_CHECK(activated && activated.value().result.wait_for(3s) == std::future_status::ready);
    MIRA_CHECK(cancelled.load() && fixture.provider_->requests().size() == 1);
    const auto result = activated.value().result.get();
    MIRA_CHECK(result && result.value().outcome == ConversationOutcome::Cancelled);
    MIRA_CHECK(result.value().answer.empty());
    MIRA_CHECK(task.runtime.agent_role_context(AgentRole::Decision).message_count == 0);
    MIRA_CHECK(task.runtime.finish_shutdown().clean);
    return 0;
}

int closed_decision_role_cannot_start_a_task() {
    mira::testing::ConversationFixture fixture;
    fixture.use_provider({text_response("must not run")});
    mira::testing::AdmittedTask task(fixture);
    auto log = std::make_shared<mira::testing::SubagentTestLog>();
    MIRA_CHECK(task.runtime.configure_agent_role_runtime(role_config(fixture, log)));
    MIRA_CHECK(task.runtime.configure_task_agent_runtime(task_config(fixture, log)));
    MIRA_CHECK(task.runtime.close_agent_role_runtime(3s));
    const auto rejected =
        task.runtime.dispatch_decision_task({task.snapshot.id, TaskAgentTrigger::Decision, {}});
    MIRA_CHECK(!rejected && rejected.error().code == ErrorCode::InvalidState);
    const auto actual = task.runtime.task_snapshot(task.snapshot.id);
    MIRA_CHECK(actual && actual.value().state == TaskState::Idle);
    MIRA_CHECK(fixture.provider_->requests().empty());
    MIRA_CHECK(task.runtime.finish_shutdown().clean);
    return 0;
}

int task_failure_and_handoff_failure_are_distinct(bool reject_offer) {
    mira::testing::ConversationFixture fixture;
    fixture.use_provider({mira::testing::refused_response(), text_response("decision noted")});
    mira::testing::AdmittedTask task(fixture);
    auto log = std::make_shared<mira::testing::SubagentTestLog>();
    if (reject_offer)
        log->fail_on("MiraAgentRoleDecisionOffered");
    MIRA_CHECK(task.runtime.configure_agent_role_runtime(role_config(fixture, log)));
    MIRA_CHECK(task.runtime.configure_task_agent_runtime(task_config(fixture, log)));
    const auto activated =
        task.runtime.activate_task_agent({task.snapshot.id, TaskAgentTrigger::Scheduled, {}});
    MIRA_CHECK(activated && activated.value().result.wait_for(3s) == std::future_status::ready);
    const auto result = activated.value().result.get();
    const auto decision = task.runtime.agent_role_context(AgentRole::Decision);
    MIRA_CHECK(fixture.provider_->requests().size() == 1);
    if (reject_offer) {
        MIRA_CHECK(!result && result.error().code == ErrorCode::DataLoss);
        MIRA_CHECK(decision.message_count == 0);
    } else {
        MIRA_CHECK(result && result.value().outcome == ConversationOutcome::Failed);
        MIRA_CHECK(decision.message_count == 1);
        const auto turn = task.runtime.advance_decision_agent(decision.message_ids.front());
        MIRA_CHECK(turn && turn.value().wait_for(3s) == std::future_status::ready);
        MIRA_CHECK(turn.value().get() && fixture.provider_->requests().size() == 2);
        MIRA_CHECK(fixture.provider_->request_text(1).find(R"("loop_outcome":"Failed")") !=
                   std::string::npos);
    }
    const auto actual = task.runtime.task_snapshot(task.snapshot.id);
    MIRA_CHECK(actual && actual.value().state == TaskState::Observing);
    MIRA_CHECK(task.runtime.finish_shutdown().clean);
    return 0;
}

int role_turns_are_explicit_and_share_conversation_loop() {
    MiraRuntime runtime;
    MIRA_CHECK(runtime.initialize());
    auto events = std::make_shared<MemoryEventStore>();

    auto profile = std::make_shared<ModelProfile>(
        mira::testing::make_profile(ProtocolDialect::OpenAIResponsesV1, "https://api.test"));
    ModelRouter router;
    router.register_profile(profile);
    auto probe = std::make_shared<SubagentProbe>();
    probe->script = {text_response("outward answer"), text_response("decision answer")};
    auto provider = std::make_shared<SubagentProbeProvider>(*profile, probe);

    AgentRoleLoopConfig loop;
    loop.router = std::move(router);
    loop.providers = {provider};
    loop.profile = profile->id;
    AgentRoleRuntimeConfig role_config{events};
    role_config.loop = std::move(loop);
    MIRA_CHECK(runtime.configure_agent_role_runtime(std::move(role_config)));

    const auto accepted = runtime.accept_external_agent_message({"m-loop", "hello"});
    MIRA_CHECK(accepted);
    MIRA_CHECK(probe->recorded().empty());

    const auto outward = runtime.advance_outward_agent("m-loop");
    MIRA_CHECK(outward);
    MIRA_CHECK(outward.value().wait_for(3s) == std::future_status::ready);
    const auto outward_result = outward.value().get();
    MIRA_CHECK(outward_result &&
              outward_result.value().outcome == ConversationOutcome::Answered);

    MIRA_CHECK(runtime.offer_agent_signal_to_decision({"m-loop", "decision input"}));
    const auto decision = runtime.advance_decision_agent("m-loop");
    MIRA_CHECK(decision);
    MIRA_CHECK(decision.value().wait_for(3s) == std::future_status::ready);
    const auto decision_result = decision.value().get();
    MIRA_CHECK(decision_result &&
              decision_result.value().outcome == ConversationOutcome::Answered);
    MIRA_CHECK(probe->recorded().size() == 2);

    MIRA_CHECK(runtime.close_agent_role_runtime(3s));
    MIRA_CHECK(runtime.finish_shutdown().clean);
    return 0;
}

int role_turn_cancel_discards_late_answers_without_closing() {
    MiraRuntime runtime;
    MIRA_CHECK(runtime.initialize());
    auto events = std::make_shared<MemoryEventStore>();

    auto profile = std::make_shared<ModelProfile>(
        mira::testing::make_profile(ProtocolDialect::OpenAIResponsesV1, "https://api.test"));
    ModelRouter router;
    router.register_profile(profile);
    auto probe = std::make_shared<SubagentProbe>();
    probe->blocked = true;
    auto provider = std::make_shared<SubagentProbeProvider>(*profile, probe);

    AgentRoleLoopConfig loop;
    loop.router = std::move(router);
    loop.providers = {provider};
    loop.profile = profile->id;
    AgentRoleRuntimeConfig role_config{events};
    role_config.loop = std::move(loop);
    MIRA_CHECK(runtime.configure_agent_role_runtime(std::move(role_config)));

    MIRA_CHECK(runtime.accept_external_agent_message({"m-cancel", "cancel me"}));
    const auto cancellation = runtime.advance_outward_agent("m-cancel");
    MIRA_CHECK(cancellation && probe->wait_entered());
    MIRA_CHECK(runtime.cancel_agent_role_turns());
    MIRA_CHECK(cancellation.value().wait_for(3s) == std::future_status::ready);
    const auto cancelled = cancellation.value().get();
    MIRA_CHECK(cancelled && cancelled.value().outcome == ConversationOutcome::Cancelled);

    {
        const std::lock_guard lock(probe->mutex);
        probe->entered = false;
        probe->ignore_cancel = true;
    }
    MIRA_CHECK(runtime.accept_external_agent_message({"m-late", "late answer"}));
    const auto late = runtime.advance_outward_agent("m-late");
    const bool entered = late && probe->wait_entered();
    const auto stop = runtime.cancel_agent_role_turns();
    // Release even on a failed assertion: this provider deliberately ignores cancellation.
    probe->release();
    MIRA_CHECK(entered && stop);
    MIRA_CHECK(late.value().wait_for(3s) == std::future_status::ready);
    const auto discarded = late.value().get();
    MIRA_CHECK(discarded && discarded.value().outcome == ConversationOutcome::Cancelled);

    MIRA_CHECK(runtime.accept_external_agent_message({"m-next", "continue"}));
    const auto resumed = runtime.advance_outward_agent("m-next");
    MIRA_CHECK(resumed);
    MIRA_CHECK(resumed.value().wait_for(3s) == std::future_status::ready);
    const auto resumed_result = resumed.value().get();
    MIRA_CHECK(resumed_result &&
              resumed_result.value().outcome == ConversationOutcome::Answered);

    MIRA_CHECK(runtime.close_agent_role_runtime(3s));
    const auto after_close = runtime.advance_outward_agent("m-next");
    MIRA_CHECK(!after_close && after_close.error().code == ErrorCode::InvalidState);
    MIRA_CHECK(runtime.finish_shutdown().clean);
    return 0;
}

int role_worker_reuse_and_real_executor_rejection() {
    mira::testing::ConversationFixture fixture;
    fixture.use_provider({text_response("first"), text_response("second"),
                          text_response("decision"), text_response("unrecorded")});
    MiraRuntime runtime;
    auto log = std::make_shared<mira::testing::SubagentTestLog>();
    AgentRoleRuntime owner(runtime, fixture.executor_, fixture.runtime_, role_config(fixture, log));
    const auto initial = fixture.executor_.get_blocking_io_worker_list().size();
    MIRA_CHECK(owner.accept_external({"a", "expired-only"}));
    OperationContext expired;
    expired.deadline = std::chrono::steady_clock::now();
    const auto timed_out = owner.advance_outward("a", expired);
    MIRA_CHECK(timed_out && timed_out.value().wait_for(3s) == std::future_status::ready);
    const auto result = timed_out.value().get();
    MIRA_CHECK(result && result.value().outcome == ConversationOutcome::Failed);
    MIRA_CHECK(fixture.provider_->requests().empty());
    for (const auto *id : {"b", "c"}) {
        MIRA_CHECK(owner.accept_external({id, "current"}));
        const auto next = owner.advance_outward(id);
        MIRA_CHECK(next && next.value().wait_for(3s) == std::future_status::ready);
        const auto answer = next.value().get();
        MIRA_CHECK(answer && answer.value().outcome == ConversationOutcome::Answered);
        MIRA_CHECK(fixture.executor_.get_blocking_io_worker_list().size() == initial + 1);
    }
    MIRA_CHECK(fixture.provider_->request_text(0).find("expired-only") == std::string::npos);
    MIRA_CHECK(log->count("UserMessageInjected") == 2);
    MIRA_CHECK(owner.close(3s));

    // stop() joins but does not unregister. A second owner claiming the same
    // runtime/role on the same Executor must actually be refused by Kairo.
    auto other_log = std::make_shared<mira::testing::SubagentTestLog>();
    AgentRoleRuntime other(runtime, fixture.executor_, fixture.runtime_,
                           role_config(fixture, other_log));
    MIRA_CHECK(other.accept_external({"b", "rejected-only"}));
    for (int attempt = 0; attempt < 2; ++attempt) {
        const auto refused = other.advance_outward("b");
        MIRA_CHECK(!refused && refused.error().code == ErrorCode::ResourceExhausted);
    }
    MIRA_CHECK(other_log->count("MiraAgentRoleLoopRejected") == 2);
    MIRA_CHECK(other_log->count("MiraAgentRoleLoopSettled") == 0);
    MIRA_CHECK(other_log->count("UserMessageInjected") == 0);
    MIRA_CHECK(fixture.provider_->requests().size() == 2);
    MIRA_CHECK(other.offer_to_decision({"b", "decision-only"}));
    const auto decision = other.advance_decision("b");
    MIRA_CHECK(decision && decision.value().wait_for(3s) == std::future_status::ready);
    const auto answer = decision.value().get();
    MIRA_CHECK(answer && answer.value().answer == "decision");
    MIRA_CHECK(fixture.provider_->request_text(2).find("rejected-only") == std::string::npos);
    other_log->on_append = [](const AppendRequest &request) {
        if (request.payload.type == "MiraAgentRoleLoopSettled")
            throw std::runtime_error("settlement store unavailable");
    };
    MIRA_CHECK(other.offer_to_decision({"d", "another decision"}));
    const auto failed = other.advance_decision("d");
    MIRA_CHECK(failed && failed.value().wait_for(3s) == std::future_status::ready);
    const auto error = failed.value().get();
    MIRA_CHECK(!error && error.error().code == ErrorCode::Internal);
    MIRA_CHECK(other.close(3s));
    return 0;
}

struct LateAction {
    std::promise<void> entered, release;
    int executions = 0;

    int install(mira::testing::ConversationFixture &fixture) {
        auto tool = fixture.echo_spec();
        tool.tool_id = ToolId::generate();
        tool.wire_name = "record_action";
        tool.has_side_effects = true;
        auto resume = release.get_future().share();
        MIRA_CHECK(fixture.registry_->register_tool(
            tool, [this, resume](const JsonValue &, const OperationContext &) {
                ++executions;
                entered.set_value();
                (void)resume.wait_for(5s); // Deliberately return success after cancellation.
                return JsonValue(std::string("late-receipt"));
            }));
        auto batch = mira::testing::tool_call_response(tool, R"({"message":"one"})");
        batch.output.push_back(
            mira::testing::tool_call_response(tool, R"({"message":"two"})", "call-2")
                .output.front());
        fixture.use_provider({batch, text_response("fresh answer")});
        return 0;
    }
};

int late_tool_receipt_preserves_execution_without_resuming(bool closing) {
    LateAction action;
    mira::testing::ConversationFixture fixture;
    MIRA_CHECK(action.install(fixture) == 0);
    MiraRuntime runtime;
    MIRA_CHECK(runtime.initialize());
    auto log = std::make_shared<mira::testing::SubagentTestLog>();
    MIRA_CHECK(runtime.configure_agent_role_runtime(role_config(fixture, log)));
    MIRA_CHECK(runtime.accept_external_agent_message({"action", "run action"}));
    const auto turn = runtime.advance_outward_agent("action");
    const bool started =
        turn && action.entered.get_future().wait_for(3s) == std::future_status::ready;
    const auto busy = runtime.advance_outward_agent("action");
    const auto stop =
        closing ? runtime.close_agent_role_runtime(0ms) : runtime.cancel_agent_role_turns();
    action.release.set_value();
    MIRA_CHECK(started && !busy && busy.error().code == ErrorCode::AlreadyExists);
    if (closing)
        MIRA_CHECK(!stop && stop.error().code == ErrorCode::DeadlineExceeded);
    else
        MIRA_CHECK(stop);
    MIRA_CHECK(turn.value().wait_for(3s) == std::future_status::ready);
    const auto result = turn.value().get();
    MIRA_CHECK(result && result.value().outcome == ConversationOutcome::Cancelled);
    MIRA_CHECK(result.value().answer.empty() && result.value().tool_executions == 1);
    MIRA_CHECK(action.executions == 1 && log->count("ToolExecuted") == 1);
    MIRA_CHECK(log->count("MiraAgentRoleLoopSettled") == 1);
    MIRA_CHECK(fixture.provider_->requests().size() == 1);
    if (closing) {
        MIRA_CHECK(runtime.close_agent_role_runtime(3s));
        MIRA_CHECK(!runtime.advance_outward_agent("action"));
        MIRA_CHECK(runtime.finish_shutdown().clean);
        return 0;
    }
    MIRA_CHECK(runtime.accept_external_agent_message({"fresh", "new input"}));
    const auto next = runtime.advance_outward_agent("fresh");
    MIRA_CHECK(next && next.value().wait_for(3s) == std::future_status::ready);
    const auto answer = next.value().get();
    MIRA_CHECK(answer && answer.value().answer == "fresh answer");
    MIRA_CHECK(action.executions == 1 && fixture.provider_->requests().size() == 2);
    const auto requests = fixture.provider_->requests();
    for (const auto &item : requests.back().input)
        for (const auto &part : item.content)
            MIRA_CHECK(!std::holds_alternative<ToolResultPart>(part));
    MIRA_CHECK(runtime.finish_shutdown().clean);
    return 0;
}

int late_task_action_cannot_reactivate_cancelled_work() {
    LateAction action;
    mira::testing::ConversationFixture fixture;
    MIRA_CHECK(action.install(fixture) == 0);
    mira::testing::AdmittedTask task(fixture);
    auto log = std::make_shared<mira::testing::SubagentTestLog>();
    MIRA_CHECK(task.runtime.configure_agent_role_runtime(role_config(fixture, log)));
    MIRA_CHECK(task.runtime.configure_task_agent_runtime(task_config(fixture, log)));
    const auto activated = task.runtime.activate_task_agent(task.snapshot.id);
    MIRA_CHECK(activated);
    const bool started = action.entered.get_future().wait_for(3s) == std::future_status::ready;
    const auto cancel = task.runtime.cancel_task(task.snapshot.id);
    MIRA_CHECK(cancel);
    const auto settled = cancel.value().outcome(3s);
    action.release.set_value();
    MIRA_CHECK(started && settled && settled.value().task);
    const auto &terminal = *settled.value().task;
    MIRA_CHECK(terminal.state == TaskState::Cancelled && terminal.epoch > task.snapshot.epoch);
    const auto &future = activated.value().result;
    MIRA_CHECK(future.wait_for(3s) == std::future_status::ready);
    const auto result = future.get();
    MIRA_CHECK(result && result.value().outcome == ConversationOutcome::Cancelled);
    MIRA_CHECK(result.value().tool_executions == 1 && result.value().answer.empty());
    MIRA_CHECK(action.executions == 1 && log->count("ToolExecuted") == 1);
    MIRA_CHECK(fixture.provider_->requests().size() == 1);
    MIRA_CHECK(task.runtime.agent_role_context(AgentRole::Decision).message_count == 0);
    MIRA_CHECK(log->count("MiraAgentRoleDecisionOffered") == 0);
    const auto after = task.runtime.task_snapshot(task.snapshot.id);
    MIRA_CHECK(after && after.value().state == TaskState::Cancelled);
    MIRA_CHECK(after.value().epoch == terminal.epoch &&
               after.value().control_sequence == terminal.control_sequence);
    MIRA_CHECK(task.runtime.close_task_agent_runtime(3s));
    return 0;
}

int duplicate_activation_is_rejected_by_internal_owner() {
    MiraRuntime runtime;
    MIRA_CHECK(runtime.initialize());
    auto session =
        runtime.open_session(std::make_shared<adapters::simulator::SimulatorEnvironment>());
    MIRA_CHECK(session && session.value().command.outcome(3s));
    auto submitted = runtime.submit_task(session.value().id, {"Inspect the environment", {}});
    MIRA_CHECK(submitted);
    const auto admitted = submitted.value().command.outcome(3s);
    MIRA_CHECK(admitted && admitted.value().task);

    auto profile = std::make_shared<ModelProfile>(
        mira::testing::make_profile(ProtocolDialect::OpenAIResponsesV1, "https://api.test"));
    ModelRouter router;
    router.register_profile(profile);
    auto probe = std::make_shared<SubagentProbe>();
    probe->blocked = true;
    auto provider = std::make_shared<SubagentProbeProvider>(*profile, probe);

    TaskAgentRuntimeConfig config;
    config.router = std::move(router);
    config.providers = {provider};
    config.profile = profile->id;
    config.events = std::make_shared<MemoryEventStore>();
    config.artifacts = std::make_shared<MemoryArtifactStore>();
    MIRA_CHECK(runtime.configure_task_agent_runtime(std::move(config)));
    const auto first = runtime.activate_task_agent(TaskAgentActivationRequest{
        admitted.value().task->id, TaskAgentTrigger::Autonomous, {}});
    MIRA_CHECK(first && first.value().trigger == TaskAgentTrigger::Autonomous &&
              probe->wait_entered());
    const auto duplicate = runtime.activate_task_agent(admitted.value().task->id);
    MIRA_CHECK(!duplicate && duplicate.error().code == ErrorCode::AlreadyExists);

    MIRA_CHECK(runtime.close_task_agent_runtime(3s));
    MIRA_CHECK(runtime.finish_shutdown().clean);
    return 0;
}
} // namespace

int main() {
    if (const auto result = runtime_owns_task_role_activation(); result != 0)
        return result;
    if (const auto result = interaction_entry_does_not_activate_task_agent(); result != 0)
        return result;
    if (const auto result = internal_roles_handoff_without_public_entry_or_implicit_task();
        result != 0)
        return result;
    if (const auto result = cancellation_during_parent_settlement_suppresses_report(); result != 0)
        return result;
    if (const auto result = closed_decision_role_cannot_start_a_task(); result != 0)
        return result;
    for (bool reject : {false, true})
        if (const auto result = task_failure_and_handoff_failure_are_distinct(reject); result != 0)
            return result;
    if (const auto result = role_turns_are_explicit_and_share_conversation_loop(); result != 0)
        return result;
    if (const auto result = role_turn_cancel_discards_late_answers_without_closing(); result != 0)
        return result;
    if (const auto result = role_worker_reuse_and_real_executor_rejection(); result != 0)
        return result;
    for (bool closing : {false, true})
        if (const auto result = late_tool_receipt_preserves_execution_without_resuming(closing);
            result != 0)
            return result;
    if (const auto result = late_task_action_cannot_reactivate_cancelled_work(); result != 0)
        return result;
    return duplicate_activation_is_rejected_by_internal_owner();
}
