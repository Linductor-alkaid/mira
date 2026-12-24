#include <mira/runtime.hpp>
#include <mira/task_agent_runtime.hpp>

#include <kairo/executor.hpp>

#include <utility>
#include <vector>

namespace mira {
namespace {

Error make_task_agent_error(ErrorCode code, std::string message) {
    Error error;
    error.code = code;
    error.domain = "mira.task_agent_runtime";
    error.safe_message = std::move(message);
    return error;
}

} // namespace

std::string_view task_agent_trigger_name(TaskAgentTrigger trigger) noexcept {
    switch (trigger) {
    case TaskAgentTrigger::Immediate:
        return "immediate";
    case TaskAgentTrigger::Scheduled:
        return "scheduled";
    case TaskAgentTrigger::Autonomous:
        return "autonomous";
    case TaskAgentTrigger::Decision:
        return "decision";
    }
    return "unknown";
}

TaskAgentRuntime::TaskAgentRuntime(MiraRuntime &runtime, kairo::Executor &executor,
                                   RuntimeId runtime_id, TaskAgentRuntimeConfig config)
    : runtime_(runtime), executor_(executor), runtime_id_(runtime_id), config_(std::move(config)) {
    gateway_ = std::make_unique<ModelGateway>(executor_, std::move(config_.router),
                                              config_.gateway_artifacts, config_.prices,
                                              config_.gateway_config);
    for (const auto &provider : config_.providers)
        gateway_->register_provider(provider);
}

TaskAgentRuntime::~TaskAgentRuntime() {
    std::lock_guard lock(mutex_);
    for (auto &[task, active] : active_) {
        if (active.coordinator)
            active.coordinator->request_cancel();
    }
}

Result<TaskAgentActivation> TaskAgentRuntime::activate(TaskAgentActivationRequest request) {
    if (request.task.is_nil())
        return make_task_agent_error(ErrorCode::InvalidArgument, "task ID must not be nil");
    if (config_.profile.is_nil() || !config_.events || !config_.artifacts) {
        return make_task_agent_error(ErrorCode::InvalidState,
                                     "task agent runtime dependencies are incomplete");
    }

    std::lock_guard lock(mutex_);
    if (active_.contains(request.task))
        return make_task_agent_error(ErrorCode::AlreadyExists, "task agent is already active");

    const auto snapshot = runtime_.task_snapshot(request.task);
    if (!snapshot)
        return snapshot.error();
    if (snapshot.value().state != TaskState::Idle) {
        return make_task_agent_error(ErrorCode::InvalidState,
                                     "task is not available for task-agent activation");
    }

    auto coordinator =
        std::make_shared<SubagentCoordinator>(executor_, snapshot.value(), config_.events,
                                              config_.artifacts, runtime_id_, config_.subagent);
    request.context.task = request.task;
    auto started = coordinator->start_parent(runtime_, *gateway_, config_.profile, config_.tools,
                                             std::move(request.context));
    if (!started)
        return started.error();

    const auto result = started.value();
    active_.emplace(request.task, Active{std::move(coordinator), result});
    return TaskAgentActivation{request.task, request.trigger, result};
}

Result<void> TaskAgentRuntime::close(std::chrono::milliseconds timeout) {
    std::vector<std::shared_ptr<SubagentCoordinator>> coordinators;
    {
        std::lock_guard lock(mutex_);
        coordinators.reserve(active_.size());
        for (auto &[task, active] : active_) {
            if (active.coordinator)
                active.coordinator->request_cancel();
            coordinators.push_back(active.coordinator);
        }
    }

    std::optional<Error> failure;
    for (const auto &coordinator : coordinators) {
        if (!coordinator)
            continue;
        auto closed = coordinator->close(timeout);
        if (!closed && !failure)
            failure = closed.error();
    }
    if (failure)
        return *failure;

    std::lock_guard lock(mutex_);
    active_.clear();
    return {};
}

} // namespace mira
