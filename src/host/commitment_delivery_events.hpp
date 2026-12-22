#pragma once

#include <mira/core_contracts.hpp>

namespace mira {
class IEventStore;
struct GoalDispatchReceipt;

namespace detail {

// DEC-283 retains the original commitment events for existing recovery projections.
inline constexpr auto kEvaluationStarted = "CommitmentEvaluationStarted";
inline constexpr auto kEvaluationClosed = "CommitmentEvaluationClosed";
inline constexpr auto kDelivered = "CommitmentDelivered";

// Only one-shot evaluations with a complete, effect-free prefix may restart.
Result<bool> can_restart_evaluation(IEventStore &events, const GoalDispatchReceipt &dispatch);

} // namespace detail
} // namespace mira
