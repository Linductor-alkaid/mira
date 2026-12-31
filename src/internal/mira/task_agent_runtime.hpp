#pragma once
#include <mira/basic_tools.hpp>
#include <mira/commitment_service.hpp>

#include <mira/action_dispatcher.hpp>
#include <mira/agent_loop.hpp>
#include <mira/artifact_store.hpp>
#include <mira/model_gateway.hpp>
#include <mira/memory_agent.hpp>

#include <kairo/stop_token.hpp>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <functional>
#include <optional>
#include <map>
#include <memory>
#include <mutex>
#include <vector>

namespace kairo {
class Executor;
}

namespace mira {

class MiraRuntime;

using InternalMessageSender = std::function<Result<void>(
    AgentRole sender, std::string recipient, std::string content,
    std::optional<WallTimePoint> send_at, const OperationContext &caller)>;

// Dependencies for the single internal task-role activation boundary. The
// owner supplies real model/tool/storage services once; it does not construct
// a second loop or scheduler per task.
struct TaskAgentRuntimeConfig final {
    std::shared_ptr<AgentModels> models;
    std::shared_ptr<IArtifactSource> gateway_artifacts;
    PriceTable prices;
    ModelGatewayConfig gateway_config;
    std::shared_ptr<BuiltinToolRegistry> tools;
    BasicToolAdapter basic_tools{};
    std::shared_ptr<IEventStore> events;
    std::shared_ptr<IArtifactStore> artifacts;
    // The single runtime-owned MemoryAgentService records the closed task prefix
    // into the task scope. Optional keeps standalone task-runtime tests usable.
    std::shared_ptr<MemoryAgentService> memory_agent;
    std::optional<PrincipalContext> memory_principal;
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
    void set_message_sender(InternalMessageSender sender);

  private:
    friend class AgentRoleRuntime;
    [[nodiscard]] Result<JsonValue> create_task(const JsonValue &arguments,
                                                const OperationContext &decision,
                                                std::optional<GoalVersion> goal);
    void withdraw(const GoalVersion &);
    [[nodiscard]] Result<void> start(const TaskSnapshot &task, const OperationContext &decision,
                                     std::string_view model, std::optional<GoalVersion> goal,
                                     std::optional<TaskId> prior,
                                     std::vector<std::string> evidence);
    [[nodiscard]] Result<std::shared_ptr<BuiltinToolRegistry>>
    task_tools(TaskId task_id, const std::shared_ptr<AgentModels> &models);

    [[nodiscard]] Result<void> receive(TaskId recipient, std::string message);
    struct TaskExecution;
    void run_task(const std::shared_ptr<TaskExecution> &execution, kairo::StopToken stop);
    [[nodiscard]] Result<void> project_task_phases(const std::shared_ptr<TaskExecution> &execution,
                                                   const AgentLoopResult &result);
    [[nodiscard]] Result<void> settle_task(const std::shared_ptr<TaskExecution> &execution,
                                           Result<AgentLoopResult> result);

    MiraRuntime &runtime_;
    kairo::Executor &executor_;
    RuntimeId runtime_id_;
    TaskAgentRuntimeConfig config_;
    std::unique_ptr<ModelGateway> gateway_;
    std::mutex mutex_;
    std::mutex close_mutex_;
    std::mutex input_mutex_;
    bool closed_ = false;
    InternalMessageSender message_sender_;
    std::map<TaskId, std::shared_ptr<TaskExecution>> tasks_;
};

} // namespace mira
