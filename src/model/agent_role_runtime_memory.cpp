#include <mira/agent_role_runtime.hpp>

#include <algorithm>
#include <chrono>
#include <mutex>
#include <set>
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

bool is_role_settlement(const EventEnvelope &event, TaskId task) {
    return event.session_id != SessionId{} && event.task_id && *event.task_id == task &&
           event.payload.type == kRoleSettledEvent;
}

bool is_time_window_settlement(const EventEnvelope &event, TaskId task, WallTimePoint cutoff) {
    return is_role_settlement(event, task) &&
           event.timestamp_origin != EventTimestampOrigin::UnavailableLegacy &&
           event.timestamp.wall < cutoff;
}

std::optional<std::string> scheduled_message_id(const EventEnvelope &event) {
    if (event.payload.type != "MiraAgentMessageScheduled" &&
        event.payload.type != "MiraAgentMessageDelivered" &&
        event.payload.type != "MiraAgentMessageSkipped")
        return {};
    const auto decoded = parse_json(event.payload.data);
    if (!decoded)
        return event.event_id.to_string();
    const auto *id = decoded.value().find("message_id");
    if (!id || !id->as_string() || id->as_string()->empty())
        return event.event_id.to_string();
    return *id->as_string();
}

bool is_message_schedule(const EventEnvelope &event) {
    return event.payload.type == "MiraAgentMessageScheduled";
}

bool is_message_settlement(const EventEnvelope &event) {
    return event.payload.type == "MiraAgentMessageDelivered" ||
           event.payload.type == "MiraAgentMessageSkipped";
}

bool is_message_delivered_to_task(const EventEnvelope &event) {
    return event.payload.type == "MiraAgentMessageDelivered" && event.task_id.has_value();
}

Result<std::set<TaskId>> settled_task_ids(const IEventStore &events, RuntimeId runtime) {
    std::set<TaskId> settled;
    std::optional<EventSourceSession> cursor;
    for (;;) {
        auto sources = events.read_sources(EventSourceQuery{"MiraTaskAgentSettled", runtime,
                                                            cursor, 128});
        if (!sources)
            return sources.error();
        for (const auto &source : sources.value().sources) {
            std::optional<SessionSequence> after;
            for (;;) {
                auto page = events.read(EventQuery{source.session, after, 4096});
                if (!page)
                    return page.error();
                for (const auto &event : page.value().events) {
                    if (event.runtime_id == runtime && event.payload.type == "MiraTaskAgentSettled" &&
                        event.task_id)
                        settled.insert(*event.task_id);
                }
                if (!page.value().has_more || page.value().events.empty())
                    break;
                after = page.value().events.back().session_sequence;
            }
        }
        if (!sources.value().has_more || sources.value().sources.empty())
            break;
        const auto &last = sources.value().sources.back();
        if (cursor && last <= *cursor)
            return memory_role_error(ErrorCode::DataLoss,
                                     "task settlement source scan did not advance");
        cursor = last;
    }
    return settled;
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

Result<void> AgentRoleRuntime::record_role_memory_if_safe(
    AgentRole role, SessionSequence through, const ConversationLoopResult &result,
    const OperationContext &context) {
    const auto safe_prefix = is_safe_closed_prefix(role, through);
    if (!safe_prefix)
        return safe_prefix.error();
    if (!safe_prefix.value()) {
        return append_event(
            "MiraAgentRoleMemoryDeferred",
            JsonValue::Object{{"role", agent_role_name(role)},
                              {"through", std::to_string(through)},
                              {"reason", "open_internal_message"}},
            context);
    }
    auto recorded = record_role_memory(role, through, context);
    if (!recorded)
        return recorded.error();
    return release_role_history_window(role, result, context);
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

    // A settlement is only a candidate when all explicitly scheduled internal
    // messages that precede it have reached a durable terminal event. This is
    // the first concrete closed-item check: an old role round must not cause
    // an unresolved message/commitment handoff to be written as complete.
    std::set<std::string> pending_messages;
    std::optional<SessionSequence> latest;
    EventSliceQuery query;
    query.session_id = session;
    query.task_id = task;
    query.limit = 1024;
    query.scan_limit = 4096;
    query.byte_limit = 1024 * 1024;

    auto consume = [&](const std::vector<EventEnvelope> &events) {
        for (const auto &event : events) {
            if (is_message_schedule(event)) {
                if (const auto id = scheduled_message_id(event))
                    pending_messages.insert(*id);
            } else if (is_message_settlement(event)) {
                if (const auto id = scheduled_message_id(event))
                    pending_messages.erase(*id);
            } else if (is_time_window_settlement(event, task, cutoff) &&
                       pending_messages.empty()) {
                latest = event.session_sequence;
            }
        }
    };

    auto slice = events_->read_slice(query);
    if (slice) {
        for (;;) {
            consume(slice.value().events);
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

    // Indexed reads are optional on IEventStore. The fallback keeps the same
    // event-order closure check while using the canonical session order.
    std::optional<SessionSequence> after;
    for (;;) {
        auto page = events_->read(EventQuery{session, after, 1024});
        if (!page)
            return page.error();
        consume(page.value().events);
        if (!page.value().has_more || page.value().events.empty())
            break;
        after = page.value().events.back().session_sequence;
    }
    return latest;
}

Result<bool> AgentRoleRuntime::is_safe_closed_prefix(AgentRole role,
                                                      SessionSequence through) const {
    TaskId task;
    SessionId session;
    {
        const std::lock_guard lock(mutex_);
        const auto *active = active_role(role);
        if (closed_ || active == nullptr)
            return false;
        task = active->spec.task_id;
        session = active->spec.session_id;
    }

    std::set<std::string> pending_messages;
    std::set<std::string> task_handoff_messages;
    std::set<TaskId> delivered_tasks;
    bool saw_settlement = false;
    const auto role_name = agent_role_name(role);

    // The outward and decision roles share one canonical session. Keep the
    // sender's own role events, and additionally keep only task handoffs whose
    // schedule explicitly names this role as sender. This prevents an unrelated
    // task launched by the other role from blocking this role's prefix while
    // still making a delivered task handoff a cross-partition closure check.
    const auto task_schedule_for_role = [&](const EventEnvelope &event,
                                            std::string_view message_id) {
        if (!is_message_schedule(event))
            return false;
        const auto decoded = parse_json(event.payload.data);
        if (!decoded)
            return false;
        const auto *sender = decoded.value().find("sender");
        const auto *kind = decoded.value().find("recipient_kind");
        const auto *id = decoded.value().find("message_id");
        return sender && sender->as_string() && *sender->as_string() == role_name && kind &&
               kind->as_string() && *kind->as_string() == "task" && id && id->as_string() &&
               *id->as_string() == message_id;
    };

    const auto consume = [&](const EventEnvelope &event) {
        const bool own_event = event.task_id && *event.task_id == task;
        if (is_message_schedule(event)) {
            const auto id = scheduled_message_id(event);
            if (!id)
                return;
            if (own_event) {
                pending_messages.insert(*id);
            } else if (task_schedule_for_role(event, *id)) {
                pending_messages.insert(*id);
                task_handoff_messages.insert(*id);
            }
            return;
        }
        if (is_message_settlement(event)) {
            const auto id = scheduled_message_id(event);
            if (!id)
                return;
            const bool own_message = pending_messages.contains(*id);
            const bool own_task_message = task_handoff_messages.contains(*id);
            if (own_message)
                pending_messages.erase(*id);
            if (is_message_delivered_to_task(event) && own_task_message)
                delivered_tasks.insert(*event.task_id);
            return;
        }
        if (event.session_sequence == through && is_role_settlement(event, task))
            saw_settlement = true;
    };

    EventSliceQuery query;
    query.session_id = session;
    // Read the complete canonical role session. The exact role/task filtering
    // is applied above so a task-target message is not hidden by its target's
    // task id, while the other role's work remains unrelated.
    query.task_id.reset();
    query.through_sequence = through;
    query.limit = 1024;
    query.scan_limit = 4096;
    query.byte_limit = 1024 * 1024;
    auto slice = events_->read_slice(query);
    if (slice) {
        for (;;) {
            for (const auto &event : slice.value().events)
                consume(event);
            if (!slice.value().has_more)
                break;
            if (slice.value().scanned_through <= query.after_sequence)
                return memory_role_error(ErrorCode::DataLoss,
                                         "closed-prefix event scan did not advance");
            query.after_sequence = slice.value().scanned_through;
            slice = events_->read_slice(query);
            if (!slice)
                return slice.error();
        }
    } else {
        if (slice.error().code != ErrorCode::UnsupportedCapability)
            return slice.error();
        std::optional<SessionSequence> after;
        for (;;) {
            auto page = events_->read(EventQuery{session, after, 1024});
            if (!page)
                return page.error();
            for (const auto &event : page.value().events) {
                if (event.session_sequence > through)
                    break;
                consume(event);
            }
            if (!page.value().has_more || page.value().events.empty())
                break;
            after = page.value().events.back().session_sequence;
            if (*after >= through)
                break;
        }
    }

    if (!saw_settlement || !pending_messages.empty())
        return false;
    if (delivered_tasks.empty())
        return true;
    auto settled = settled_task_ids(*events_, runtime_id_);
    if (!settled)
        return false; // Fail closed when the task settlement index is unavailable.
    for (const auto task_id : delivered_tasks)
        if (!settled.value().contains(task_id))
            return false;
    return true;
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

        auto safe = is_safe_closed_prefix(role, *candidate.value());
        if (!safe)
            return safe.error();
        if (!safe.value()) {
            (void)append_event(
                "MiraAgentRoleMemoryDeferred",
                JsonValue::Object{{"role", agent_role_name(role)},
                                  {"through", std::to_string(*candidate.value())},
                                  {"reason", "open_cross_task_activity"}},
                context);
            continue;
        }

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
