#include <mira/detail/periodic_recovery_timer.hpp>
#include <mira/settled_memory_recovery.hpp>

#include "interaction_coordinator_support.hpp"

#include <algorithm>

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
    State(InteractionCoordinator &coordinator, const PrincipalContext &owner,
          SettledMemoryPrincipalProvider provider, SettledMemoryRecoveryObserver observer,
          std::size_t batch_limit)
        : recovery(coordinator, owner, batch_limit), principal_provider(std::move(provider)),
          report_observer(std::move(observer)) {}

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

    void tick(const OperationContext &context) {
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

    SettledMemoryRecovery recovery;
    const SettledMemoryPrincipalProvider principal_provider;
    const SettledMemoryRecoveryObserver report_observer;
    std::mutex mutex;
    SettledMemoryRecoveryPollerStatus diagnostics;
    std::unique_ptr<memory_recording_detail::PeriodicRecoveryTimer> timer;
};

SettledMemoryRecoveryPoller::SettledMemoryRecoveryPoller(std::shared_ptr<State> state)
    : state_(std::move(state)) {}

SettledMemoryRecoveryPoller::~SettledMemoryRecoveryPoller() { state_->timer.reset(); }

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
    auto state = std::make_shared<State>(coordinator, owner, std::move(principal_provider),
                                         std::move(observer), options.batch_limit);
    auto poller =
        std::unique_ptr<SettledMemoryRecoveryPoller>(new SettledMemoryRecoveryPoller(state));
    auto timer = memory_recording_detail::PeriodicRecoveryTimer::start(
        executor, options.interval, options.scan_timeout, "mira.settled_memory_recovery",
        [weak = std::weak_ptr<State>{state}](const OperationContext &operation) {
            if (const auto recovery = weak.lock())
                recovery->tick(operation);
        });
    if (!timer)
        return timer.error();
    state->timer = std::move(timer).value();
    return poller;
}

SettledMemoryRecoveryPollerStatus SettledMemoryRecoveryPoller::status() const {
    const auto cadence = state_->timer->status();
    const std::lock_guard lock(state_->mutex);
    auto status = state_->diagnostics;
    status.running = cadence.running;
    status.scans = cadence.scans;
    status.skipped_overlaps = cadence.skipped_overlaps;
    status.executor_failures = cadence.executor_failures;
    status.failures += cadence.callback_failures;
    if (cadence.last_error)
        status.last_error = cadence.last_error;
    return status;
}

Result<void> SettledMemoryRecoveryPoller::close(std::chrono::milliseconds timeout) {
    return state_->timer->close(timeout);
}
} // namespace mira
