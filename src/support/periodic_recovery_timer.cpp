#include <mira/detail/periodic_recovery_timer.hpp>

#include <kairo/executor.hpp>

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <mutex>
#include <thread>
#include <utility>

namespace mira::memory_recording_detail {
namespace {
Error timer_error(std::string_view domain, ErrorCode code, const char *message,
                  bool retryable = false) {
    Error error;
    error.code = code;
    error.domain = domain;
    error.safe_message = message;
    error.retryable = retryable;
    return error;
}
} // namespace

struct PeriodicRecoveryTimer::State final {
    State(kairo::Executor &owner, std::chrono::milliseconds timeout, std::string_view error_domain,
          Callback run)
        : executor(owner), scan_timeout(timeout), domain(error_domain), callback(std::move(run)) {}

    void execute(kairo::StopToken stop) {
        {
            const std::lock_guard lock(mutex);
            if (stopping.load() || stop.stop_requested())
                return;
            if (active_thread != std::thread::id{}) {
                ++diagnostics.skipped_overlaps;
                return;
            }
            active_thread = std::this_thread::get_id();
            ++diagnostics.scans;
        }
        struct Completion final {
            State &state;
            ~Completion() {
                const std::lock_guard lock(state.mutex);
                state.active_thread = {};
                state.drained.notify_all();
            }
        };
        const Completion completion{*this};
        try {
            auto operation = make_control_context();
            operation.deadline = operation.started_at.monotonic + scan_timeout;
            operation.cancellation_requested = [this, stop] {
                return stopping.load() || stop.stop_requested();
            };
            if (!operation.cancelled())
                callback(operation);
        } catch (...) {
            const std::lock_guard lock(mutex);
            ++diagnostics.callback_failures;
            diagnostics.last_error =
                timer_error(domain, ErrorCode::Internal, "memory recovery callback failed");
        }
    }

    void sample_executor_failures() {
        if (const auto periodic = executor.get_periodic_task_status(timer.id()))
            diagnostics.executor_failures =
                std::max(diagnostics.executor_failures, periodic->failed_count);
    }

    Result<void> stop(std::optional<std::chrono::milliseconds> timeout) {
        std::unique_lock lock(mutex);
        stopping.store(true);
        const bool self = active_thread == std::this_thread::get_id();
        sample_executor_failures();
        lock.unlock();
        const auto cancelled = timer.cancel();
        if (self)
            return timer_error(domain, ErrorCode::InvalidState,
                               "memory recovery close requires an external owner");
        lock.lock();
        const auto done = [&] { return active_thread == std::thread::id{}; };
        if (timeout) {
            if (!drained.wait_for(lock, *timeout, done))
                return timer_error(domain, ErrorCode::DeadlineExceeded,
                                   "memory recovery close awaits its active callback", true);
        } else {
            drained.wait(lock, done);
        }
        if (cancelled == kairo::TimerOperationResult::InternalError)
            return timer_error(domain, ErrorCode::Internal,
                               "memory recovery timer cancellation failed");
        return {};
    }

    kairo::Executor &executor;
    const std::chrono::milliseconds scan_timeout;
    const std::string domain;
    const Callback callback;
    std::mutex mutex;
    std::condition_variable drained;
    std::atomic<bool> stopping{false};
    std::thread::id active_thread;
    kairo::TimerHandle timer;
    RecoveryTimerStatus diagnostics;
};

PeriodicRecoveryTimer::PeriodicRecoveryTimer(std::shared_ptr<State> state)
    : state_(std::move(state)) {}

PeriodicRecoveryTimer::~PeriodicRecoveryTimer() { (void)state_->stop(std::nullopt); }

Result<std::unique_ptr<PeriodicRecoveryTimer>>
PeriodicRecoveryTimer::start(kairo::Executor &executor, std::chrono::milliseconds interval,
                             std::chrono::milliseconds timeout, std::string_view error_domain,
                             Callback callback) try {
    if (!callback || interval.count() <= 0 || interval > std::chrono::hours{1} ||
        timeout.count() <= 0 || timeout > std::chrono::minutes{1})
        return timer_error(error_domain, ErrorCode::InvalidArgument,
                           "invalid memory recovery timer configuration");
    if (!executor.get_completion_status().is_running)
        return timer_error(error_domain, ErrorCode::InvalidState,
                           "memory recovery needs a running Executor");

    auto state = std::make_shared<State>(executor, timeout, error_domain, std::move(callback));
    auto driver = std::unique_ptr<PeriodicRecoveryTimer>(new PeriodicRecoveryTimer(state));
    const std::lock_guard lock(state->mutex);
    state->timer = executor.submit_periodic_cancellable(
        interval.count(), [weak = std::weak_ptr<State>{state}](kairo::StopToken stop) {
            if (const auto owner = weak.lock())
                owner->execute(stop);
        });
    if (!state->timer.valid())
        return timer_error(error_domain, ErrorCode::Unavailable,
                           "Executor did not arm memory recovery timer");
    return driver;
} catch (...) {
    return timer_error(error_domain, ErrorCode::ResourceExhausted,
                       "Executor rejected memory recovery timer");
}

RecoveryTimerStatus PeriodicRecoveryTimer::status() const {
    const std::lock_guard lock(state_->mutex);
    state_->sample_executor_failures();
    auto status = state_->diagnostics;
    const auto timer = state_->timer.status();
    status.running =
        !state_->stopping.load() && timer && timer->state == kairo::TimerState::Scheduled;
    return status;
}

Result<void> PeriodicRecoveryTimer::close(std::chrono::milliseconds timeout) {
    if (timeout.count() < 0)
        return timer_error(state_->domain, ErrorCode::InvalidArgument,
                           "invalid memory recovery close timeout");
    return state_->stop(timeout);
}

} // namespace mira::memory_recording_detail
