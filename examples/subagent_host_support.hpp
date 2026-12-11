#pragma once

#include <mira/subagent.hpp>

#include <kairo/executor.hpp>

#include <chrono>
#include <iostream>
#include <memory>
#include <string_view>
#include <utility>

namespace mira::example {

inline ModelProfile fixture_profile() {
    ModelProfile profile;
    profile.id = ModelProfileId::generate();
    profile.display_name = "offline-subagent-fixture";
    profile.model_selector = "fixture";
    profile.endpoint_origin = "https://offline.example";
    profile.api_prefix = "/v1";
    profile.credential = SecretRef{"unused-offline-fixture"};
    profile.capabilities.text = {true, CapabilityEvidence::FixtureVerified, "offline"};
    profile.capabilities.function_tools = {true, CapabilityEvidence::FixtureVerified, "offline"};
    return profile;
}

template <typename FixtureProvider>
int run_parent(kairo::Executor &executor, SubagentCoordinator &owner, const AgentLoopSpec &parent,
               const ModelProfile &model, SubagentProfile profile,
               std::string_view expected_answer) {
    if (!owner.register_profile(std::move(profile)))
        return 1;
    auto registry = std::make_shared<BuiltinToolRegistry>();
    const auto tools = owner.tools();
    if (tools.empty())
        return 2;
    for (const auto &tool : tools)
        if (!registry->register_tool(tool.spec, tool.handler))
            return 3;
    ModelRouter router;
    router.register_profile(std::make_shared<const ModelProfile>(model));
    ModelGateway gateway(executor, std::move(router), nullptr, PriceTable{});
    gateway.register_provider(std::make_shared<FixtureProvider>(model, tools.front().spec));
    auto admission = std::make_shared<SimpleAdmissionGate>();
    admission->activate(parent.task_id, parent.task_epoch);
    gateway.set_admission_gate(admission);
    auto loop = std::make_unique<ConversationLoop>(gateway);
    loop->set_tool_registry(registry);
    OperationContext context;
    context.deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    auto started = owner.start_parent(std::move(loop), context);
    if (!started)
        return 4;
    const auto result = started.value().get();
    // External owner joins all managed paths while gateway/transport dependencies still live.
    const auto closed = owner.close();
    if (!result || !closed || result.value().outcome != ConversationOutcome::Answered ||
        result.value().answer != expected_answer)
        return 5;
    std::cout << result.value().answer << '\n';
    return 0;
}

inline int run_with_executor(int (*run_host)(kairo::Executor &)) {
    kairo::Executor executor;
    kairo::ExecutorConfig config;
    config.min_threads = 2;
    config.max_threads = 2;
    if (!executor.initialize(config))
        return 10;
    const auto result = run_host(executor);
    (void)executor.shutdown(true);
    return result;
}

} // namespace mira::example
