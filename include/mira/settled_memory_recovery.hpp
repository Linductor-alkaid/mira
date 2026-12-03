#pragma once

#include <mira/interaction_coordinator.hpp>

#include <mutex>
#include <utility>

namespace mira {

struct SettledMemoryRecoveryOutcome final {
    TaskId task;
    // Nil if discovery or admission failed before a Record was submitted.
    OperationId operation;
    std::optional<SessionSequence> through{};
    bool more_pending = false;
    std::size_t awaiting_approval = 0;
    std::optional<Error> error{};
};

struct SettledMemoryRecoverySubmission final {
    TaskId task;
    MemoryAgentHandle job;
};

struct SettledMemoryRecoveryReport final {
    // The authorized handles issued in this pass, including for review of
    // Record proposals that require approval.
    std::vector<SettledMemoryRecoverySubmission> submissions;
    std::size_t in_flight = 0;
    std::vector<SettledMemoryRecoveryOutcome> outcomes;
    std::optional<Error> scan_error;
};

// Host-owned progress for one identity version. Keep the coordinator alive
// and stop calling advance before closing it. Record jobs still belong to
// MemoryAgentService and use its deadline and shutdown path.
class SettledMemoryRecovery final {
  public:
    SettledMemoryRecovery(InteractionCoordinator &, const PrincipalContext &owner,
                          std::size_t batch_limit = 8);

    // One bounded pass on the host's existing Executor cadence. Consume only
    // ready futures. The control context bounds discovery and new admissions.
    [[nodiscard]] Result<SettledMemoryRecoveryReport> advance(const PrincipalContext &,
                                                              const OperationContext &);

  private:
    [[nodiscard]] Result<void> release_binding(TaskId, std::optional<OperationId>);

    InteractionCoordinator &coordinator_;
    const TenantId tenant_;
    const UserId user_;
    const GrantVersion identity_version_;
    const std::size_t batch_limit_;
    std::mutex mutex_;
    SessionSequence after_ = 0;
    std::vector<std::pair<TaskId, MemoryAgentHandle>> active_;
};

} // namespace mira
