#include <mira/managed_conversation.hpp>

#include <atomic>
#include <kairo/comm/phase_gate.hpp>

namespace mira {
namespace {
Error failure(ErrorCode code, const char *summary) {
    return Error{.code = code,
                 .domain = "mira.managed-conversation",
                 .retryable = false,
                 .safe_message = summary,
                 .diagnostic_artifact = {},
                 .operation_id = {}};
}
} // namespace

Result<std::optional<std::size_t>>
ManagedConversation::resolve_turn(std::string_view input_id, std::optional<TurnContent> retry,
                                  std::size_t count,
                                  const std::function<RetainedInput(std::size_t)> &read) {
    if (input_id.empty() || !read)
        return failure(ErrorCode::InvalidArgument, "missing input identity or receipt reader");
    std::optional<std::size_t> match;
    bool conflict = false;
    try {
        for (std::size_t i = 0; i < count; ++i) {
            const auto prior = read(i);
            if (prior.input_id != input_id)
                continue;
            if (match)
                return failure(ErrorCode::DataLoss, "ambiguous conversation receipt");
            match = i;
            conflict = retry && *retry != prior.content;
        }
    } catch (...) {
        return failure(ErrorCode::Unavailable, "conversation receipt lookup failed");
    }
    if (conflict)
        return failure(ErrorCode::AlreadyExists, "message ID already used for different input");
    return match;
}

Result<void> ManagedConversation::admit_turn(const std::function<bool(TurnPermit)> &stage,
                                             const std::function<TurnPersistence()> &persist,
                                             const std::function<void()> &acknowledge) {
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
