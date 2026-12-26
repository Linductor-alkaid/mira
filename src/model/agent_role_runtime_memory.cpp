#include <mira/agent_role_runtime.hpp>

#include <algorithm>
#include <chrono>
#include <mutex>
#include <vector>

namespace mira {
namespace {

Error memory_role_error(ErrorCode code, std::string message) {
    Error error;
    error.code = code;
    error.domain = "mira.agent_role_runtime";
    error.safe_message = std::move(message);
    return error;
}

constexpr std::string_view kRoleSettledEvent = "MiraAgentRoleLoopSettled";

bool is_time_window_settlement(const EventEnvelope &event, TaskId task, WallTimePoint cutoff) {
    return event.session_id != SessionId{} && event.task_id && *event.task_id == task &&
           event.payload.type == kRoleSettledEvent &&
           event.timestamp_origin != EventTimestampOrigin::UnavailableLegacy &&
           event.timestamp.wall < cutoff;
}

} // namespace

Result<void> AgentRoleRuntime::bind_memory_agent_service(
    std::shared_ptr<MemoryAgentService> memory_agent, PrincipalContext principal) {
    if (!memory_agent)
        return memory_role_error(ErrorCode::InvalidArgument, "memory agent service is required");
    if (principal.tenant_id.is_nil() || principal.user_id.is_nil())
        return memory_role_error(ErrorCode::InvalidArgument, "memory agent principal is incomplete");

    const MemoryScope scope{MemoryScopeKind::Agent, "mira", principal.tenant_id.to_string()};
    {
        std::lock_guard lock(mutex_);
        if (closed_)
            return memory_role_error(ErrorCode::InvalidState, "agent role runtime is closed");
        if (memory_agent_)
            return memory_role_error(ErrorCode::AlreadyExists, "memory agent service is already bound");

        std::vector<TaskId> bound_tasks;
        const auto rollback = [&] {
            for (const auto task : bound_tasks) {
                (void)memory_agent->revoke(task);
                (void)memory_agent->release_work(task);
            }
        };
        for (auto *active : {&outward_active_, &decision_active_}) {
            MemoryWorkBinding binding;
            binding.principal = principal;
            binding.work = active->spec;
            binding.scopes = {scope};
            binding.request_current = [this] {
                std::lock_guard guard(mutex_);
                return !closed_;
            };
            if (auto bound = memory_agent->bind(std::move(binding)); !bound) {
                rollback();
                return bound.error();
            }
            bound_tasks.push_back(active->spec.task_id);
        }
        auto outward_work = memory_agent->work_id_for(outward_active_.spec.task_id);
        if (!outward_work) {
            rollback();
            return outward_work.error();
        }
        auto decision_work = memory_agent->work_id_for(decision_active_.spec.task_id);
        if (!decision_work) {
            rollback();
            return decision_work.error();
        }
        memory_agent_ = std::move(memory_agent);
        memory_principal_ = std::move(principal);
        memory_scope_ = scope;
        outward_active_.memory_work_id = outward_work.value();
        decision_active_.memory_work_id = decision_work.value();
    }
    return start_memory_time_window_scan();
}

Result<void> AgentRoleRuntime::record_role_memory(AgentRole role,
                                                   SessionSequence through,
                                                   const OperationContext &context) {
    std::shared_ptr<MemoryAgentService> memory;
    MemoryWorkId work_id;
    AgentLoopSpec spec;
    MemoryScope scope;
    {
        const std::lock_guard lock(mutex_);
        const auto *active = active_role(role);
        if (!active || !memory_agent_ || !active->memory_work_id)
            return {};
        memory = memory_agent_;
        work_id = *active->memory_work_id;
        spec = active->spec;
        scope = memory_scope_;
    }

    OperationContext record_context = make_control_context();
    record_context.session = spec.session_id;
    record_context.task = spec.task_id;
    record_context.task_epoch = spec.task_epoch;
    record_context.deadline = context.deadline;

    return memory->record_closed_prefix(work_id, std::move(scope), through,
                                        std::move(record_context));
}

Result<std::optional<SessionSequence>>
AgentRoleRuntime::find_time_window_candidate(AgentRole role, WallTimePoint cutoff) const {
    TaskId task;
    SessionId session;
    {
        const std::lock_guard lock(mutex_);
        const auto *active = active_role(role);
        if (closed_ || active == nullptr || !memory_agent_)
            return std::optional<SessionSequence>{};
        task = active->spec.task_id;
        session = active->spec.session_id;
    }

    EventSliceQuery query;
    query.session_id = session;
    query.task_id = task;
    query.event_type = std::string{kRoleSettledEvent};
    query.recorded_before = cutoff;
    query.limit = 1024;
    query.scan_limit = 4096;
    query.byte_limit = 1024 * 1024;

    std::optional<SessionSequence> latest;
    auto slice = events_->read_slice(query);
    if (slice) {
        for (;;) {
            for (const auto &event : slice.value().events)
                if (is_time_window_settlement(event, task, cutoff))
                    latest = event.session_sequence;
            if (!slice.value().has_more)
                break;
            if (slice.value().scanned_through <= query.after_sequence)
                return memory_role_error(ErrorCode::DataLoss,
                                         "time-window event scan did not advance");
            query.after_sequence = slice.value().scanned_through;
            slice = events_->read_slice(query);
            if (!slice)
                return slice.error();
        }
        return latest;
    }

    if (slice.error().code != ErrorCode::UnsupportedCapability)
        return slice.error();

    // Indexed reads are optional on IEventStore. The fallback keeps the
    // timestamp semantics identical while using the canonical session order;
    // it is still one periodic scan, not a per-event timer.
    std::optional<SessionSequence> after;
    for (;;) {
        auto page = events_->read(EventQuery{session, after, 1024});
        if (!page)
            return page.error();
        for (const auto &event : page.value().events)
            if (is_time_window_settlement(event, task, cutoff))
                latest = event.session_sequence;
        if (!page.value().has_more || page.value().events.empty())
            break;
        after = page.value().events.back().session_sequence;
    }
    return latest;
}

Result<void> AgentRoleRuntime::scan_memory_time_window(const OperationContext &context) {
    if (context.cancelled_or_expired(Timestamp::now()))
        return memory_role_error(ErrorCode::Cancelled, "memory time-window scan was cancelled");
    if (memory_time_window_ <= std::chrono::milliseconds::zero())
        return {};

    const auto cutoff = Timestamp::now().wall - memory_time_window_;
    for (const auto role : {AgentRole::Outward, AgentRole::Decision}) {
        auto candidate = find_time_window_candidate(role, cutoff);
        if (!candidate)
            return candidate.error();
        if (!candidate.value())
            continue;

        auto recorded = record_role_memory(role, *candidate.value(), context);
        if (!recorded) {
            (void)append_event(
                "MiraAgentRoleMemoryTimeWindowFailed",
                JsonValue::Object{{"role", agent_role_name(role)},
                                  {"through", std::to_string(*candidate.value())},
                                  {"reason", recorded.error().safe_message}},
                context);
            continue;
        }
        (void)append_event(
            "MiraAgentRoleMemoryTimeWindowRecorded",
            JsonValue::Object{{"role", agent_role_name(role)},
                              {"through", std::to_string(*candidate.value())}},
            context);
    }
    return {};
}

Result<void> AgentRoleRuntime::start_memory_time_window_scan() {
    if (memory_time_window_ <= std::chrono::milliseconds::zero() ||
        memory_time_scan_interval_ <= std::chrono::milliseconds::zero())
        return {};

    const auto timeout = std::min(std::chrono::milliseconds{30'000}, memory_time_scan_interval_);
    auto timer = memory_recording_detail::PeriodicRecoveryTimer::start(
        executor_, memory_time_scan_interval_, timeout, "mira.memory_time_window",
        [this](const OperationContext &context) {
            if (auto scanned = scan_memory_time_window(context); !scanned)
                (void)append_event(
                    "MiraAgentRoleMemoryTimeWindowScanFailed",
                    JsonValue::Object{{"reason", scanned.error().safe_message}}, context);
        });
    if (!timer)
        return timer.error();
    memory_time_window_timer_ = std::move(timer).value();
    return {};
}

} // namespace mira
