#include "service_storage.hpp"

#include <atomic>
#include <shared_mutex>

namespace mira {
namespace {
Error stopped() { return service_error(ErrorCode::InvalidState, "service is closing or closed"); }
} // namespace

class ManagedConversation::Service final : public ManagedConversation {
  public:
    Service(ServiceConfig config, ServiceStorage storage)
        : config_(std::move(config)), storage_(std::move(storage)),
          runtime_(std::make_unique<MiraRuntime>(config_.executor, storage_.runtime_id)) {}

    Result<void> start() {
        auto agents = ServiceAgents::assemble(config_, storage_);
        if (!agents)
            return agents.error();
        if (auto initialized = runtime_->initialize(config_.environment, std::chrono::seconds(5),
                                                    storage_.principal);
            !initialized)
            return initialized.error();
        return std::move(agents).value().configure(*runtime_);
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
        std::unique_lock lock(lifetime_, std::defer_lock);
        if (!lock.try_lock_until(wait.deadline))
            return draining;
        if (final_)
            return *final_;
        if (runtime_) {
            auto deadline = wait.deadline;
            try {
                if (wait.stop_requested && wait.stop_requested())
                    deadline = std::chrono::steady_clock::now();
            } catch (...) {
                return service_error(ErrorCode::Unavailable, "close wait callback failed");
            }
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
    // Last member: even a failed start drains before the stores it borrows go away.
    std::unique_ptr<MiraRuntime> runtime_;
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
