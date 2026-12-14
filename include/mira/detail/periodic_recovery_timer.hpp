#pragma once

#include <mira/environment.hpp>

#include <chrono>
#include <functional>
#include <memory>

namespace kairo {
class Executor;
}

namespace mira::memory_recording_detail {

struct RecoveryTimerStatus final {
    bool running = false;
    std::size_t scans = 0;
    std::size_t skipped_overlaps = 0;
    std::uint64_t executor_failures = 0;
    std::size_t callback_failures = 0;
    std::optional<Error> last_error{};
};

// Kairo owns the cadence. The enclosing host owns callback dependencies and
// closes the timer before retiring them.
class PeriodicRecoveryTimer final {
  public:
    using Callback = std::function<void(const OperationContext &)>;

    [[nodiscard]] static Result<std::unique_ptr<PeriodicRecoveryTimer>>
    start(kairo::Executor &executor, std::chrono::milliseconds interval,
          std::chrono::milliseconds timeout, std::string_view error_domain, Callback callback);
    ~PeriodicRecoveryTimer();
    PeriodicRecoveryTimer(const PeriodicRecoveryTimer &) = delete;
    PeriodicRecoveryTimer &operator=(const PeriodicRecoveryTimer &) = delete;

    [[nodiscard]] RecoveryTimerStatus status() const;
    [[nodiscard]] Result<void> close(std::chrono::milliseconds timeout);

  private:
    struct State;
    explicit PeriodicRecoveryTimer(std::shared_ptr<State> state);
    std::shared_ptr<State> state_;
};

} // namespace mira::memory_recording_detail
