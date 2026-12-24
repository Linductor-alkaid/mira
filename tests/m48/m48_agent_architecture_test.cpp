#include "support/subagent_test_support.hpp"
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
    const auto activated = runtime.activate_task_agent(admitted.value().task->id);
    MIRA_CHECK(activated);
    MIRA_CHECK(activated.value().result.wait_for(3s) == std::future_status::ready);
    const auto result = activated.value().result.get();
    MIRA_CHECK(result && result.value().outcome == ConversationOutcome::Answered);
    MIRA_CHECK(runtime.close_task_agent_runtime(3s));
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
    const auto first = runtime.activate_task_agent(admitted.value().task->id);
    MIRA_CHECK(first && probe->wait_entered());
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
    return duplicate_activation_is_rejected_by_internal_owner();
}
