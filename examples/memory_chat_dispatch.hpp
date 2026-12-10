#pragma once

#include <mira/conversation_loop.hpp>
#include <mira/coordinated_goal_recovery.hpp>
#include <mira/runtime.hpp>

#include <iostream>

namespace memory_chat_dispatch {
using namespace mira;
using namespace std::chrono_literals;

inline bool allowed(const GoalStoreAccess &access, const GoalOwner &owner) {
    if (access.owner != owner)
        return false;
    if (access.resource == GoalStoreResource::RecurringPlan) {
        switch (access.operation) {
        case GoalStoreOperation::Read:
        case GoalStoreOperation::ReadDue:
        case GoalStoreOperation::PrepareDispatch:
        case GoalStoreOperation::ReadDispatch:
        case GoalStoreOperation::RecordDispatchSubmission:
        case GoalStoreOperation::RecordDispatchCompletion:
        case GoalStoreOperation::ReadOccurrenceRecovery:
        case GoalStoreOperation::UpdateOccurrenceRecovery:
            return true;
        default:
            return false;
        }
    }
    switch (access.operation) {
    case GoalStoreOperation::Read:
    case GoalStoreOperation::ReadDispatchDue:
    case GoalStoreOperation::PrepareDispatch:
    case GoalStoreOperation::ReadDispatch:
    case GoalStoreOperation::RecordDispatchSubmission:
    case GoalStoreOperation::ReadPendingFulfillments:
    case GoalStoreOperation::RecordDispatchCompletion:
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

inline constexpr auto kEvaluationStarted = "CommitmentEvaluationStarted";
inline constexpr auto kEvaluationClosed = "CommitmentEvaluationClosed";
inline constexpr auto kDelivered = "CommitmentDelivered";

inline Result<void> journal(IEventStore &events, RuntimeId runtime,
                            const OperationContext &operation, const char *type) {
    const AppendRequest request{EventId::generate(),
                                runtime,
                                operation.session,
                                operation.task,
                                {type, operation.operation.to_string(), EventClass::Critical}};
    const auto receipt = events.append(request);
    if (!receipt)
        return receipt.error();
    if (receipt.value().event_id != request.event_id ||
        receipt.value().achieved < Durability::ProcessCrash)
        return dispatch_error(ErrorCode::DataLoss, "commitment event was not durably recorded");
    return {};
}

inline Result<bool> can_restart_evaluation(IEventStore &events, const GoalDispatchReceipt &dispatch,
                                           const OperationContext &) {
    const auto &submitted = *dispatch.submission;
    EventSliceQuery query;
    query.session_id = submitted.session;
    query.task_id = submitted.task;
    query.limit = 128;
    query.scan_limit = 4096;
    const auto page = events.read_slice(query);
    if (!page)
        return page.error();
    const auto &history = page.value().events;
    if (page.value().has_more || history.empty() ||
        history.front().payload.type != kEvaluationStarted ||
        history.front().payload.data != dispatch.key.operation.to_string())
        return false;
    // This loop's only tool selects text in memory. All other event types need
    // their own evidence before the task can run again.
    for (std::size_t i = 1; i < history.size(); ++i) {
        const auto &type = history[i].payload.type;
        if (type != "UserMessageInjected" && type != "ConversationSystemPromptSelected" &&
            type != "AssistantSpeech" && type != "ToolExecuted" && type != "ConversationSettled")
            return false;
    }
    return true;
}

inline Result<std::optional<GoalDispatchCompletionSource>>
find_delivery(IEventStore &events, const GoalDispatchSubmission &submitted) {
    EventSliceQuery query;
    query.session_id = submitted.session;
    query.task_id = submitted.task;
    query.event_type = kDelivered;
    query.limit = 2;
    query.scan_limit = 4096;
    const auto page = events.read_slice(query);
    if (!page)
        return page.error();
    const auto &receipts = page.value().events;
    if (page.value().has_more || receipts.size() > 1)
        return dispatch_error(ErrorCode::DataLoss, "could not identify a unique delivery receipt");
    if (receipts.empty())
        return std::optional<GoalDispatchCompletionSource>{};
    const auto &event = receipts.front();
    return std::optional{
        GoalDispatchCompletionSource{event.runtime_id, event.session_sequence, event.event_id}};
}

inline Result<WallTimePoint> verify_delivery(OperationId operation, const EventEnvelope &event) {
    if (event.payload.type != kDelivered || event.payload.classification != EventClass::Critical ||
        event.payload.data != operation.to_string())
        return dispatch_error(ErrorCode::DataLoss, "commitment delivery receipt disagrees");
    return event.timestamp.wall;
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
    if (auto started = journal(*events, runtime_id, operation, kEvaluationStarted); !started)
        return started.error();
    const auto result = loop.run({operation.task, operation.session, operation.task_epoch,
                                  "Evaluate the due commitment.", profile},
                                 operation);
    auto terminal = TaskState::Failed;
    bool ready_to_deliver = false;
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
        ready_to_deliver = true;
    }
    if (!operation.cancelled()) {
        // Persist the terminal evaluation decision before any external output.
        const auto closed = journal(*events, runtime_id, operation, kEvaluationClosed);
        if (!closed) {
            ready_to_deliver = false;
            terminal = TaskState::Failed;
            failure = closed.error();
        }
    } else {
        ready_to_deliver = false;
    }
    if (ready_to_deliver) {
        const auto line = to_json_string(
            JsonValue{JsonValue::Object{{"operation", operation.operation.to_string()},
                                        {"session", operation.session.to_string()},
                                        {"task", operation.task.to_string()},
                                        {"message", *delivery}}});
        std::cout << line << '\n' << std::flush;
        if (std::cout) {
            const auto delivered = journal(*events, runtime_id, operation, kDelivered);
            if (delivered)
                terminal = TaskState::Completed;
            else
                failure = delivered.error();
        } else {
            failure =
                dispatch_error(ErrorCode::Unavailable, "could not deliver follow-up on stdout");
        }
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
