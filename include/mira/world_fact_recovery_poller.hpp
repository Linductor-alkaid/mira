#pragma once

#include <mira/world_fact_recording.hpp>

#include <chrono>

namespace kairo {
class Executor;
}

namespace mira {

struct WorldFactRecoveryPollerOptions final {
    std::chrono::milliseconds interval{1000};
    std::chrono::milliseconds scan_timeout{5000};
    std::size_t page_limit = 8;
    std::size_t directory_limit = 4; // Entries visited per tick in discovery mode.
};

struct WorldFactRecoveryPollerStatus final {
    bool running = false;
    std::size_t scans = 0;
    std::size_t skipped_overlaps = 0;
    std::uint64_t executor_failures = 0;
    std::size_t failures = 0;
    std::optional<Error> last_error{};
};

// Receives the session operation before any source is read. The per-event
// lease still authorizes the original task and destination at write time.
using WorldFactSessionAuthorizer = std::function<Result<void>(const OperationContext &)>;
using WorldFactRecoveryObserver = std::function<void(const Result<WorldFactRecordingPage> &)>;

class WorldFactRecoveryPoller final {
  public:
    // One host owner per source store, session and fact mapping. Callbacks run
    // on the recovery tick and must cooperate with its cancellation and deadline.
    [[nodiscard]] static Result<std::unique_ptr<WorldFactRecoveryPoller>>
    start(kairo::Executor &executor, IMemory &memory, IEventStore &events, SessionId session,
          WorldFactRecordingBinding binding, WorldFactSessionAuthorizer authorize_session,
          WorldFactRecordingLeaseAcquirer acquire, WorldFactRecoveryObserver observer = {},
          WorldFactRecoveryPollerOptions options = {});

    // Discover source sessions for the mapping in the trusted event store.
    // A non-nil binding.runtime filters the directory to that Runtime.
    [[nodiscard]] static Result<std::unique_ptr<WorldFactRecoveryPoller>> start_discovering(
        kairo::Executor &executor, IMemory &memory, IEventStore &events,
        WorldFactRecordingBinding binding, WorldFactSessionAuthorizer authorize_session,
        WorldFactRecordingLeaseAcquirer acquire, WorldFactRecoveryObserver observer = {},
        WorldFactRecoveryPollerOptions options = {});

    ~WorldFactRecoveryPoller();
    WorldFactRecoveryPoller(const WorldFactRecoveryPoller &) = delete;
    WorldFactRecoveryPoller &operator=(const WorldFactRecoveryPoller &) = delete;

    [[nodiscard]] WorldFactRecoveryPollerStatus status() const;
    // The external owner needs to drain successfully before retiring dependencies.
    [[nodiscard]] Result<void> close(std::chrono::milliseconds timeout = std::chrono::seconds{5});

  private:
    [[nodiscard]] static Result<std::unique_ptr<WorldFactRecoveryPoller>>
    start_impl(kairo::Executor &, IMemory &, IEventStore &, std::optional<SessionId>,
               WorldFactRecordingBinding, WorldFactSessionAuthorizer,
               WorldFactRecordingLeaseAcquirer, WorldFactRecoveryObserver,
               WorldFactRecoveryPollerOptions);
    struct State;
    explicit WorldFactRecoveryPoller(std::shared_ptr<State> state);
    std::shared_ptr<State> state_;
};

} // namespace mira
