#include "service_storage.hpp"

#include <atomic>
#include <shared_mutex>

#include <mira/context_memory_supervisor.hpp>
#include <mira/detail/periodic_recovery_timer.hpp>

#include <future>
#include <optional>

namespace mira {
namespace {
Error stopped() { return service_error(ErrorCode::InvalidState, "service is closing or closed"); }
} // namespace

class ManagedConversation::Service final : public ManagedConversation {
  public:
    Service(ServiceConfig config, ServiceStorage storage)
        : config_(std::move(config)), storage_(std::move(storage)),
          memory_supervisor_(std::make_unique<ContextMemorySupervisor>(
              config_.executor, SupervisorConfig{}, storage_.events.get(), storage_.runtime_id,
              agent_role_session(storage_.runtime_id))),
          runtime_(std::make_unique<MiraRuntime>(config_.executor, storage_.runtime_id)) {}

    Result<void> start() {
        auto agents = ServiceAgents::assemble(config_, storage_);
        if (!agents)
            return agents.error();
        if (auto initialized = runtime_->initialize(config_.environment, std::chrono::seconds(5),
                                                    storage_.principal);
            !initialized)
            return initialized.error();
        if (auto configured = std::move(agents).value().configure(*runtime_); !configured)
            return configured.error();

        if (config_.memory_retention_scan_interval.count() > 0) {
            auto timer = memory_recording_detail::PeriodicRecoveryTimer::start(
                config_.executor, config_.memory_retention_scan_interval, std::chrono::seconds(30),
                "mira.service.memory_retention", [this](const OperationContext &operation) {
                    settle_retention_sweep();
                    if (retention_sweep_ || operation.cancelled_or_expired(Timestamp::now()))
                        return;
                    // Reserve part of this tick for the global pass even when the
                    // receipt log cannot be fully scanned in a single interval.
                    auto intake = operation;
                    intake.deadline = operation.started_at.monotonic + std::chrono::seconds(15);
                    auto forgotten = storage_.expire_unselected_inputs(
                        config_.unrecorded_input_retention, intake, &retention_after_);
                    if (!forgotten && forgotten.error().code != ErrorCode::Cancelled)
                        append_retention_diagnostic("input_expiry", forgotten.error());
                    if (operation.cancelled_or_expired(Timestamp::now()))
                        return;
                    MemorySweepOptions options;
                    options.deadline = std::chrono::duration_cast<std::chrono::milliseconds>(
                        *operation.deadline - std::chrono::steady_clock::now());
                    if (options.deadline.count() <= 0)
                        return;
                    retention_sweep_ = memory_supervisor_->schedule_global_retention_sweep(
                        *storage_.memory, options);
                });
            if (!timer)
                return timer.error();
            retention_timer_ = std::move(timer).value();
        }
        return {};
    }

    IntakeReceipt receive(const InboundMessage &message, const HostWait &wait) override {
        auto lock = enter(wait);
        if (!lock)
            return {message.input, IntakeState::Rejected, {}, lock.error()};
        auto result = storage_.receive(config_, *runtime_, message, wait);
        lock.value().unlock();
        if (result.state == IntakeState::Accepted && config_.changed) {
            try {
                config_.changed();
            } catch (...) { /* Only a hint; the receipt is authoritative. */
            }
        }
        return result;
    }
    Result<IntakeReceipt> inspect(const InputReference &input,
                                  const HostWait &wait) const override {
        auto lock = enter(wait);
        if (!lock)
            return lock.error();
        return storage_.inspect(config_, input, wait);
    }
    Result<std::vector<WorkView>> progress(const HostRoute &route, Id128 acceptance,
                                           const HostWait &wait) const override {
        auto lock = enter(wait);
        if (!lock)
            return lock.error();
        return storage_.progress(config_, route, acceptance, wait);
    }
    Result<HistoryPage> history(const HostRoute &route, std::string_view cursor,
                                const HostWait &wait) const override {
        auto lock = enter(wait);
        if (!lock)
            return lock.error();
        return storage_.history(config_, route, cursor, wait);
    }
    Result<WorkflowId> define_workflow(const HostRoute &, const JsonValue &,
                                       const HostWait &) override {
        return service_error(ErrorCode::UnsupportedCapability,
                             "workflow definition is not available");
    }
    Result<CloseReport> close(const HostWait &wait) override {
        // Don't let later readers starve the owner while earlier calls finish.
        stopping_ = true;
        const CloseReport draining{CloseState::Draining, 0, {}};
        auto deadline = wait.deadline;
        try {
            if (wait.stop_requested && wait.stop_requested())
                deadline = std::chrono::steady_clock::now();
        } catch (...) {
            return service_error(ErrorCode::Unavailable, "close wait callback failed");
        }
        std::unique_lock lock(lifetime_, std::defer_lock);
        if (!lock.try_lock_until(deadline))
            return draining;
        if (final_)
            return *final_;
        if (retention_timer_) {
            const auto remaining = std::max(std::chrono::milliseconds::zero(),
                                            std::chrono::duration_cast<std::chrono::milliseconds>(
                                                deadline - std::chrono::steady_clock::now()));
            if (auto closed = retention_timer_->close(remaining); !closed) {
                if (closed.error().code == ErrorCode::DeadlineExceeded)
                    return draining;
                return closed.error();
            }
            retention_timer_.reset();
        }
        if (memory_supervisor_) {
            // Keep the future and borrowed stores alive across a short close.
            if (!memory_supervisor_->begin_shutdown(deadline).critical_drain_complete)
                return draining;
            settle_retention_sweep();
            memory_supervisor_.reset();
        }
        if (runtime_) {
            auto report = runtime_->finish_shutdown(deadline);
            if (!report.clean) {
                if (report.draining)
                    return draining;
                return service_error(ErrorCode::Internal, report.diagnostic);
            }
            runtime_.reset();
        }
        auto pending = storage_.pending_work();
        if (!pending)
            return pending.error();
        if (auto saved =
                remember_publications(*storage_.events, *storage_.artifacts, *storage_.memory,
                                      pending.value().unrecorded_publications);
            !saved)
            return saved.error();
        CloseReport report{CloseState::Closed, pending.value().inputs.size(), {}};
        for (const auto &[operation, publication] : pending.value().publications)
            report.pending_effects.push_back(operation);
        if (!report.pending_effects.empty())
            report.state = CloseState::ClosedWithPendingEffects;
        if (auto closed = storage_.close(); !closed)
            return closed.error();
        final_ = report;
        return report;
    }

  private:
    void settle_retention_sweep() noexcept {
        if (!retention_sweep_ || !retention_sweep_->valid()) {
            retention_sweep_.reset();
            return;
        }
        if (retention_sweep_->wait_for(std::chrono::milliseconds::zero()) !=
            std::future_status::ready)
            return;
        try {
            auto result = retention_sweep_->get();
            retention_sweep_.reset();
            if (!result && result.error().code != ErrorCode::Cancelled)
                append_retention_diagnostic("memory_sweep", result.error());
        } catch (...) {
            retention_sweep_.reset();
            append_retention_diagnostic(
                "memory_sweep", service_error(ErrorCode::Internal,
                                               "memory sweep future raised an exception"));
        }
    }

    void append_retention_diagnostic(std::string_view operation, const Error &error) noexcept {
        try {
            JsonValue detail(JsonValue::Object{{"operation", std::string(operation)},
                                               {"code", static_cast<std::int64_t>(error.code)},
                                               {"message", error.safe_message}});
            (void)storage_.events->append(
                {EventId::generate(), storage_.runtime_id, agent_role_session(storage_.runtime_id),
                 std::nullopt,
                 {"MiraMemoryRetentionSweepFailed", to_json_string(detail),
                  EventClass::Diagnostic}});
        } catch (...) {
        }
    }

    Result<std::shared_lock<std::shared_timed_mutex>> enter(const HostWait &wait) const {
        if (stopping_)
            return stopped();
        std::shared_lock lock(lifetime_, std::defer_lock);
        if (!lock.try_lock_until(wait.deadline))
            return service_error(ErrorCode::DeadlineExceeded, "service wait expired");
        if (stopping_)
            return stopped();
        return lock;
    }
    std::atomic<bool> stopping_{};
    mutable std::shared_timed_mutex lifetime_;
    std::optional<CloseReport> final_;
    ServiceConfig config_;
    ServiceStorage storage_;
    // The service reuses the existing Context/Memory supervisor for global
    // retention. It must be shut down before storage, because its operations
    // borrow the memory and event stores.
    std::unique_ptr<ContextMemorySupervisor> memory_supervisor_;
    std::optional<std::future<Result<MemoryCompactionResult>>> retention_sweep_;
    SessionSequence retention_after_ = 0;
    // Last member: even a failed start drains before the stores it borrows go away.
    std::unique_ptr<MiraRuntime> runtime_;
    std::unique_ptr<memory_recording_detail::PeriodicRecoveryTimer> retention_timer_;
};

Result<std::unique_ptr<ManagedConversation>> ManagedConversation::open(ServiceConfig config) {
    if (!config.environment || !config.channel.authorized || config.routes.empty())
        return service_error(ErrorCode::InvalidArgument,
                             "service requires an environment and authenticated routes");
    for (const auto &route : config.routes)
        if (route.source.empty() || route.channel.empty() || route.destination.empty())
            return service_error(ErrorCode::InvalidArgument, "incomplete service route");
    auto storage = ServiceStorage::open(config);
    if (!storage)
        return storage.error();
    auto service = std::make_unique<Service>(std::move(config), std::move(storage).value());
    if (auto started = service->start(); !started)
        return started.error();
    return std::unique_ptr<ManagedConversation>(std::move(service));
}
} // namespace mira
