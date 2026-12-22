#include <mira/model_supervisor.hpp>

#include <string>
#include <utility>

namespace mira {
namespace {

[[nodiscard]] bool same_domain(const Error &error, ModelDomainCode code) {
    return error.domain == "mira.model" && error.domain_code == static_cast<std::int32_t>(code);
}

} // namespace

std::string circuit_state_name(CircuitState state) {
    switch (state) {
    case CircuitState::Unknown:
        return "Unknown";
    case CircuitState::Healthy:
        return "Healthy";
    case CircuitState::Degraded:
        return "Degraded";
    case CircuitState::OpenCircuit:
        return "OpenCircuit";
    case CircuitState::Probing:
        return "Probing";
    }
    return "Unknown";
}

ProviderCircuit::ProviderCircuit(CircuitConfig config) : config_(config) {}

void ProviderCircuit::record_success() {
    if (state_ == CircuitState::OpenCircuit)
        return;
    failures_ = 0;
    if (state_ == CircuitState::Healthy)
        return;
    if (++successes_ >= config_.consecutive_successes_to_close)
        state_ = CircuitState::Healthy;
    else if (state_ != CircuitState::Probing)
        state_ = CircuitState::Degraded;
}

void ProviderCircuit::record_failure(Clock::time_point now) {
    if (state_ == CircuitState::OpenCircuit)
        return;
    ++failures_;
    successes_ = 0;
    if (state_ == CircuitState::Probing || failures_ >= config_.consecutive_failures_to_open) {
        state_ = CircuitState::OpenCircuit;
        opened_ = now;
        ++generation_;
    } else {
        state_ = CircuitState::Degraded;
    }
}

std::optional<std::uint64_t> ProviderCircuit::begin_request(Clock::time_point now) {
    if (!admits_requests(now))
        return {};
    if (state_ == CircuitState::OpenCircuit)
        state_ = CircuitState::Probing;
    if (state_ == CircuitState::Probing) {
        ++generation_;
        probe_in_flight_ = true;
    }
    return generation_;
}

void ProviderCircuit::finish_request(std::uint64_t generation, std::optional<bool> succeeded,
                                     Clock::time_point now) {
    if (generation != generation_)
        return;
    probe_in_flight_ = false;
    if (!succeeded)
        return;
    if (*succeeded)
        record_success();
    else
        record_failure(now);
}

bool ProviderCircuit::admits_requests(Clock::time_point now) const noexcept {
    if (state_ == CircuitState::OpenCircuit)
        return now - opened_ >= config_.cooldown;
    return !probe_in_flight_;
}

RetryDecision ProviderSupervisor::evaluate(const Error &failure, RequestStage stage,
                                           const RetryBudget &budget,
                                           const ProviderCircuit &circuit) const {
    RetryDecision decision;

    // Budgets first: no retry beyond attempts, time or circuit admission.
    if (budget.attempts_used >= budget.max_attempts) {
        decision.action = RetryAction::GiveUp;
        decision.reason = "retry attempt budget exhausted";
        return decision;
    }
    if (budget.elapsed >= budget.total_budget) {
        decision.action = RetryAction::GiveUp;
        decision.reason = "retry time budget exhausted";
        return decision;
    }
    if (!circuit.admits_requests()) {
        decision.action = RetryAction::GiveUp;
        decision.reason = "circuit is open";
        return decision;
    }

    // Ambiguous completions: the remote may have processed the request, so
    // the default is to stop, not to blindly resend.
    if (same_domain(failure, ModelDomainCode::AmbiguousCompletion)) {
        decision.action = RetryAction::GiveUp;
        decision.reason = "ambiguous completion requires recovery policy, not retry";
        return decision;
    }

    switch (stage) {
    case RequestStage::LocalRejection:
        decision.action = RetryAction::GiveUp;
        decision.reason = "local rejection never reaches the wire";
        return decision;
    case RequestStage::PreWriteFailure:
        if (!failure.retryable) {
            decision.action = RetryAction::GiveUp;
            decision.reason = "failure is not marked retryable";
            return decision;
        }
        decision.action = RetryAction::RetryNow;
        decision.reason = "pre-write transport failures are safe to resend";
        return decision;
    case RequestStage::PartialWrite:
    case RequestStage::AwaitingResponse:
    case RequestStage::StreamBroken:
        decision.reason = "request bytes left or dispatch status unknown";
        return decision;
    }
    return decision;
}

} // namespace mira
