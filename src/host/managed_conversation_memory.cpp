#include <mira/managed_conversation_memory.hpp>

#include <mira/event_store.hpp>
#include <mira/turn_engine.hpp>

#include <chrono>
#include <future>

namespace mira {
namespace {

using namespace std::chrono_literals;
constexpr auto kMemoryWritten = "mira.conversation.memory-written.v1";

Error failure(ErrorCode code, std::string message) {
    return {.code = code,
            .domain = "mira.managed-conversation",
            .safe_message = std::move(message),
            .diagnostic_artifact = {},
            .operation_id = {}};
}

Result<void> append_memory_marker(IEventStore &events, RuntimeId runtime, OperationId id) {
    const AppendRequest request{EventId::generate(),
                                runtime,
                                SessionId{id.value},
                                {},
                                {kMemoryWritten, {}, EventClass::Critical}};
    const auto written = events.append(request);
    if (!written)
        return written.error();
    if (written.value().event_id != request.event_id ||
        written.value().achieved < Durability::ProcessCrash)
        return failure(ErrorCode::Unavailable, "managed conversation journal is not durable");
    return {};
}

} // namespace

namespace host_detail {

Result<MemoryAgentResult> await_memory_job(const InteractionCoordinator &coordinator,
                                           const PrincipalContext &principal,
                                           const OperationContext &context,
                                           MemoryAgentMode mode) try {
    const auto status = coordinator.memory_status(principal, context.task);
    if (!status)
        return status.error();
    if (status.value().error)
        return *status.value().error;
    if (!status.value().job)
        return failure(ErrorCode::InvalidState, "memory job was not submitted");
    const auto &future = status.value().job->result;
    while (future.wait_for(20ms) != std::future_status::ready) {
        if (context.cancelled())
            return failure(ErrorCode::Cancelled, "memory wait was cancelled");
        if (context.expired(Timestamp::now()))
            return failure(ErrorCode::DeadlineExceeded, "memory job exceeded the wait deadline");
    }
    const auto &result = future.get();
    if (!result)
        return result.error();
    if (result.value().mode != mode)
        return failure(ErrorCode::InvalidState, "unexpected conversation memory job");
    if (result.value().more_pending)
        return failure(ErrorCode::Unavailable, "settled memory has pages pending recovery");
    return result.value();
} catch (...) {
    return failure(ErrorCode::Unavailable, "conversation memory job failed");
}

} // namespace host_detail

Result<ManagedTurnReceipt> TurnEngine::reconcile_memory(const ConversationRoute &route,
                                                        OperationId delivery_id,
                                                        const OperationContext &caller,
                                                        ManagedTurnReceipt receipt) {
    const auto ledger = coordinator_.input_record(delivery_id.to_string());
    if (!ledger)
        return ledger.error();
    if (!ledger.value().task_id || !ledger.value().session_id || !ledger.value().settled_memory)
        return failure(ErrorCode::InvalidState, "delivered conversation has no memory settlement");

    auto context = caller;
    context.operation = delivery_id;
    context.task = *ledger.value().task_id;
    context.session = *ledger.value().session_id;
    context.task_epoch = ledger.value().settled_memory->task_epoch;
    const auto deadline = Timestamp::now().monotonic + 10s;
    context.deadline = std::min(context.deadline.value_or(deadline), deadline);
    if (context.cancelled_or_expired(Timestamp::now())) {
        receipt.memory_error =
            failure(ErrorCode::DeadlineExceeded, "memory reconciliation deadline elapsed");
        return receipt;
    }

    const auto submitted = coordinator_.continue_settled_memory(route.principal, context);
    if (!submitted) {
        receipt.memory_error = submitted.error();
        return receipt;
    }
    const auto &future = submitted.value().result;
    while (future.wait_for(20ms) != std::future_status::ready) {
        if (context.cancelled()) {
            receipt.memory_error = failure(ErrorCode::Cancelled, "memory reconciliation cancelled");
            return receipt;
        }
        if (context.expired(Timestamp::now())) {
            receipt.memory_error =
                failure(ErrorCode::DeadlineExceeded, "memory reconciliation exceeded its deadline");
            return receipt;
        }
    }
    const auto &result = future.get();
    if (!result) {
        receipt.memory_error = result.error();
        return receipt;
    }
    if (result.value().more_pending) {
        receipt.memory_error =
            failure(ErrorCode::Unavailable, "memory reconciliation has pages pending");
        return receipt;
    }
    if (const auto saved = append_memory_marker(*events_, runtime_id_, delivery_id); !saved) {
        receipt.memory_error = saved.error();
        return receipt;
    }
    receipt.memory_write = MemoryWriteState::Written;
    receipt.memory_reconciliation_pending = false;
    receipt.memory_error.reset();
    receipt.needs_reconciliation = false;
    receipt.diagnostics.push_back("memory-reconciliation completed without redelivery");
    return receipt;
}

} // namespace mira
