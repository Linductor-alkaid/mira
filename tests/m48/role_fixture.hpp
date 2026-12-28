#pragma once

#include "support/m36_support.hpp"
#include "support/runtime_executor.hpp"
#include "support/subagent_test_support.hpp"
#include "support/test.hpp"
#include <mira/sqlite_commitment_service.hpp>

#include <mira/adapters/simulator/simulator_environment.hpp>
#include <mira/commitment_service.hpp>
#include <mira/context_retrieval.hpp>
#include <mira/runtime.hpp>

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <future>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace {
using namespace mira;
using namespace std::chrono_literals;
using mira::testing::SubagentProbe;
using mira::testing::SubagentProbeProvider;
using mira::testing::SubagentTestLog;
using mira::testing::text_response;

BuiltinToolSpec tool_spec(std::string wire_name) {
    BuiltinToolSpec tool;
    tool.wire_name = std::move(wire_name);
    return tool;
}

[[maybe_unused]] ModelResponse
context_remove_call(std::string context_id,
                    std::string call_id = OperationId::generate().to_string()) {
    const auto arguments =
        to_json_string(JsonValue{JsonValue::Object{{"context_id", std::move(context_id)}}});
    return mira::testing::tool_call_response(tool_spec("context_remove"), arguments, call_id);
}

class RoleProvider final : public IModelProvider {
  public:
    RoleProvider(ModelProfile profile, std::shared_ptr<SubagentProbe> outward,
                 std::shared_ptr<SubagentProbe> decision)
        : profile_(std::move(profile)), outward_(std::move(outward)),
          decision_(std::move(decision)), outward_provider_(profile_, outward_),
          decision_provider_(profile_, decision_) {}

    const ModelProfile &profile() const override { return profile_; }

    Result<ModelResponse> infer(const ModelRequest &request, const OperationContext &context,
                                const ProviderInferOptions &options) override {
        bool outward = false;
        for (const auto &item : request.input) {
            for (const auto &part : item.content) {
                if (const auto *text = std::get_if<TextPart>(&part)) {
                    if (text->text.find("Mira: outward agent.") != std::string::npos)
                        outward = true;
                    if (text->text.find("Mira: decision agent.") != std::string::npos)
                        outward = false;
                }
            }
        }
        return (outward ? static_cast<IModelProvider &>(outward_provider_)
                        : static_cast<IModelProvider &>(decision_provider_))
            .infer(request, context, options);
    }

  private:
    ModelProfile profile_;
    std::shared_ptr<SubagentProbe> outward_;
    std::shared_ptr<SubagentProbe> decision_;
    SubagentProbeProvider outward_provider_;
    SubagentProbeProvider decision_provider_;
};

ModelResponse send_message_call(std::string recipient, std::string content,
                                std::string call_id = OperationId::generate().to_string()) {
    const auto arguments = to_json_string(JsonValue{
        JsonValue::Object{{"recipient", std::move(recipient)}, {"content", std::move(content)}}});
    return mira::testing::tool_call_response(tool_spec("send_message"), arguments, call_id);
}

[[maybe_unused]] ModelResponse
publish_external_call(std::string destination, std::string content,
                      std::string call_id = OperationId::generate().to_string()) {
    const auto arguments = to_json_string(JsonValue{JsonValue::Object{
        {"destination", std::move(destination)}, {"content", std::move(content)}}});
    return mira::testing::tool_call_response(tool_spec("publish_external"), arguments, call_id);
}

[[maybe_unused]] ModelResponse
send_message_call_at(std::string recipient, std::string content, WallTimePoint send_at,
                     std::string call_id = OperationId::generate().to_string()) {
    const auto nanos =
        std::chrono::duration_cast<std::chrono::nanoseconds>(send_at.time_since_epoch()).count();
    const auto arguments =
        to_json_string(JsonValue{JsonValue::Object{{"recipient", std::move(recipient)},
                                                   {"content", std::move(content)},
                                                   {"send_at_unix_nanos", nanos}}});
    return mira::testing::tool_call_response(tool_spec("send_message"), arguments, call_id);
}

ModelResponse create_task_call(std::string goal = "Review the release") {
    const auto args = to_json_string(
        JsonValue::Object{{"goal", std::move(goal)}, {"constraints", JsonValue::Array{}}});
    return mira::testing::tool_call_response(tool_spec("create_task"), args,
                                             OperationId::generate().to_string());
}

ModelResponse commitment_tool_call(std::string wire_name, std::string arguments,
                                   std::string call_id = OperationId::generate().to_string()) {
    return mira::testing::tool_call_response(tool_spec(std::move(wire_name)), std::move(arguments),
                                             std::move(call_id));
}

std::string request_text(const ModelRequest &request) {
    std::string result;
    for (const auto &item : request.input) {
        for (const auto &part : item.content) {
            if (const auto *text = std::get_if<TextPart>(&part)) {
                result += text->text;
                result += '\n';
            }
        }
    }
    return result;
}

struct RoleFixture final {
    std::optional<mira::testing::RuntimeExecutor> owner;
    std::shared_ptr<SubagentProbe> outward = std::make_shared<SubagentProbe>();
    std::shared_ptr<SubagentProbe> decision = std::make_shared<SubagentProbe>();
    std::shared_ptr<SubagentProbe> task = std::make_shared<SubagentProbe>();
    std::shared_ptr<SubagentTestLog> roles_log;
    PrincipalContext principal;
    std::shared_ptr<IEventStore> durable_events;
    std::shared_ptr<adapters::simulator::SimulatorEnvironment> environment =
        std::make_shared<adapters::simulator::SimulatorEnvironment>();
    std::shared_ptr<ILoopVerifier> verifier;
    TaskActionDispatcherFactory dispatcher;
    SqliteGoalStore *goals = nullptr;
    std::unique_ptr<MiraRuntime> runtime;

    explicit RoleFixture(std::shared_ptr<SubagentTestLog> shared_log = {},
                         std::optional<RuntimeId> stable_runtime_id = {},
                         kairo::Executor *executor = nullptr)
        : roles_log(shared_log ? std::move(shared_log) : std::make_shared<SubagentTestLog>()) {
        if (!executor)
            executor = &owner.emplace().executor;
        runtime = std::make_unique<MiraRuntime>(*executor, stable_runtime_id);
    }

    Result<void> configure(bool with_tasks = false, std::shared_ptr<IEventStore> task_events = {},
                           std::shared_ptr<IContextRetriever> context_retriever = {},
                           std::shared_ptr<ICommitmentService> commitments = {},
                           ExternalPublisher external_publisher = {}) {
        const auto initialized = runtime->initialize(environment, 3s, principal);
        if (!initialized)
            return initialized.error();

        outward->resolve_tool_names = true;
        decision->resolve_tool_names = true;
        AgentRoleRuntimeConfig roles(durable_events ? durable_events : roles_log);
        if (!principal.tenant_id.is_nil()) {
            roles.loop.memory_time_window = 1ms;
            roles.loop.memory_time_scan_interval = 50ms;
        }
        auto profile = std::make_shared<ModelProfile>(mira::testing::make_profile(
            ProtocolDialect::OpenAIResponsesV1, "https://api.test"));
        roles.loop.router.register_profile(profile);
        roles.loop.providers = {std::make_shared<RoleProvider>(*profile, outward, decision)};
        roles.loop.profile = profile->id;
        roles.loop.tools = std::make_shared<BuiltinToolRegistry>();
        roles.loop.context_retriever = std::move(context_retriever);
        roles.loop.external_publisher = std::move(external_publisher);
        if (goals)
            roles.commitments = SqliteCommitmentService::for_deployment(*goals);
        else if (commitments)
            roles.commitments = [commitments](const PrincipalContext &) { return commitments; };
        if (with_tasks) {
            if (!task_events)
                task_events = durable_events ? durable_events : roles_log;
            task->resolve_tool_names = true;
            if (task->script.empty())
                task->script = {text_response(R"({"action":"done","reason":"task verified"})")};
            TaskAgentRuntimeConfig tasks;
            tasks.router = roles.loop.router;
            tasks.providers = {std::make_shared<SubagentProbeProvider>(*profile, task)};
            tasks.profile = profile->id;
            tasks.tools = roles.loop.tools;
            tasks.events = std::move(task_events);
            tasks.artifacts = std::make_shared<MemoryArtifactStore>();
            tasks.action_dispatcher_factory = dispatcher;
            tasks.verifier_factory =
                [custom =
                     verifier](const TaskSnapshot &) -> Result<std::shared_ptr<ILoopVerifier>> {
                if (custom)
                    return custom;
                return std::shared_ptr<ILoopVerifier>(std::make_shared<ModelDoneVerifier>());
            };
            if (auto configured = runtime->configure_task_agent_runtime(std::move(tasks));
                !configured)
                return configured.error();
        }
        // Startup notifications can immediately lead to a decision to create work.
        return runtime->configure_agent_role_runtime(std::move(roles));
    }

    ~RoleFixture() {
        if (runtime)
            (void)runtime->finish_shutdown();
    }
};

} // namespace
