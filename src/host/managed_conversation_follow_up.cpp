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

Result<bool> TurnEngine::run_admitted_task(const ConversationRoute &route, std::string_view title,
                                           const OperationContext &caller, ModelGateway &gateway) {
    auto operation = caller;
    operation.cancellation_requested = [&] { return !follow_up_current(route, caller); };
    if (operation.cancelled_or_expired(Timestamp::now()))
        return dispatch_error(ErrorCode::Cancelled, "follow-up lost its task admission");
    ConversationLoopConfig config;
    config.model_call_deadline = 60s;
    const auto profile = gateway.router().find(model_profile_);
    if (!profile)
        return dispatch_error(ErrorCode::InvalidArgument, "conversation profile is unavailable");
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
        return tools.error();
    auto registry = std::move(tools).value();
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
    const auto existing = registry->exposed_tools();
    if (std::ranges::any_of(existing, [](const auto &entry) {
            return entry.wire_name == "deliver_follow_up";
        }))
        return dispatch_error(ErrorCode::AlreadyExists,
                              "task tool catalog already owns deliver_follow_up");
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
        return registered.error();
    ManagedTurnExecution execution{{operation.task, operation.session, operation.task_epoch,
                                    "Evaluate the due commitment.", model_profile_},
                                   std::move(config), events_, runtime_id_, operation.session,
                                   std::move(registry)};
    if (auto started = journal(*events_, runtime_id_, operation, detail::kEvaluationStarted);
        !started)
        return started.error();
    const auto result = execute_turn(gateway, std::move(execution),
                                     "Previously accepted commitment: " + std::string(title),
                                     operation);
    auto terminal = TaskState::Failed;
    bool ready_to_deliver = false;
    std::optional<Error> failure;
    const bool declined =
        result && result.value().outcome == ConversationOutcome::Answered && !delivery;
    if (operation.cancelled() || declined) {
        terminal = TaskState::Cancelled;
    } else if (!result) {
        failure = result.error();
    } else if (result.value().outcome != ConversationOutcome::Answered) {
        failure = dispatch_error(ErrorCode::Unavailable, result.value().safe_summary);
    } else if (!result.value().settlement_receipt) {
        failure = dispatch_error(ErrorCode::DataLoss,
                                 "follow-up selection has no durable conversation settlement");
    } else if (operation.expired(Timestamp::now())) {
        failure = dispatch_error(ErrorCode::DeadlineExceeded, "follow-up delivery expired");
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
        }
    } else {
        ready_to_deliver = false;
    }
    if (ready_to_deliver) {
        const auto sent = publish_follow_up(route, *delivery, operation);
        if (!sent) {
            failure = sent.error();
        } else if (sent.value().delivery == ReplyDelivery::Delivered) {
            const auto delivered = journal(*events_, runtime_id_, operation, detail::kDelivered);
            if (delivered)
                terminal = TaskState::Completed;
            else
                failure = delivered.error();
        } else {
            failure = dispatch_error(sent.value().delivery == ReplyDelivery::Uncertain
                                         ? ErrorCode::ExecutionUncertain
                                         : ErrorCode::Unavailable,
                                     "follow-up delivery has no confirmed receipt");
            failure->operation_id = sent.value().delivery_id;
        }
    }

    const auto command = terminal == TaskState::Cancelled
                             ? runtime_.cancel_task(operation.task)
                             : runtime_.complete_task(operation.task, {terminal, failure});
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
        return *failure;
    }
    return true;
}
} // namespace mira
