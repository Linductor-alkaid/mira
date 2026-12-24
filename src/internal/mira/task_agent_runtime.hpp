#pragma once

#include <mira/artifact_store.hpp>
#include <mira/model_gateway.hpp>
#include <mira/subagent.hpp>

#include <chrono>
#include <map>
#include <memory>
#include <mutex>
#include <vector>

namespace kairo {
class Executor;
}

namespace mira {

class MiraRuntime;

// Dependencies for the single internal task-role activation boundary. The
// owner supplies real model/tool/storage services once; it does not construct
// an AgentLoop or a SubagentCoordinator per task.
struct TaskAgentRuntimeConfig final {
    ModelRouter router;
    std::vector<std::shared_ptr<IModelProvider>> providers;
    std::shared_ptr<IArtifactSource> gateway_artifacts;
    PriceTable prices;
    ModelGatewayConfig gateway_config;
    ModelProfileId profile;
    std::shared_ptr<BuiltinToolRegistry> tools;
    std::shared_ptr<IEventStore> events;
    std::shared_ptr<IArtifactStore> artifacts;
    SubagentConfig subagent{};
};

// Mira-owned task-role coordinator. It is the only boundary that turns an
// admitted runtime task into the existing shared AgentLoop implementation.
// It deliberately does not add a second loop, scheduler, or worker facility.
class TaskAgentRuntime final {
  public:
    TaskAgentRuntime(MiraRuntime &runtime, kairo::Executor &executor, RuntimeId runtime_id,
                     TaskAgentRuntimeConfig config);
    ~TaskAgentRuntime();
    TaskAgentRuntime(const TaskAgentRuntime &) = delete;
    TaskAgentRuntime &operator=(const TaskAgentRuntime &) = delete;

    [[nodiscard]] Result<void> close(std::chrono::milliseconds timeout);

  private:
    friend class AgentRoleRuntime;
    [[nodiscard]] Result<JsonValue> create_task(const JsonValue &arguments,
                                                const OperationContext &decision);
    [[nodiscard]] Result<void> start(const TaskSnapshot &task, const OperationContext &decision);

    [[nodiscard]] Result<JsonValue> send_message(AgentRole sender, const JsonValue &arguments,
                                                 const OperationContext &caller);

    MiraRuntime &runtime_;
    kairo::Executor &executor_;
    RuntimeId runtime_id_;
    TaskAgentRuntimeConfig config_;
    std::unique_ptr<ModelGateway> gateway_;
    std::mutex mutex_;
    bool closed_ = false;
    std::map<TaskId, std::shared_ptr<SubagentCoordinator>> tasks_;
};

} // namespace mira
