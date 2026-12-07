#include <mira/detail/periodic_recovery_timer.hpp>
#include <mira/world_fact_recovery_poller.hpp>

#include <mutex>
#include <utility>

namespace mira {
namespace {
using memory_recording_detail::PeriodicRecoveryTimer;
constexpr std::string_view kRecoveryDomain = "mira.world_fact.recovery";

Error invalid_configuration() {
    Error error;
    error.code = ErrorCode::InvalidArgument;
    error.domain = kRecoveryDomain;
    error.safe_message = "invalid world fact recovery configuration";
    return error;
}
} // namespace

struct WorldFactRecoveryPoller::State final {
    State(IMemory &destination, IEventStore &source, SessionId source_session,
          WorldFactRecordingBinding mapping, WorldFactSessionAuthorizer authorizer,
          WorldFactRecordingLeaseAcquirer lease, WorldFactRecoveryObserver report,
          std::size_t limit)
        : memory(destination), events(source), session(source_session), binding(std::move(mapping)),
          authorize_session(std::move(authorizer)), acquire(std::move(lease)),
          observer(std::move(report)), page_limit(limit) {}

    Result<WorldFactRecordingPage> advance(const OperationContext &operation) const {
        const auto authorized = authorize_session(operation);
        if (!authorized)
            return authorized.error();
        return advance_verified_world_session_facts(memory, events, binding, operation, acquire,
                                                    {.limit = page_limit});
    }

    void tick(OperationContext operation) {
        operation.session = session;
        const auto page = advance(operation);
        if (!page) {
            const std::lock_guard lock(mutex);
            ++failures;
            last_error = page.error();
        }
        if (observer)
            observer(page);
    }

    IMemory &memory;
    IEventStore &events;
    const SessionId session;
    const WorldFactRecordingBinding binding;
    const WorldFactSessionAuthorizer authorize_session;
    const WorldFactRecordingLeaseAcquirer acquire;
    const WorldFactRecoveryObserver observer;
    const std::size_t page_limit;

    std::mutex mutex;
    std::size_t failures = 0;
    std::optional<Error> last_error;
    std::unique_ptr<PeriodicRecoveryTimer> timer;
};

WorldFactRecoveryPoller::WorldFactRecoveryPoller(std::shared_ptr<State> state)
    : state_(std::move(state)) {}

WorldFactRecoveryPoller::~WorldFactRecoveryPoller() { state_->timer.reset(); }

Result<std::unique_ptr<WorldFactRecoveryPoller>> WorldFactRecoveryPoller::start(
    kairo::Executor &executor, IMemory &memory, IEventStore &events, SessionId session,
    WorldFactRecordingBinding binding, WorldFactSessionAuthorizer authorize_session,
    WorldFactRecordingLeaseAcquirer acquire, WorldFactRecoveryObserver observer,
    WorldFactRecoveryPollerOptions options) {
    if (session.is_nil() || binding.runtime.is_nil() || binding.verified_key.empty() ||
        !authorize_session || !acquire || options.page_limit == 0 || options.page_limit > 32)
        return invalid_configuration();
    auto state = std::make_shared<State>(memory, events, session, std::move(binding),
                                         std::move(authorize_session), std::move(acquire),
                                         std::move(observer), options.page_limit);
    auto poller = std::unique_ptr<WorldFactRecoveryPoller>(new WorldFactRecoveryPoller(state));
    auto timer = PeriodicRecoveryTimer::start(
        executor, options.interval, options.scan_timeout, kRecoveryDomain,
        [weak = std::weak_ptr<State>{state}](const OperationContext &operation) {
            if (const auto owner = weak.lock())
                owner->tick(operation);
        });
    if (!timer)
        return timer.error();
    state->timer = std::move(timer).value();
    return poller;
}

WorldFactRecoveryPollerStatus WorldFactRecoveryPoller::status() const {
    const auto cadence = state_->timer->status();
    const std::lock_guard lock(state_->mutex);
    return {cadence.running,
            cadence.scans,
            cadence.skipped_overlaps,
            cadence.executor_failures,
            state_->failures + cadence.callback_failures,
            cadence.last_error ? cadence.last_error : state_->last_error};
}

Result<void> WorldFactRecoveryPoller::close(std::chrono::milliseconds timeout) {
    return state_->timer->close(timeout);
}

} // namespace mira
