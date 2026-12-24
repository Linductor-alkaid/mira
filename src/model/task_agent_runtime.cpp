#include <mira/runtime.hpp>
#include <mira/task_agent_runtime.hpp>

#include <kairo/executor.hpp>

#include <optional>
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
    for (const auto &[id, task] : tasks_)
        task->request_cancel();
}

Result<JsonValue> TaskAgentRuntime::create_task(const JsonValue &arguments,
                                                const OperationContext &decision) {
    TaskSpec spec{*arguments.find("goal")->as_string(), {}, decision.operation};
    if (const auto *constraints = arguments.find("constraints"))
        for (const auto &item : *constraints->as_array())
            spec.user_constraints.push_back(*item.as_string());
    {
        std::lock_guard lock(mutex_);
        if (closed_)
            return make_task_agent_error(ErrorCode::InvalidState, "task agent runtime is closed");
    }
    if (decision.cancelled_or_expired(Timestamp::now()))
        return make_task_agent_error(decision.cancelled() ? ErrorCode::Cancelled
                                                          : ErrorCode::DeadlineExceeded,
                                     "decision expired before task admission");
    auto submission = runtime_.submit_task(std::move(spec));
    if (!submission)
        return submission.error();

    // A wait timeout does not retract an enqueued command. Serialize rejection
    // behind it on the same control lane, only while the task is still idle.
    constexpr auto command_wait = std::chrono::seconds(5);
    const auto id = submission.value().id;
    const auto reject = [&](Error reason) -> Result<JsonValue> {
        auto rejected = runtime_.reject_task_start(id, reason);
        if (!rejected)
            return rejected.error();
        const auto settled = rejected.value().outcome(command_wait);
        if (!settled)
            return settled.error();
        if (settled.value().error)
            return *settled.value().error;
        return reason;
    };
    const auto admitted = submission.value().command.outcome(command_wait);
    if (!admitted)
        return reject(admitted.error());
    if (admitted.value().error)
        return *admitted.value().error;
    if (admitted.value().status != SettlementStatus::Applied || !admitted.value().task)
        return reject(make_task_agent_error(ErrorCode::InvalidState, "task admission not applied"));
    if (auto started = start(*admitted.value().task, decision); !started)
        return reject(started.error());
    return JsonValue{JsonValue::Object{{"task_id", id.to_string()}}};
}

Result<void> TaskAgentRuntime::start(const TaskSnapshot &task, const OperationContext &decision) {
    if (decision.cancelled_or_expired(Timestamp::now()))
        return make_task_agent_error(decision.cancelled() ? ErrorCode::Cancelled
                                                          : ErrorCode::DeadlineExceeded,
                                     "decision expired before task start");
    std::lock_guard lock(mutex_);
    if (closed_)
        return make_task_agent_error(ErrorCode::InvalidState, "task agent runtime is closed");
    auto coordinator = std::make_shared<SubagentCoordinator>(
        executor_, task, config_.events, config_.artifacts, runtime_id_, config_.subagent);
    // The new task has its own Runtime epoch and cancellation source. Never
    // retain the decision worker's stop probe or deadline in a parent loop.
    auto started =
        coordinator->start_parent(runtime_, *gateway_, config_.profile, config_.tools, {});
    if (!started)
        return started.error();
    tasks_.emplace(task.id, std::move(coordinator));
    return {};
}

Result<JsonValue> TaskAgentRuntime::send_message(AgentRole sender, const JsonValue &arguments,
                                                 const OperationContext &caller) {
    const auto recipient = TaskId::parse(*arguments.find("recipient")->as_string());
    if (!recipient)
        return make_task_agent_error(ErrorCode::InvalidArgument, "expected an existing task_id");
    std::shared_ptr<SubagentCoordinator> target;
    {
        const std::lock_guard lock(mutex_);
        if (closed_)
            return make_task_agent_error(ErrorCode::InvalidState, "task agent runtime is closed");
        const auto found = tasks_.find(*recipient);
        if (found == tasks_.end())
            return make_task_agent_error(ErrorCode::NotFound, "recipient task not found");
        target = found->second;
    }
    if (caller.cancelled_or_expired(Timestamp::now()))
        return make_task_agent_error(caller.cancelled() ? ErrorCode::Cancelled
                                                        : ErrorCode::DeadlineExceeded,
                                     "sender interrupted before message admission");
    auto message = to_json_string(JsonValue{JsonValue::Object{
        {"sender", agent_role_name(sender)}, {"content", *arguments.find("content")}}});
    if (auto received = target->receive(std::move(message)); !received)
        return received.error();
    return JsonValue{JsonValue::Object{{"accepted", true}}};
}

Result<void> TaskAgentRuntime::close(std::chrono::milliseconds timeout) {
    std::vector<std::shared_ptr<SubagentCoordinator>> coordinators;
    {
        std::lock_guard lock(mutex_);
        closed_ = true;
        coordinators.reserve(tasks_.size());
        for (const auto &[id, task] : tasks_) {
            task->request_cancel();
            coordinators.push_back(task);
        }
    }
    std::optional<Error> failure;
    for (const auto &coordinator : coordinators) {
        auto closed = coordinator->close(timeout);
        if (!closed && !failure)
            failure = closed.error();
    }
    if (failure)
        return *failure;
    std::lock_guard lock(mutex_);
    tasks_.clear();
    return {};
}

} // namespace mira
