#include "support/subagent_test_support.hpp"
#include "../m28/m28_support.hpp"
#include "support/test.hpp"

#include <mira/adapters/simulator/simulator_environment.hpp>
#include <mira/runtime.hpp>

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


int internal_roles_handoff_without_public_entry_or_implicit_task() {
    MiraRuntime runtime;
    MIRA_CHECK(runtime.initialize());
    auto events = std::make_shared<MemoryEventStore>();
    MIRA_CHECK(runtime.configure_agent_role_runtime(AgentRoleRuntimeConfig{events}));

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
    TaskAgentRuntimeConfig task_config;
    task_config.router = std::move(router);
    task_config.providers = {provider};
    task_config.profile = profile->id;
    task_config.events = events;
    task_config.artifacts = std::make_shared<MemoryArtifactStore>();
    MIRA_CHECK(runtime.configure_task_agent_runtime(std::move(task_config)));

    const auto accepted = runtime.accept_external_agent_message({"m-1", "hello from outside"});
    MIRA_CHECK(accepted && !accepted.value().offered_to_decision);
    MIRA_CHECK(runtime.offer_agent_signal_to_decision({"m-1", "relevant external fact"}));
    const auto outward = runtime.agent_role_context(AgentRole::Outward);
    const auto decision = runtime.agent_role_context(AgentRole::Decision);
    MIRA_CHECK(outward.message_count == 1 && outward.message_ids.front() == "m-1");
    MIRA_CHECK(decision.message_count == 1 && decision.message_ids.front() == "m-1");
    const auto task_before = runtime.task_snapshot(admitted.value().task->id);
    MIRA_CHECK(task_before && task_before.value().state == TaskState::Idle);
    MIRA_CHECK(probe->recorded().empty());

    const auto activated = runtime.dispatch_decision_task(TaskAgentActivationRequest{
        admitted.value().task->id, TaskAgentTrigger::Immediate, {}});
    MIRA_CHECK(activated && activated.value().trigger == TaskAgentTrigger::Decision);
    MIRA_CHECK(activated.value().result.wait_for(3s) == std::future_status::ready);
    MIRA_CHECK(activated.value().result.get());
    MIRA_CHECK(runtime.close_agent_role_runtime(3s));
    MIRA_CHECK(runtime.close_task_agent_runtime(3s));
    MIRA_CHECK(runtime.finish_shutdown().clean);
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

int role_turn_lifecycle_is_cancelled_and_takeover_safe() {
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
    }
    MIRA_CHECK(runtime.accept_external_agent_message({"m-takeover", "take over"}));
    const auto active_takeover = runtime.advance_outward_agent("m-takeover");
    MIRA_CHECK(active_takeover && probe->wait_entered());
    MIRA_CHECK(runtime.request_agent_role_human_takeover());
    MIRA_CHECK(active_takeover.value().wait_for(3s) == std::future_status::ready);
    const auto takeover_cancelled = active_takeover.value().get();
    MIRA_CHECK(takeover_cancelled &&
              takeover_cancelled.value().outcome == ConversationOutcome::Cancelled);

    const auto blocked_by_takeover = runtime.advance_outward_agent("m-takeover");
    MIRA_CHECK(!blocked_by_takeover && blocked_by_takeover.error().code == ErrorCode::InvalidState);
    MIRA_CHECK(runtime.release_agent_role_human_takeover());
    {
        const std::lock_guard lock(probe->mutex);
        probe->blocked = false;
    }
    MIRA_CHECK(runtime.accept_external_agent_message({"m-after-takeover", "continue"}));
    const auto resumed = runtime.advance_outward_agent("m-after-takeover");
    MIRA_CHECK(resumed);
    MIRA_CHECK(resumed.value().wait_for(3s) == std::future_status::ready);
    const auto resumed_result = resumed.value().get();
    MIRA_CHECK(resumed_result &&
              resumed_result.value().outcome == ConversationOutcome::Answered);

    MIRA_CHECK(runtime.close_agent_role_runtime(3s));
    const auto after_close = runtime.advance_outward_agent("m-after-takeover");
    MIRA_CHECK(!after_close && after_close.error().code == ErrorCode::InvalidState);
    MIRA_CHECK(runtime.finish_shutdown().clean);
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
    if (const auto result = role_turns_are_explicit_and_share_conversation_loop(); result != 0)
        return result;
    if (const auto result = role_turn_lifecycle_is_cancelled_and_takeover_safe(); result != 0)
        return result;
    return duplicate_activation_is_rejected_by_internal_owner();
}
