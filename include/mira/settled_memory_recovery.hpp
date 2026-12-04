#pragma once

#include <mira/interaction_coordinator.hpp>

#include <chrono>
#include <functional>
#include <memory>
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
    // ready futures. The control context bounds live settlement projection,
    // discovery, and new admissions.
    // A busy coordinator returns retryable Unavailable before advancing state.
    [[nodiscard]] Result<SettledMemoryRecoveryReport> advance(const PrincipalContext &,
                                                              const OperationContext &);

  private:
    // The recovery pass holds the coordinator's submission lock.
    [[nodiscard]] Result<void> release_binding(TaskId, std::optional<OperationId>);

    InteractionCoordinator &coordinator_;
    const TenantId tenant_;
    const UserId user_;
    const GrantVersion identity_version_;
    const std::size_t batch_limit_;
    std::mutex mutex_;
    std::size_t live_offset_ = 0;
    SessionSequence after_ = 0;
    std::vector<std::pair<TaskId, MemoryAgentHandle>> active_;
};

struct SettledMemoryRecoveryPollerOptions final {
    std::chrono::milliseconds interval{1000};
    std::chrono::milliseconds scan_timeout{5000};
    std::size_t batch_limit = 8;
};

struct SettledMemoryRecoveryPollerStatus final {
    bool running = false;
    std::size_t scans = 0;
    std::size_t skipped_overlaps = 0;
    std::size_t authorization_unavailable = 0;
    std::size_t submitted = 0;
    std::size_t in_flight = 0;
    std::size_t completed_batches = 0;
    std::size_t failures = 0;
    std::uint64_t executor_failures = 0;
    std::optional<Error> last_error;
};

// Supply current host credentials for the bound identity. An empty value
// leaves this tick paused. Both callbacks must finish in bounded time and
// must not wait for a peer on the Executor pool.
using SettledMemoryPrincipalProvider =
    std::function<Result<std::optional<PrincipalContext>>(const OperationContext &)>;
using SettledMemoryRecoveryObserver = std::function<void(const SettledMemoryRecoveryReport &)>;

class SettledMemoryRecoveryPoller final {
  public:
    [[nodiscard]] static Result<std::unique_ptr<SettledMemoryRecoveryPoller>>
    start(kairo::Executor &, InteractionCoordinator &, const PrincipalContext &owner,
          SettledMemoryPrincipalProvider, SettledMemoryRecoveryObserver = {},
          SettledMemoryRecoveryPollerOptions = {});

    ~SettledMemoryRecoveryPoller();
    SettledMemoryRecoveryPoller(const SettledMemoryRecoveryPoller &) = delete;
    SettledMemoryRecoveryPoller &operator=(const SettledMemoryRecoveryPoller &) = delete;

    [[nodiscard]] SettledMemoryRecoveryPollerStatus status() const;
    // Drain callbacks from the external owner before closing dependencies.
    // On timeout, keep the dependencies alive and retry close.
    [[nodiscard]] Result<void> close(std::chrono::milliseconds timeout = std::chrono::seconds{5});

  private:
    struct State;
    explicit SettledMemoryRecoveryPoller(std::shared_ptr<State>);
    std::shared_ptr<State> state_;
};

} // namespace mira
