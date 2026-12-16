#include <mira/managed_conversation.hpp>

#include <atomic>
#include <kairo/comm/phase_gate.hpp>

namespace mira {

Result<void> ManagedConversation::admit_turn(const std::function<bool(TurnPermit)> &stage,
                                             const std::function<TurnPersistence()> &persist,
                                             const std::function<void()> &acknowledge) {
    const auto failure = [](ErrorCode code, const char *summary) {
        return Error{.code = code,
                     .domain = "mira.managed-conversation",
                     .retryable = false,
                     .safe_message = summary,
                     .diagnostic_artifact = {},
                     .operation_id = {}};
    };
    if (!stage || !persist || !acknowledge)
        return failure(ErrorCode::InvalidArgument, "missing conversation admission callback");

    // Claim before waiting so cancellation cannot leave a reusable permit.
    struct Admission {
        kairo::comm::PhaseGate gate{"conversation-admission"};
        std::atomic_flag claimed{};
    };
    auto admission = std::make_shared<Admission>();
    const auto reject = [&](ErrorCode code, const char *summary) {
        admission->gate.close();
        return failure(code, summary);
    };
    bool staged = false;
    try {
        staged = stage([admission](const OperationContext &context) {
            if (admission->claimed.test_and_set())
                return false;
            while (!admission->gate.has_reached(1)) {
                if (admission->gate.is_closed() || context.cancelled_or_expired(Timestamp::now()))
                    return false;
                (void)admission->gate.wait_for(1, std::chrono::milliseconds{10});
            }
            return !context.cancelled_or_expired(Timestamp::now());
        });
    } catch (...) {
        return reject(ErrorCode::Unavailable, "conversation task staging failed");
    }
    if (!staged)
        return reject(ErrorCode::ResourceExhausted, "conversation task was rejected");
    try {
        const auto outcome = persist();
        if (outcome == TurnPersistence::NotWritten)
            return reject(ErrorCode::Unavailable, "conversation input was not persisted");
        if (outcome != TurnPersistence::Accepted)
            return reject(ErrorCode::ExecutionUncertain,
                          "conversation storage needs reconciliation");
        acknowledge();
        if (admission->gate.advance_to(1))
            return {};
    } catch (...) {
        // Storage may already contain the receipt. A retry must consult it.
    }
    return reject(ErrorCode::ExecutionUncertain, "conversation admission needs reconciliation");
}

} // namespace mira
