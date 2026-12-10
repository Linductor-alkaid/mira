#pragma once

#include <mira/conversation_loop.hpp>
#include <mira/goal_dispatch_poller.hpp>
#include <mira/runtime.hpp>

#include <iostream>

namespace memory_chat_dispatch {
using namespace mira;
using namespace std::chrono_literals;

inline bool allowed(const GoalStoreAccess &access, const GoalOwner &owner) {
    if (access.owner != owner || access.resource != GoalStoreResource::Goal)
        return false;
    switch (access.operation) {
    case GoalStoreOperation::ReadDispatchDue:
    case GoalStoreOperation::PrepareDispatch:
    case GoalStoreOperation::ReadDispatch:
    case GoalStoreOperation::RecordDispatchSubmission:
    case GoalStoreOperation::ReadPendingFulfillments:
    case GoalStoreOperation::Settle:
        return true;
    default:
        return false;
    }
}

inline Error dispatch_error(ErrorCode code, std::string message) {
    Error error;
    error.code = code;
    error.safe_message = std::move(message);
    return error;
}

inline Result<bool> execute(MiraRuntime &runtime, ModelGateway &gateway, ModelProfileId profile,
                            const std::shared_ptr<IEventStore> &events, RuntimeId runtime_id,
                            std::string_view title, const OperationContext &operation) {
    ConversationLoopConfig config;
    config.model_call_deadline = 60s;
    config.system_prompt = ConversationSystemPrompt{
        "Decide whether to carry out a due commitment you previously accepted. This host can "
        "deliver a text follow-up to the original caller. Only deliver if your text itself "
        "performs the promised follow-up, such as giving a reminder or a calculation. If the "
        "commitment requires an unavailable capability, or you decide against proceeding, "
        "reply without calling deliver_follow_up. To deliver, call deliver_follow_up with your "
        "message and then repeat that exact message as your entire final answer.",
        "memory-chat-due-commitment-v1"};
    ConversationLoop loop(gateway, std::move(config));
    loop.set_event_store(events, runtime_id, operation.session);
    std::optional<std::string> delivery;
    auto registry = std::make_shared<BuiltinToolRegistry>();
    BuiltinToolSpec tool;
    tool.wire_name = "deliver_follow_up";
    tool.description = "Select the exact text to deliver if this task settles successfully.";
    tool.has_side_effects = true;
    tool.parameters_schema = {JsonValue::Object{
        {"type", "object"},
        {"properties", JsonValue::Object{{"message", JsonValue::Object{{"type", "string"},
                                                                       {"minLength", 1},
                                                                       {"maxLength", 512}}}}},
        {"required", JsonValue::Array{"message"}},
        {"additionalProperties", false}}};
    auto registered = registry->register_tool(
        std::move(tool),
        [&delivery](const JsonValue &arguments, const OperationContext &) -> Result<JsonValue> {
            const auto &message = *arguments.find("message")->as_string();
            if (message.find_first_not_of(" \t\r\n") == std::string::npos)
                return dispatch_error(ErrorCode::InvalidArgument, "follow-up message is empty");
            delivery = message;
            return JsonValue{JsonValue::Object{{"status", "selected_for_settlement"}}};
        });
    if (!registered)
        return registered.error();
    loop.set_tool_registry(std::move(registry));
    auto offered =
        loop.enqueue_user_message("Previously accepted commitment: " + std::string(title));
    if (!offered)
        return offered.error();
    const auto result = loop.run({operation.task, operation.session, operation.task_epoch,
                                  "Evaluate the due commitment.", profile},
                                 operation);
    auto terminal = TaskState::Failed;
    std::optional<Error> failure;
    if (operation.cancelled()) {
        terminal = TaskState::Cancelled;
    } else if (!result) {
        failure = result.error();
    } else if (result.value().outcome != ConversationOutcome::Answered) {
        failure = dispatch_error(ErrorCode::Unavailable, result.value().safe_summary);
    } else if (!delivery) {
        terminal = TaskState::Cancelled;
    } else if (*delivery != result.value().answer || !result.value().settlement_receipt) {
        failure = dispatch_error(ErrorCode::DataLoss, "follow-up did not match its settled answer");
    } else if (operation.expired(Timestamp::now())) {
        failure = dispatch_error(ErrorCode::DeadlineExceeded, "follow-up delivery expired");
    } else {
        const auto line = to_json_string(
            JsonValue{JsonValue::Object{{"operation", operation.operation.to_string()},
                                        {"session", operation.session.to_string()},
                                        {"task", operation.task.to_string()},
                                        {"message", *delivery}}});
        std::cout << line << '\n' << std::flush;
        if (std::cout)
            terminal = TaskState::Completed;
        else
            failure =
                dispatch_error(ErrorCode::Unavailable, "could not deliver follow-up on stdout");
    }
    const auto command = terminal == TaskState::Cancelled
                             ? runtime.cancel_task(operation.task)
                             : runtime.complete_task(operation.task, {terminal, failure});
    if (!command)
        return command.error();
    const auto settled = command.value().outcome(10s);
    if (!settled)
        return settled.error();
    if (settled.value().error)
        return *settled.value().error;
    if (settled.value().status != SettlementStatus::Applied || !settled.value().task ||
        settled.value().task->state != terminal)
        return dispatch_error(ErrorCode::InvalidState, "runtime did not settle follow-up task");
    if (failure) {
        std::cerr << "commitment-dispatch task=" << operation.task.to_string()
                  << " failed: " << failure->safe_message << '\n';
        return *failure;
    }
    if (terminal == TaskState::Cancelled && !operation.cancelled())
        std::cerr << "commitment-dispatch task=" << operation.task.to_string() << " declined\n";
    return true;
}
} // namespace memory_chat_dispatch
