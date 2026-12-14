#pragma once

namespace mira::detail {

// DEC-283 retains the original commitment events for existing recovery projections.
inline constexpr auto kEvaluationStarted = "CommitmentEvaluationStarted";
inline constexpr auto kEvaluationClosed = "CommitmentEvaluationClosed";
inline constexpr auto kDelivered = "CommitmentDelivered";

} // namespace mira::detail
