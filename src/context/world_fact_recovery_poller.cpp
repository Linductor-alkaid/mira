#include "../support/verified_fact_directory.hpp"

#include <mira/detail/periodic_recovery_timer.hpp>
#include <mira/world_fact_recovery_poller.hpp>

#include <mutex>
#include <utility>

namespace mira {
namespace {
using memory_recording_detail::PeriodicRecoveryTimer;
constexpr std::string_view kRecoveryDomain = "mira.world_fact.recovery";

Error recovery_error(ErrorCode code, const char *message) {
    Error error;
    error.code = code;
    error.domain = kRecoveryDomain;
    error.safe_message = message;
    return error;
}
} // namespace

struct WorldFactRecoveryPoller::State final {
    State(IMemory &destination, IEventStore &source, std::optional<SessionId> source_session,
          WorldFactRecordingBinding mapping, WorldFactSessionAuthorizer authorizer,
          WorldFactRecordingLeaseAcquirer lease, WorldFactRecoveryObserver report,
          WorldFactRecoveryPollerOptions options)
        : memory(destination), events(source), session(source_session), binding(std::move(mapping)),
          authorize_session(std::move(authorizer)), acquire(std::move(lease)),
          observer(std::move(report)), page_limit(options.page_limit),
          directory_limit(options.directory_limit),
          directory(session ? SessionId{}
                            : verified_fact_detail::source_directory(binding.verified_scope,
                                                                     binding.verified_key)) {}

    Result<WorldFactRecordingPage> advance(const WorldFactRecordingBinding &mapping,
                                           const OperationContext &operation) const {
        const auto authorized = authorize_session(operation);
        if (!authorized)
            return authorized.error();
        return advance_verified_world_session_facts(memory, events, mapping, operation, acquire,
                                                    {.limit = page_limit});
    }

    void publish(const Result<WorldFactRecordingPage> &page) {
        if (!page) {
            const std::lock_guard lock(mutex);
            ++failures;
            last_error = page.error();
        }
        if (observer)
            observer(page);
    }

    Result<void> discover(const OperationContext &operation) {
        using namespace verified_fact_detail;
        EventSliceQuery query;
        query.session_id = directory;
        query.after_sequence = after;
        query.limit = directory_limit;
        query.scan_limit = directory_limit;
        query.byte_limit = directory_limit * 128;
        const auto read = events.read_slice(query);
        if (!read)
            return read.error();
        const auto &page = read.value();
        if (!memory_recording_detail::valid_source_page(query, page))
            return recovery_error(ErrorCode::DataLoss, "world source directory page is invalid");

        for (const auto &event : page.events) {
            if (operation.cancelled_or_expired(Timestamp::now()))
                return {};
            const auto source = SessionId::parse(event.payload.data);
            if (!source || source->is_nil() || event.runtime_id.is_nil() || event.task_id ||
                event.task_sequence || event.session_id != directory ||
                event.session_sequence <= after || event.session_sequence > page.scanned_through ||
                event.payload.type != kSourceDirectory ||
                event.payload.classification != EventClass::Critical ||
                event.event_id != source_directory_entry(directory, event.runtime_id, *source))
                return recovery_error(ErrorCode::DataLoss,
                                      "world source directory entry is invalid");
            after = event.session_sequence;
            if (!binding.runtime.is_nil() && binding.runtime != event.runtime_id)
                continue;
            auto mapping = binding;
            mapping.runtime = event.runtime_id;
            auto source_operation = operation;
            source_operation.session = *source;
            source_operation.operation = OperationId::generate();
            publish(advance(mapping, source_operation));
        }
        after = page.has_more ? page.scanned_through : 0;
        return {};
    }

    void tick(OperationContext operation) {
        if (session) {
            operation.session = *session;
            publish(advance(binding, operation));
            return;
        }
        if (const auto discovered = discover(operation); !discovered)
            publish(discovered.error());
    }

    IMemory &memory;
    IEventStore &events;
    const std::optional<SessionId> session;
    const WorldFactRecordingBinding binding;
    const WorldFactSessionAuthorizer authorize_session;
    const WorldFactRecordingLeaseAcquirer acquire;
    const WorldFactRecoveryObserver observer;
    const std::size_t page_limit;
    const std::size_t directory_limit;
    const SessionId directory;
    // The recovery timer serializes directory visits.
    SessionSequence after = 0;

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
    return start_impl(executor, memory, events, session, std::move(binding),
                      std::move(authorize_session), std::move(acquire), std::move(observer),
                      options);
}

Result<std::unique_ptr<WorldFactRecoveryPoller>> WorldFactRecoveryPoller::start_discovering(
    kairo::Executor &executor, IMemory &memory, IEventStore &events,
    WorldFactRecordingBinding binding, WorldFactSessionAuthorizer authorize_session,
    WorldFactRecordingLeaseAcquirer acquire, WorldFactRecoveryObserver observer,
    WorldFactRecoveryPollerOptions options) {
    return start_impl(executor, memory, events, std::nullopt, std::move(binding),
                      std::move(authorize_session), std::move(acquire), std::move(observer),
                      options);
}

Result<std::unique_ptr<WorldFactRecoveryPoller>> WorldFactRecoveryPoller::start_impl(
    kairo::Executor &executor, IMemory &memory, IEventStore &events,
    std::optional<SessionId> session, WorldFactRecordingBinding binding,
    WorldFactSessionAuthorizer authorize_session, WorldFactRecordingLeaseAcquirer acquire,
    WorldFactRecoveryObserver observer, WorldFactRecoveryPollerOptions options) {
    if ((session && (session->is_nil() || binding.runtime.is_nil())) ||
        binding.verified_key.empty() || !authorize_session || !acquire || options.page_limit == 0 ||
        options.page_limit > 32 || options.directory_limit == 0 || options.directory_limit > 32)
        return recovery_error(ErrorCode::InvalidArgument,
                              "invalid world fact recovery configuration");
    auto state = std::make_shared<State>(memory, events, session, std::move(binding),
                                         std::move(authorize_session), std::move(acquire),
                                         std::move(observer), options);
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
