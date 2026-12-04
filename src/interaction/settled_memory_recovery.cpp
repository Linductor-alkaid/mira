#include <mira/settled_memory_recovery.hpp>

#include "interaction_coordinator_support.hpp"

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <thread>

namespace mira {
namespace {
Error recovery_error(ErrorCode code, const char *message, bool retryable = false) {
    Error error;
    error.code = code;
    error.domain = "mira.settled_memory_recovery";
    error.safe_message = message;
    error.retryable = retryable;
    return error;
}

Result<void> check_admission(const OperationContext &operation) {
    if (!operation.deadline)
        return recovery_error(ErrorCode::InvalidArgument, "memory recovery needs a scan deadline");
    if (operation.cancelled())
        return recovery_error(ErrorCode::Cancelled, "memory recovery scan was cancelled");
    if (operation.expired(Timestamp::now()))
        return recovery_error(ErrorCode::DeadlineExceeded, "memory recovery scan expired");
    return {};
}
} // namespace

SettledMemoryRecovery::SettledMemoryRecovery(InteractionCoordinator &coordinator,
                                             const PrincipalContext &owner, std::size_t batch_limit)
    : coordinator_(coordinator), tenant_(owner.tenant_id), user_(owner.user_id),
      identity_version_(owner.identity_version), batch_limit_(batch_limit) {}

Result<void> SettledMemoryRecovery::release_binding(TaskId task,
                                                    std::optional<OperationId> operation) {
    auto &impl = *coordinator_.impl_;
    const auto found = impl.memory_works.find(task);
    if (found == impl.memory_works.end() || !found->second.recovered_for_batch)
        return {};
    const auto &latest = found->second.status.job;
    if ((latest ? std::optional{latest->operation} : std::nullopt) != operation)
        return {};
    auto released = impl.memory->release_work(task);
    if (!released && released.error().code != ErrorCode::NotFound)
        return released.error();
    impl.memory_works.erase(found);
    return {};
}

Result<SettledMemoryRecoveryReport>
SettledMemoryRecovery::advance(const PrincipalContext &principal,
                               const OperationContext &operation) {
    const std::unique_lock serialize(mutex_, std::try_to_lock);
    if (!serialize.owns_lock())
        return recovery_error(ErrorCode::Unavailable, "memory recovery scan is busy", true);
    if (principal.tenant_id != tenant_ || principal.user_id != user_ ||
        principal.identity_version != identity_version_)
        return recovery_error(ErrorCode::PermissionDenied, "memory recovery identity changed");
    auto &impl = *coordinator_.impl_;
    if (batch_limit_ == 0 || batch_limit_ > impl.config.max_replay_page)
        return recovery_error(ErrorCode::InvalidArgument, "memory recovery batch limit is invalid");
    if (const auto ready = check_admission(operation); !ready)
        return ready.error();
    // Input submission can hold this lock while it awaits a finite Executor task.
    const std::unique_lock submit(impl.submit_mutex, std::try_to_lock);
    if (!submit.owns_lock())
        return recovery_error(ErrorCode::Unavailable, "memory recovery coordinator is busy", true);
    if (const auto allowed = impl.check_memory_intent_access(principal); !allowed)
        return allowed.error();

    SettledMemoryRecoveryReport report;
    for (auto job = active_.begin(); job != active_.end();) {
        const auto &[task, handle] = *job;
        if (handle.result.wait_for(std::chrono::seconds{0}) != std::future_status::ready) {
            ++job;
            continue;
        }
        SettledMemoryRecoveryOutcome outcome{.task = task, .operation = handle.operation};
        try {
            const auto &finished = handle.result.get();
            if (finished) {
                outcome.through = finished.value().through_event_sequence;
                outcome.more_pending = finished.value().more_pending;
                outcome.awaiting_approval = finished.value().consolidation.pending_approval.size();
            } else {
                outcome.error = finished.error();
            }
        } catch (...) {
            outcome.error = recovery_error(ErrorCode::Internal, "memory Record future failed");
        }
        const bool can_release = outcome.awaiting_approval == 0;
        report.outcomes.push_back(std::move(outcome));
        if (can_release) {
            if (auto released = release_binding(task, handle.operation); !released)
                report.outcomes.push_back(
                    {.task = task, .operation = handle.operation, .error = released.error()});
        }
        job = active_.erase(job);
    }

    report.in_flight = active_.size();
    const auto available = batch_limit_ - active_.size();
    if (available == 0)
        return report;

    std::vector<TaskId> live_page;
    {
        const std::lock_guard lock(impl.mutex);
        const auto owner = impl.registry.find(impl.key_of(principal));
        if (owner != impl.registry.end()) {
            const auto &tasks = owner->second.tasks;
            if (live_offset_ >= tasks.size())
                live_offset_ = 0;
            const auto end = live_offset_ + std::min(available, tasks.size() - live_offset_);
            for (auto index = live_offset_; index < end; ++index)
                live_page.push_back(tasks[index].task_id);
        }
    }
    for (const auto task : live_page) {
        if (const auto ready = check_admission(operation); !ready) {
            report.scan_error = ready.error();
            return report;
        }
        ++live_offset_;
        if (const auto projected = impl.project_live_memory_completion(principal, task, operation);
            !projected)
            report.outcomes.push_back({.task = task, .operation = {}, .error = projected.error()});
    }

    const auto page = impl.find_pending_settled_memory(principal, after_, available, operation);
    if (!page) {
        report.scan_error = page.error();
        return report;
    }
    active_.reserve(active_.size() + page.value().entries.size());
    report.submissions.reserve(page.value().entries.size());
    for (const auto &candidate : page.value().entries) {
        if (const auto ready = check_admission(operation); !ready) {
            report.scan_error = ready.error();
            return report;
        }
        if (!candidate.committed_through) {
            report.outcomes.push_back({.task = candidate.task,
                                       .operation = {},
                                       .error = candidate.committed_through.error()});
            continue;
        }
        if (std::ranges::any_of(active_,
                                [&](const auto &job) { return job.first == candidate.task; }))
            continue;
        auto work = operation;
        work.task = candidate.task;
        work.session = candidate.session;
        work.task_epoch = candidate.task_epoch;
        auto admitted = impl.continue_settled_memory(principal, work, true);
        if (!admitted) {
            report.outcomes.push_back(
                {.task = candidate.task, .operation = {}, .error = admitted.error()});
            if (auto released = release_binding(candidate.task, {}); !released)
                report.outcomes.push_back(
                    {.task = candidate.task, .operation = {}, .error = released.error()});
            continue;
        }
        active_.emplace_back(candidate.task, admitted.value());
        report.submissions.push_back({candidate.task, std::move(admitted).value()});
        ++report.in_flight;
    }
    after_ = page.value().has_more ? page.value().next_sequence : 0;
    return report;
}

struct SettledMemoryRecoveryPoller::State final {
    State(kairo::Executor &owner_executor, InteractionCoordinator &coordinator,
          const PrincipalContext &owner, SettledMemoryPrincipalProvider provider,
          SettledMemoryRecoveryObserver observer, SettledMemoryRecoveryPollerOptions configuration)
        : executor(owner_executor), recovery(coordinator, owner, configuration.batch_limit),
          principal_provider(std::move(provider)), report_observer(std::move(observer)),
          options(configuration) {}

    void failure(Error error) {
        const std::lock_guard lock(mutex);
        ++diagnostics.failures;
        diagnostics.last_error = std::move(error);
    }

    void collect(const SettledMemoryRecoveryReport &report, bool scan_cancelled) {
        const std::lock_guard lock(mutex);
        diagnostics.submitted += report.submissions.size();
        diagnostics.in_flight = report.in_flight;
        for (const auto &outcome : report.outcomes) {
            if (outcome.error) {
                if (scan_cancelled && outcome.operation.is_nil() &&
                    outcome.error->code == ErrorCode::Cancelled)
                    continue;
                ++diagnostics.failures;
                diagnostics.last_error = outcome.error;
            } else if (outcome.through) {
                ++diagnostics.completed_batches;
            }
        }
        if (report.scan_error &&
            (!scan_cancelled || report.scan_error->code != ErrorCode::Cancelled)) {
            ++diagnostics.failures;
            diagnostics.last_error = report.scan_error;
        }
    }

    void tick(kairo::StopToken stop) {
        {
            const std::lock_guard lock(mutex);
            if (stopping.load() || stop.stop_requested())
                return;
            if (callback_thread != std::thread::id{}) {
                ++diagnostics.skipped_overlaps;
                return;
            }
            callback_thread = std::this_thread::get_id();
            ++diagnostics.scans;
        }
        struct Finish final {
            State &state;
            ~Finish() {
                const std::lock_guard lock(state.mutex);
                state.callback_thread = {};
                state.drained.notify_all();
            }
        };
        const Finish finish{*this};

        auto context = make_control_context();
        context.deadline = context.started_at.monotonic + options.scan_timeout;
        context.cancellation_requested = [this, stop] {
            return stopping.load() || stop.stop_requested();
        };
        try {
            const auto principal = principal_provider(context);
            if (context.cancelled())
                return;
            if (!principal) {
                failure(principal.error());
                return;
            }
            if (context.expired(Timestamp::now())) {
                failure(recovery_error(ErrorCode::DeadlineExceeded,
                                       "memory recovery authorization missed the scan deadline"));
                return;
            }
            if (!principal.value()) {
                const std::lock_guard lock(mutex);
                ++diagnostics.authorization_unavailable;
                return;
            }
            const auto report = recovery.advance(*principal.value(), context);
            if (!report) {
                if (!context.cancelled() || report.error().code != ErrorCode::Cancelled)
                    failure(report.error());
                return;
            }
            collect(report.value(), context.cancelled());
            if (report_observer && !context.cancelled())
                report_observer(report.value());
        } catch (...) {
            failure(recovery_error(ErrorCode::Internal, "memory recovery host callback failed"));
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
        const auto self = callback_thread == std::this_thread::get_id();
        sample_executor_failures();
        lock.unlock();
        const auto cancelled = timer.cancel();
        if (self)
            return recovery_error(ErrorCode::InvalidState,
                                  "memory recovery close requires an external owner");
        lock.lock();
        const auto done = [&] { return callback_thread == std::thread::id{}; };
        if (timeout) {
            if (!drained.wait_for(lock, *timeout, done))
                return recovery_error(ErrorCode::DeadlineExceeded,
                                      "memory recovery close awaits its active callback", true);
        } else {
            drained.wait(lock, done);
        }
        if (cancelled == kairo::TimerOperationResult::InternalError)
            return recovery_error(ErrorCode::Internal, "memory recovery timer cancellation failed");
        return {};
    }

    kairo::Executor &executor;
    SettledMemoryRecovery recovery;
    const SettledMemoryPrincipalProvider principal_provider;
    const SettledMemoryRecoveryObserver report_observer;
    const SettledMemoryRecoveryPollerOptions options;
    std::mutex mutex;
    std::condition_variable drained;
    std::atomic<bool> stopping{false};
    std::thread::id callback_thread;
    kairo::TimerHandle timer;
    SettledMemoryRecoveryPollerStatus diagnostics;
};

SettledMemoryRecoveryPoller::SettledMemoryRecoveryPoller(std::shared_ptr<State> state)
    : state_(std::move(state)) {}

SettledMemoryRecoveryPoller::~SettledMemoryRecoveryPoller() { (void)state_->stop(std::nullopt); }

Result<std::unique_ptr<SettledMemoryRecoveryPoller>> SettledMemoryRecoveryPoller::start(
    kairo::Executor &executor, InteractionCoordinator &coordinator, const PrincipalContext &owner,
    SettledMemoryPrincipalProvider principal_provider, SettledMemoryRecoveryObserver observer,
    SettledMemoryRecoveryPollerOptions options) {
    if (owner.tenant_id.is_nil() || owner.user_id.is_nil() || !principal_provider ||
        options.batch_limit == 0 || options.interval.count() <= 0 ||
        options.interval > std::chrono::hours{1} || options.scan_timeout.count() <= 0 ||
        options.scan_timeout > std::chrono::minutes{1})
        return recovery_error(ErrorCode::InvalidArgument,
                              "invalid memory recovery poller configuration");
    if (!executor.get_completion_status().is_running)
        return recovery_error(ErrorCode::InvalidState, "memory recovery needs a running Executor");
    auto state = std::make_shared<State>(
        executor, coordinator, owner, std::move(principal_provider), std::move(observer), options);
    auto poller =
        std::unique_ptr<SettledMemoryRecoveryPoller>(new SettledMemoryRecoveryPoller(state));
    const std::lock_guard lock(state->mutex);
    try {
        state->timer = executor.submit_periodic_cancellable(
            options.interval.count(), [weak = std::weak_ptr<State>{state}](kairo::StopToken stop) {
                if (const auto owned = weak.lock())
                    owned->tick(stop);
            });
    } catch (...) {
        return recovery_error(ErrorCode::ResourceExhausted,
                              "Executor rejected memory recovery timer");
    }
    if (!state->timer.valid())
        return recovery_error(ErrorCode::Unavailable, "Executor did not arm memory recovery timer");
    return poller;
}

SettledMemoryRecoveryPollerStatus SettledMemoryRecoveryPoller::status() const {
    const std::lock_guard lock(state_->mutex);
    state_->sample_executor_failures();
    auto status = state_->diagnostics;
    const auto timer = state_->timer.status();
    status.running =
        !state_->stopping.load() && timer && timer->state == kairo::TimerState::Scheduled;
    return status;
}

Result<void> SettledMemoryRecoveryPoller::close(std::chrono::milliseconds timeout) {
    if (timeout.count() < 0)
        return recovery_error(ErrorCode::InvalidArgument, "invalid memory recovery close timeout");
    return state_->stop(timeout);
}
} // namespace mira
