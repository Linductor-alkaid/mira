#include <mira/turn_engine.hpp>

#include "commitment_delivery_events.hpp"
#include <mira/conversation_loop.hpp>
#include <mira/runtime.hpp>
#include <mira/tool_executor.hpp>

#include <algorithm>

namespace mira {
namespace {

Error dispatch_error(ErrorCode code, std::string message) {
    Error error;
    error.code = code;
    error.safe_message = std::move(message);
    return error;
}

Result<void> journal(IEventStore &events, RuntimeId runtime, const OperationContext &operation,
                     const char *type) {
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

} // namespace

using namespace std::chrono_literals;

Result<ManagedTaskResult>
TurnEngine::run_admitted_task(const ConversationRoute &route, std::string_view title,
                              const OperationContext &caller, ModelGateway &gateway) {
    auto operation = caller;
    operation.cancellation_requested = [&] { return !follow_up_current(route, caller); };

    const auto finish = [this, &operation](ManagedTaskResult result) -> Result<ManagedTaskResult> {
        const auto command = result.terminal_state == TaskState::Cancelled
                                 ? runtime_.cancel_task(operation.task)
                                 : runtime_.complete_task(operation.task,
                                                          {result.terminal_state, result.error});
        if (!command)
            return command.error();
        const auto settled = command.value().outcome(10s);
        if (!settled)
            return settled.error();
        if (settled.value().error)
            return *settled.value().error;
        if (settled.value().status != SettlementStatus::Applied || !settled.value().task ||
            settled.value().task->state != result.terminal_state)
            return dispatch_error(ErrorCode::InvalidState, "runtime did not settle follow-up task");
        return result;
    };
    const auto finish_failure = [&](Error error,
                                    ManagedTaskStage stage) -> Result<ManagedTaskResult> {
        ManagedTaskResult result;
        result.terminal_state = error.code == ErrorCode::Cancelled ? TaskState::Cancelled
                                                                    : TaskState::Failed;
        result.status = result.terminal_state == TaskState::Cancelled
                            ? ManagedTaskStatus::Cancelled
                            : (error.code == ErrorCode::ExecutionUncertain
                                   ? ManagedTaskStatus::Uncertain
                                   : ManagedTaskStatus::Failed);
        result.stage = stage;
        result.error = std::move(error);
        return finish(std::move(result));
    };

    if (operation.cancelled_or_expired(Timestamp::now())) {
        const auto code = operation.cancelled() ? ErrorCode::Cancelled : ErrorCode::DeadlineExceeded;
        return finish_failure(dispatch_error(code, "follow-up lost its task admission"),
                              ManagedTaskStage::Cancellation);
    }
    ConversationLoopConfig config;
    config.model_call_deadline = 60s;
    config.require_durable_tool_intent = true;
    const auto profile = gateway.router().find(model_profile_);
    if (!profile)
        return finish_failure(
            dispatch_error(ErrorCode::InvalidArgument, "conversation profile is unavailable"),
            ManagedTaskStage::Preparation);
    config.max_output_tokens_per_turn =
        std::min(config.max_output_tokens_per_turn, profile->capabilities.limits.max_output_tokens);
    config.system_prompt = ConversationSystemPrompt{
        "Re-evaluate the due commitment and carry out the work using the tools available in "
        "this task. You may decline or cancel when the commitment is no longer appropriate or "
        "the required capability is unavailable. A follow-up is complete only after you select "
        "the exact externally deliverable message with deliver_follow_up; the durable delivery "
        "receipt, not the wording of your final model answer, is the completion evidence.",
        "memory-chat-due-commitment-v2"};
    std::optional<std::string> delivery;
    auto tools = turn_tools(route, operation);
    if (!tools)
        return finish_failure(tools.error(), ManagedTaskStage::Preparation);
    auto registry = std::move(tools).value();
    BuiltinToolSpec tool;
    tool.wire_name = "deliver_follow_up";
    tool.description = "Select the exact text to deliver if this task settles successfully.";
    // Select a candidate in memory. The actual send has its own durable handoff.
    tool.has_side_effects = false;
    tool.parameters_schema = {JsonValue::Object{
        {"type", "object"},
        {"properties", JsonValue::Object{{"message", JsonValue::Object{{"type", "string"},
                                                                       {"minLength", 1},
                                                                       {"maxLength", 512}}}}},
        {"required", JsonValue::Array{"message"}},
        {"additionalProperties", false}}};
    const auto existing = registry->exposed_tools();
    if (std::ranges::any_of(existing, [](const auto &entry) {
            return entry.wire_name == "deliver_follow_up";
        }))
        return finish_failure(dispatch_error(ErrorCode::AlreadyExists,
                                             "task tool catalog already owns deliver_follow_up"),
                              ManagedTaskStage::Preparation);
    auto registered = registry->register_tool(
        std::move(tool),
        [&delivery](const JsonValue &arguments, const OperationContext &) -> Result<JsonValue> {
            const auto *field = arguments.find("message");
            const auto *message = field ? field->as_string() : nullptr;
            if (!message || message->find_first_not_of(" \t\r\n") == std::string::npos)
                return dispatch_error(ErrorCode::InvalidArgument, "follow-up message is empty");
            delivery = *message;
            return JsonValue{JsonValue::Object{{"status", "selected_for_settlement"}}};
        });
    if (!registered)
        return finish_failure(registered.error(), ManagedTaskStage::Preparation);
    // The stored goal is the task objective. Do not replace it with a generic
    // "evaluate commitment" label: the agent must receive the actual work
    // target independently of the delivery mechanism.
    ManagedTurnExecution execution{{operation.task, operation.session, operation.task_epoch,
                                    std::string(title), model_profile_},
                                   std::move(config), events_, runtime_id_, operation.session,
                                   std::move(registry)};
    if (auto started = journal(*events_, runtime_id_, operation, detail::kEvaluationStarted);
        !started)
        return finish_failure(started.error(), ManagedTaskStage::Settlement);
    const auto result = execute_turn(gateway, std::move(execution),
                                     "Previously accepted commitment: " + std::string(title),
                                     operation);
    ManagedTaskResult task_result;
    auto &terminal = task_result.terminal_state;
    auto &failure = task_result.error;
    bool ready_to_deliver = false;
    const bool declined =
        result && result.value().outcome == ConversationOutcome::Answered && !delivery;
    if (operation.cancelled()) {
        terminal = TaskState::Cancelled;
        task_result.status = ManagedTaskStatus::Cancelled;
        task_result.stage = ManagedTaskStage::Cancellation;
    } else if (declined) {
        terminal = TaskState::Cancelled;
        task_result.status = ManagedTaskStatus::Cancelled;
        task_result.stage = ManagedTaskStage::Conversation;
    } else if (!result) {
        failure = result.error();
        task_result.status = failure->code == ErrorCode::ExecutionUncertain
                                 ? ManagedTaskStatus::Uncertain
                                 : ManagedTaskStatus::Failed;
        task_result.stage = ManagedTaskStage::Conversation;
    } else if (result.value().outcome != ConversationOutcome::Answered) {
        failure = dispatch_error(ErrorCode::Unavailable, result.value().safe_summary);
        task_result.status = ManagedTaskStatus::Failed;
        task_result.stage = ManagedTaskStage::Conversation;
    } else if (!result.value().settlement_receipt) {
        failure = dispatch_error(ErrorCode::DataLoss,
                                 "follow-up selection has no durable conversation settlement");
        task_result.status = ManagedTaskStatus::Failed;
        task_result.stage = ManagedTaskStage::Settlement;
    } else if (operation.expired(Timestamp::now())) {
        failure = dispatch_error(ErrorCode::DeadlineExceeded, "follow-up delivery expired");
        task_result.status = ManagedTaskStatus::Failed;
        task_result.stage = ManagedTaskStage::Delivery;
    } else {
        ready_to_deliver = true;
    }
    if (!operation.cancelled()) {
        // Persist the terminal evaluation decision before any external output.
        const auto closed = journal(*events_, runtime_id_, operation, detail::kEvaluationClosed);
        if (!closed) {
            ready_to_deliver = false;
            terminal = TaskState::Failed;
            failure = closed.error();
            task_result.status = ManagedTaskStatus::Failed;
            task_result.stage = ManagedTaskStage::Settlement;
        }
    } else {
        ready_to_deliver = false;
    }
    if (ready_to_deliver) {
        const auto sent = publish_follow_up(route, *delivery, operation);
        task_result.stage = ManagedTaskStage::Delivery;
        if (!sent) {
            failure = sent.error();
            task_result.status = failure->code == ErrorCode::ExecutionUncertain
                                     ? ManagedTaskStatus::Uncertain
                                     : ManagedTaskStatus::Failed;
        } else if (sent.value().delivery == ReplyDelivery::Delivered) {
            task_result.delivery_id = sent.value().delivery_id;
            const auto delivered = journal(*events_, runtime_id_, operation, detail::kDelivered);
            if (delivered) {
                terminal = TaskState::Completed;
                task_result.status = ManagedTaskStatus::Completed;
            } else {
                failure = delivered.error();
                task_result.status = ManagedTaskStatus::Uncertain;
            }
        } else {
            task_result.delivery_id = sent.value().delivery_id;
            failure = dispatch_error(sent.value().delivery == ReplyDelivery::Uncertain
                                         ? ErrorCode::ExecutionUncertain
                                         : ErrorCode::Unavailable,
                                     "follow-up delivery has no confirmed receipt");
            failure->operation_id = sent.value().delivery_id;
            task_result.status = sent.value().delivery == ReplyDelivery::Uncertain
                                     ? ManagedTaskStatus::Uncertain
                                     : ManagedTaskStatus::Failed;
        }
    }

    return finish(std::move(task_result));
}
} // namespace mira
