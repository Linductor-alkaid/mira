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
    const std::lock_guard serialize(impl.submit_mutex);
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
    if (batch_limit_ == 0 || batch_limit_ > coordinator_.impl_->config.max_replay_page)
        return recovery_error(ErrorCode::InvalidArgument, "memory recovery batch limit is invalid");
    if (const auto ready = check_admission(operation); !ready)
        return ready.error();
    if (const auto owner = coordinator_.impl_->memory_intent_owner(principal); !owner)
        return owner.error();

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
    const auto page = coordinator_.pending_settled_memory(principal, after_, available, operation);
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
        auto admitted = coordinator_.continue_settled_memory_impl(principal, work, true);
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
} // namespace mira
