#pragma once

#include <mira/artifact_store.hpp>
#include <mira/model_gateway.hpp>
#include <mira/subagent.hpp>

#include <chrono>
#include <future>
#include <map>
#include <memory>
#include <cstdint>
#include <string_view>
#include <mutex>
#include <optional>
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

enum class TaskAgentTrigger : std::uint8_t {
    // Immediate internal dispatch from Mira decision/autonomy logic. This is
    // not the external conversation-entry trigger.
    Immediate,
    Scheduled,
    Autonomous,
    Decision,
};

[[nodiscard]] std::string_view task_agent_trigger_name(TaskAgentTrigger trigger) noexcept;

struct TaskAgentActivationRequest final {
    TaskId task;
    TaskAgentTrigger trigger = TaskAgentTrigger::Immediate;
    OperationContext context;
};

struct TaskAgentActivation final {
    TaskId task;
    TaskAgentTrigger trigger = TaskAgentTrigger::Immediate;
    std::shared_future<Result<ConversationLoopResult>> result;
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

    [[nodiscard]] Result<TaskAgentActivation> activate(TaskAgentActivationRequest request);
    [[nodiscard]] Result<void> close(std::chrono::milliseconds timeout);

  private:
    struct Active final {
        std::shared_ptr<SubagentCoordinator> coordinator;
        std::shared_future<Result<ConversationLoopResult>> result;
    };

    MiraRuntime &runtime_;
    kairo::Executor &executor_;
    RuntimeId runtime_id_;
    TaskAgentRuntimeConfig config_;
    std::unique_ptr<ModelGateway> gateway_;
    std::mutex mutex_;
    std::map<TaskId, Active> active_;
};

} // namespace mira
