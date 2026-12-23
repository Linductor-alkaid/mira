#include "host_work.hpp"
#include <mira/managed_conversation.hpp>
#include <mira/model_schema.hpp>
#include <mira/tool_catalog.hpp>

#include <algorithm>
#include <mutex>

namespace mira {
namespace {
using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;
Error failure(ErrorCode code, const char *message) {
    Error result;
    result.code = code;
    result.domain = "mira.service";
    result.safe_message = message;
    return result;
}
Error unavailable() {
    return failure(ErrorCode::UnsupportedCapability, "restricted service: capability disabled");
}
std::optional<Error> interrupted(const HostWait &wait) {
    if (Clock::now() >= wait.deadline)
        return failure(ErrorCode::DeadlineExceeded, "wait expired");
    try {
        if (wait.stop_requested && wait.stop_requested())
            return failure(ErrorCode::Cancelled, "wait stopped");
    } catch (...) {
        return failure(ErrorCode::Internal, "wait callback failed");
    }
    if (Clock::now() >= wait.deadline)
        return failure(ErrorCode::DeadlineExceeded, "wait expired");
    return {};
}
bool valid_field(const std::string &value) {
    return !value.empty() && value.size() <= 256 && value.find('\0') == std::string::npos &&
           parse_json(to_json_string(value)).has_value();
}
bool valid_route(const HostRoute &route) {
    return valid_field(route.source) && valid_field(route.channel) &&
           valid_field(route.destination);
}
bool valid_reference(const InputReference &input) {
    return valid_field(input.input_id) && valid_route(input.route);
}
JsonValue reference(const InputReference &input) {
    return JsonValue::Object{{"source", input.route.source},
                             {"channel", input.route.channel},
                             {"destination", input.route.destination},
                             {"input_id", input.input_id}};
}
} // namespace

class ManagedConversation::Service final : public ManagedConversation {
  public:
    Service(ServiceConfig config, std::unique_ptr<SqliteIntake> intake,
            std::shared_ptr<host::WorkSignal> signal)
        : config_(std::move(config)), intake_(std::move(intake)), signal_(std::move(signal)) {}
    bool start() {
        worker_ = host::start_work(config_, *intake_, signal_);
        return worker_.started();
    }
    ~Service() override {
        // Destruction by the external owner also covers an abandoned close wait.
        if (worker_.started() && !joined_) {
            intake_->stop_handoffs();
            worker_.stop();
        }
    }

    IntakeReceipt receive(const InboundMessage &message, const HostWait &wait) override {
        const auto &input = message.input;
        auto result = check(input, &message, wait);
        if (result)
            return {input, IntakeState::Accepted, result.value(), {}};
        const auto state = result.error().code == ErrorCode::ExecutionUncertain
                               ? IntakeState::WriteUncertain
                               : IntakeState::Rejected;
        return {input, state, {}, result.error()};
    }
    Result<IntakeReceipt> inspect(const InputReference &input,
                                  const HostWait &wait) const override {
        auto result = check(input, nullptr, wait);
        if (!result)
            return result.error();
        return IntakeReceipt{input, IntakeState::Accepted, result.value(), {}};
    }
    Result<std::vector<WorkView>> progress(const HostRoute &route, Id128 acceptance,
                                           const HostWait &wait) const override {
        {
            std::lock_guard lock(mutex_);
            if (closing_)
                return failure(ErrorCode::InvalidState, "service closed");
            ++active_;
        }
        Call call{*this};
        if (auto error = interrupted(wait))
            return *error;
        if (!valid_route(route) || acceptance.is_nil())
            return failure(ErrorCode::InvalidArgument, "invalid work lookup");
        if (!host::permitted(config_, route, HostAccess::Inspect))
            return failure(ErrorCode::PermissionDenied, "route not authorized");
        {
            std::lock_guard lock(signal_->mutex);
            if (signal_->failure)
                return *signal_->failure;
        }
        auto queued = [&]() -> Result<std::future<Result<IntakeWork>>> {
            std::lock_guard lock(mutex_);
            if (closing_)
                return failure(ErrorCode::InvalidState, "service closed");
            return intake_->progress(acceptance);
        }();
        if (!queued)
            return queued.error();
        auto found = await(queued.value(), wait, false);
        if (!found)
            return found.error();
        auto input = host::unpack(found.value());
        if (!input)
            return input.error();
        if (route != input.value().route)
            return failure(ErrorCode::NotFound, "work not found");
        const auto &row = found.value();
        WorkView view{row.work, 1, row.state, {}, row.held};
        if (row.delivery) {
            if (row.state == TaskState::Completed)
                view.reply_memory =
                    row.reply_pending ? ReplyMemoryState::Pending : ReplyMemoryState::Recorded;
            view.reply_memory_error = row.reply_memory_error;
            view.delivery = row.state == TaskState::Completed    ? DeliveryState::Delivered
                            : row.state == TaskState::Failed     ? DeliveryState::NotSent
                            : row.state == TaskState::Recovering ? DeliveryState::Uncertain
                                                                 : DeliveryState::Unknown;
        }
        return std::vector<WorkView>{view};
    }
    Result<HistoryPage> history(const HostRoute &, std::string_view,
                                const HostWait &) const override {
        return unavailable();
    }
    ControlReceipt control(const HostRoute &, const HostControl &request,
                           const HostWait &) override {
        return {request.request, ControlState::Rejected, unavailable()};
    }
    Result<ControlReceipt> inspect_control(const HostRoute &, OperationId,
                                           const HostWait &) const override {
        return unavailable();
    }
    Result<WorkflowId> define_workflow(const HostRoute &, const JsonValue &,
                                       const HostWait &) override {
        return unavailable();
    }
    Result<CloseReport> close(const HostWait &wait) override {
        std::unique_lock lock(mutex_);
        if (!closing_) {
            intake_->stop_handoffs();
            closing_ = true;
            worker_.request_stop();
        }
        // A callback may itself request closure. Never wait for its own return.
        if (active_)
            return CloseReport{CloseState::Draining, active_, {}};
        while (intake_) {
            lock.unlock();
            auto stopped = interrupted(wait);
            lock.lock();
            if (!intake_)
                break;
            if (stopped)
                return CloseReport{CloseState::Draining, active_, {}};
            const auto until = std::min(wait.deadline, Clock::now() + 5ms);
            if (!joined_) {
                std::unique_lock work_lock(signal_->mutex);
                if (signal_->worker == std::this_thread::get_id() && !signal_->done)
                    return CloseReport{CloseState::Draining, 1, {}};
                if (!signal_->cv.wait_until(work_lock, until, [this] { return signal_->done; }))
                    continue;
                work_lock.unlock();
                worker_.stop();
                joined_ = true;
            }
            const auto drained = intake_->close_until(until);
            if (!drained) {
                if (drained.error().code == ErrorCode::DeadlineExceeded)
                    continue;
                return drained.error();
            }
            report_.pending_work = drained.value();
            report_.pending_effects = intake_->unresolved();
            report_.state = report_.pending_effects.empty() ? CloseState::Closed
                                                            : CloseState::ClosedWithPendingEffects;
            intake_.reset();
        }
        return report_;
    }

  private:
    // Pin the adapter and store until a caller exits. No caller-supplied code runs
    // with the lifecycle lock held or on the SQLite worker.
    struct Call {
        const Service &owner;
        ~Call() {
            std::lock_guard lock(owner.mutex_);
            --owner.active_;
        }
    };
    Result<Id128> check(const InputReference &input, const InboundMessage *message,
                        const HostWait &wait) const {
        {
            std::lock_guard lock(mutex_);
            if (closing_)
                return failure(ErrorCode::InvalidState, "intake closed");
            ++active_;
        }
        Call call{*this};
        if (auto error = interrupted(wait))
            return *error;
        if (!valid_reference(input))
            return failure(ErrorCode::InvalidArgument, "invalid input identity");
        const auto &route = input.route;
        if (!host::permitted(config_, route, message ? HostAccess::Receive : HostAccess::Inspect))
            return failure(ErrorCode::PermissionDenied, "route not authorized");
        std::optional<std::string> original;
        if (message) {
            if (message->text.empty() || message->text.size() > 64 * 1024 ||
                (message->refers_to && !valid_reference(*message->refers_to)))
                return failure(ErrorCode::InvalidArgument, "invalid input body or reference");
            original = to_json_string(JsonValue::Object{
                {"input", reference(input)},
                {"text", message->text},
                {"refers_to", message->refers_to ? reference(*message->refers_to) : JsonValue{}}});
            if (!parse_json(*original))
                return failure(ErrorCode::InvalidArgument, "invalid input encoding");
        }
        const auto key =
            canonical_json_digest(JsonValue::Array{config_.agent_id.to_string(), route.source,
                                                   route.channel, input.input_id})
                .to_string();
        const auto destination = digest_string(route.destination).to_string();
        const auto scope =
            canonical_json_digest(JsonValue::Array{route.source, route.channel}).to_string();
        if (auto error = interrupted(wait))
            return *error;
        auto queued = [&]() -> Result<std::future<Result<Id128>>> {
            std::lock_guard lock(mutex_);
            if (closing_)
                return failure(ErrorCode::InvalidState, "intake closed");
            return intake_->submit(key, destination, scope, std::move(original));
        }();
        if (!queued)
            return queued.error();
        return await(queued.value(), wait, message != nullptr);
    }
    template <typename T>
    static Result<T> await(std::future<Result<T>> &result, const HostWait &wait, bool writing) {
        // Once admitted to the writer, a lost wait is not evidence of rollback.
        // A later inspect queues behind this operation on the very same writer.
        for (;;) {
            if (auto error = interrupted(wait)) {
                if (!writing)
                    return *error;
                return failure(ErrorCode::ExecutionUncertain,
                               "intake wait ended; inspect original input");
            }
            if (result.wait_until(std::min(wait.deadline, Clock::now() + 5ms)) ==
                std::future_status::ready) {
                try {
                    return result.get();
                } catch (...) {
                    return failure(ErrorCode::ExecutionUncertain, "intake result unavailable");
                }
            }
        }
    }
    ServiceConfig config_;
    std::unique_ptr<SqliteIntake> intake_;
    mutable std::mutex mutex_;
    mutable std::size_t active_ = 0;
    std::shared_ptr<host::WorkSignal> signal_;
    kairo::WorkerHandle worker_;
    CloseReport report_;
    bool joined_ = false;
    bool closing_ = false;
};

Result<std::unique_ptr<ManagedConversation>> ManagedConversation::open(ServiceConfig config) {
    std::error_code ec;
    if (config.agent_id.is_nil() || config.data_directory.empty() ||
        !std::filesystem::is_directory(config.data_directory, ec) || config.routes.empty() ||
        !std::all_of(config.routes.begin(), config.routes.end(), valid_route) ||
        !config.channel.authorized || !config.environment || !config.create_model ||
        !config.memory_bytes || !config.pending_inputs ||
        (config.commit_file && !config.snapshot_file))
        return failure(ErrorCode::InvalidArgument, "invalid persistent service configuration");
    // No recovery or worker may start with a partially accepted deployment.
    if (!config.tools.empty()) {
        ExternalToolNames names;
        for (const auto &tool : config.tools)
            if (!names.insert(tool.name))
                return failure(ErrorCode::AlreadyExists, "host tool name collision");
        for (const auto &tool : config.tools) {
            if (!tool.prepare_delivery)
                return unavailable();
            if (tool.name.empty() || tool.description.empty() || !tool.parameters.valid() ||
                !gate_schema_subset(tool.parameters))
                return failure(ErrorCode::InvalidArgument, "invalid host tool definition");
        }
        if (!config.channel.send || !config.channel.lookup)
            return failure(ErrorCode::InvalidArgument, "missing delivery adapter");
    }
    auto signal = std::make_shared<host::WorkSignal>();
    auto intake = SqliteIntake::open(config.executor, config.data_directory / "intake.db",
                                     config.agent_id, config.memory_bytes, config.pending_inputs,
                                     [signal] { signal->notify(); });
    if (!intake)
        return intake.error();
    auto service =
        std::make_unique<Service>(std::move(config), std::move(intake.value()), std::move(signal));
    if (!service->start())
        return failure(ErrorCode::Unavailable, "conversation worker rejected");
    return std::unique_ptr<ManagedConversation>(std::move(service));
}
} // namespace mira
