#include <mira/agent_role_runtime.hpp>

#include <algorithm>
#include <chrono>
#include <map>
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

bool is_role_settlement(const EventEnvelope &event, TaskId task) {
    return event.session_id != SessionId{} && event.task_id && *event.task_id == task &&
           event.payload.type == kRoleSettledEvent;
}

using SettledTasks = std::map<TaskId, MemoryWorkSourceRange>;

Result<SettledTasks> task_ranges(const IEventStore &events, RuntimeId runtime,
                                 std::string_view type, std::optional<WallTimePoint> cutoff) {
    SettledTasks settled;
    std::optional<EventSourceSession> cursor;
    for (;;) {
        auto sources =
            events.read_sources(EventSourceQuery{std::string(type), runtime, cursor, 128});
        if (!sources)
            return sources.error();
        for (const auto &source : sources.value().sources) {
            std::optional<SessionSequence> after;
            for (;;) {
                auto page = events.read(EventQuery{source.session, after, 4096});
                if (!page)
                    return page.error();
                for (const auto &event : page.value().events) {
                    if (event.runtime_id != runtime || event.payload.type != type ||
                        !event.task_id ||
                        (cutoff &&
                         (event.timestamp_origin == EventTimestampOrigin::UnavailableLegacy ||
                          event.timestamp.wall >= *cutoff)))
                        continue;
                    // A failed task can be terminal; a failed settlement is not proof of that.
                    const auto detail = parse_json(event.payload.data);
                    if (detail && detail.value().is_object() &&
                        !detail.value().find("settlement_error"))
                        settled.insert_or_assign(*event.task_id,
                                                 MemoryWorkSourceRange{runtime, event.session_id,
                                                                       event.task_id, 1,
                                                                       event.session_sequence, 1});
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
    auto self = memory_agent->current_self(scope);
    if (!self)
        return self.error();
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
        current_self_ = std::move(self).value();
        outward_active_.memory_work_id = outward_work.value();
        decision_active_.memory_work_id = decision_work.value();
    }
    return start_memory_time_window_scan();
}

Result<bool> AgentRoleRuntime::record_role_memory(AgentRole role,
                                                   const RoleMemoryPrefix &prefix,
                                                   const OperationContext &context) {
    std::shared_ptr<MemoryAgentService> memory;
    MemoryWorkId work_id;
    AgentLoopSpec spec;
    MemoryScope scope;
    {
        const std::lock_guard lock(mutex_);
        const auto *active = active_role(role);
        if (!active || !memory_agent_ || !active->memory_work_id)
            return false;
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

    return memory->record_closed_prefix(work_id, std::move(scope), prefix.closed,
                                        std::move(record_context), prefix.handoffs);
}

Result<void> AgentRoleRuntime::record_role_memory_if_safe(
    AgentRole role, SessionSequence through, const ConversationLoopResult &result,
    const OperationContext &context) {
    const auto prefix = find_role_memory_prefix(role, through, std::nullopt);
    if (!prefix)
        return prefix.error();
    if (prefix.value().closed != through) {
        auto deferred = append_event(
            "MiraAgentRoleMemoryDeferred",
            JsonValue::Object{{"role", agent_role_name(role)},
                              {"through", std::to_string(through)},
                              {"reason", "open_internal_message"}},
            context);
        if (!deferred || !prefix.value().closed)
            return deferred;
    }
    auto recorded = record_role_memory(role, prefix.value(), context);
    if (!recorded)
        return recorded.error();
    return release_role_history_window(role, result, prefix.value().history_end, context);
}

Result<AgentRoleRuntime::RoleMemoryPrefix> AgentRoleRuntime::find_role_memory_prefix(
    AgentRole role, std::optional<SessionSequence> through, std::optional<WallTimePoint> cutoff) const {
    TaskId task;
    SessionId session;
    {
        const std::lock_guard lock(mutex_);
        const auto *active = active_role(role);
        if (closed_ || !active || !memory_agent_)
            return RoleMemoryPrefix{};
        task = active->spec.task_id;
        session = active->spec.session_id;
    }

    // Schedules can carry the sender's or the target's task id; role delivery
    // receipts need not carry either. Match them in session order by message id.
    struct Schedule {
        SessionSequence previous_settlement;
        std::size_t history_end;
        std::optional<TaskId> target;
    };
    RoleMemoryPrefix prefix;
    std::map<std::string, Schedule> pending;
    std::optional<SettledTasks> settled;
    std::map<TaskId, SessionSequence> handoffs;
    std::map<TaskId, SessionSequence> created;
    std::map<std::string, TaskId> assigned;
    std::optional<Error> scan_error;
    const auto task_settled = [&](TaskId target) {
        if (!settled) {
            auto ranges = task_ranges(*events_, runtime_id_, "MiraTaskAgentSettled", {});
            settled.emplace();
            if (ranges)
                *settled = std::move(ranges).value();
            else
                scan_error = ranges.error();
        }
        return settled->contains(target);
    };
    const auto consume = [&](const EventEnvelope &event) {
        const auto &type = event.payload.type;
        if (is_role_settlement(event, task)) {
            if (cutoff && (event.timestamp_origin == EventTimestampOrigin::UnavailableLegacy ||
                           event.timestamp.wall >= *cutoff))
                return;
            prefix.latest = event.session_sequence;
            const auto payload = parse_json(event.payload.data);
            const auto *end = payload ? payload.value().find("history_end") : nullptr;
            prefix.history_end = end && end->as_integer() && *end->as_integer() > 0
                                     ? static_cast<std::size_t>(*end->as_integer())
                                     : 0;
            return;
        }
        if (role == AgentRole::Decision && event.task_id == task && type == "ToolExecuted") {
            const auto payload = parse_json(event.payload.data);
            const auto *detail = payload ? payload.value().find("detail") : nullptr;
            const auto *id = detail ? detail->find("created_task_id") : nullptr;
            const auto target = id && id->as_string() ? TaskId::parse(*id->as_string()) : std::nullopt;
            if (target)
                created.emplace(*target, event.session_sequence);
            return;
        }
        if (type != "MiraAgentMessageScheduled" && type != "MiraAgentMessageDelivered" &&
            type != "MiraAgentMessageSkipped")
            return;
        const auto payload = parse_json(event.payload.data);
        const auto *id = payload ? payload.value().find("message_id") : nullptr;
        const Schedule before{prefix.latest, prefix.history_end, std::nullopt};
        if (!id || !id->as_string() || id->as_string()->empty()) {
            if (type == "MiraAgentMessageScheduled" && event.task_id == task)
                pending.emplace(event.event_id.to_string(), before);
            return;
        }
        if (type == "MiraAgentMessageScheduled") {
            // A revisit names its durable original. It does not keep the entire
            // outward timeline open until the reminder fires.
            if (payload.value().find("input_reference"))
                return;
            const auto *sender = payload.value().find("sender");
            const auto *kind = payload.value().find("recipient_kind");
            if (event.task_id == task) {
                pending.emplace(*id->as_string(), before);
            } else if (event.task_id && kind && kind->as_string() && *kind->as_string() == "task" &&
                       sender && sender->as_string()) {
                // Explicit handoffs belong to the sender, not necessarily the creator.
                const auto &from = *sender->as_string();
                if (role == AgentRole::Decision && (from == "outward" || from == "decision"))
                    assigned.emplace(*id->as_string(), *event.task_id);
                if (from == agent_role_name(role))
                    pending.emplace(*id->as_string(),
                                    Schedule{prefix.latest, prefix.history_end, event.task_id});
            }
            return;
        }
        if (type == "MiraAgentMessageSkipped")
            assigned.erase(*id->as_string());
        const auto message = pending.find(*id->as_string());
        if (message == pending.end())
            return;
        const auto &schedule = message->second;
        if (type == "MiraAgentMessageDelivered" && schedule.target) {
            // Keep an unresolved handoff open, including an unreadable task
            // index. It cannot invalidate an earlier closed settlement.
            if (!task_settled(*schedule.target))
                return;
            // Repeated sends to one task may be delivered out of order.
            auto [first, inserted] = handoffs.emplace(*schedule.target, schedule.previous_settlement);
            if (!inserted)
                first->second = std::min(first->second, schedule.previous_settlement);
        }
        pending.erase(message);
    };

    EventSliceQuery query;
    query.session_id = session;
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
            query.through_sequence = slice.value().snapshot_through;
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
                if (through && event.session_sequence > *through)
                    break;
                consume(event);
            }
            if (!page.value().has_more || page.value().events.empty())
                break;
            after = page.value().events.back().session_sequence;
            if (through && *after >= *through)
                break;
        }
    }

    // A receipt can follow the sender's last turn. Only still-open schedules
    // limit the prefix, each to the last eligible settlement before the send.
    prefix.closed = prefix.latest;
    for (const auto &[id, schedule] : pending)
        if (schedule.previous_settlement < prefix.closed) {
            prefix.closed = schedule.previous_settlement;
            prefix.history_end = schedule.history_end;
        }
    // Creation never delays its turn. A later scan can add the task alone
    // even when Record has already consumed the decision prefix.
    for (const auto &[id, target] : assigned)
        created.erase(target);
    std::optional<SettledTasks> stages;
    for (const auto &[target, sequence] : created) {
        if (sequence >= prefix.closed)
            continue;
        if (task_settled(target)) {
            prefix.handoffs.push_back(settled->at(target));
        } else if (cutoff) {
            // A stage may release task evidence, never a pending message handoff.
            if (!stages) {
                auto ranges = task_ranges(*events_, runtime_id_, "TaskStageSettled", cutoff);
                if (!ranges)
                    return ranges.error();
                stages = std::move(ranges).value();
            }
            if (stages->contains(target))
                prefix.handoffs.push_back(stages->at(target));
        }
    }
    if (scan_error)
        return *scan_error;
    for (const auto &[target, previous_settlement] : handoffs)
        if (previous_settlement < prefix.closed)
            prefix.handoffs.push_back(settled->at(target));
    return prefix;
}

Result<void> AgentRoleRuntime::scan_memory_time_window(const OperationContext &context) {
    if (context.cancelled_or_expired(Timestamp::now()))
        return memory_role_error(ErrorCode::Cancelled, "memory time-window scan was cancelled");

    // Closed task prefixes are maintained by the same MemoryAgentService. A
    // retry only resumes Record; it never wakes or recreates the task agent.
    // Keep this maintenance pass independent of the optional role history
    // window: task memory must still retry when role-prefix recording is off.
    if (memory_agent_) {
        auto retried = memory_agent_->retry_pending_records(context);
        if (!retried && retried.error().code != ErrorCode::Cancelled &&
            retried.error().code != ErrorCode::DeadlineExceeded)
            (void)append_event(
                "MiraTaskMemoryRecordRetryFailed",
                JsonValue::Object{{"reason", retried.error().safe_message}}, context);
    }

    // Score maintenance shares the same stop/drain boundary even when role
    // windows are disabled. A failed score never prevents normal recording.
    if (memory_agent_) {
        auto scored = memory_agent_->retry_pending_scores(context);
        if (!scored && scored.error().code != ErrorCode::Cancelled)
            (void)append_event("MiraMemoryScoreRetryFailed",
                               JsonValue::Object{{"code", static_cast<int>(scored.error().code)}},
                               context);
    }

    if (memory_time_window_.count() <= 0 || memory_time_scan_interval_.count() <= 0)
        return {};

    const auto cutoff = Timestamp::now().wall - memory_time_window_;
    for (const auto role : {AgentRole::Outward, AgentRole::Decision}) {
        auto prefix = find_role_memory_prefix(role, std::nullopt, cutoff);
        if (!prefix)
            return prefix.error();
        const auto latest = prefix.value().latest;
        const auto closed = prefix.value().closed;
        if (latest != closed)
            (void)append_event(
                "MiraAgentRoleMemoryDeferred",
                JsonValue::Object{{"role", agent_role_name(role)},
                                  {"through", std::to_string(latest)},
                                  {"reason", "open_internal_message"}},
                context);
        if (!closed)
            continue;

        const auto report_failure = [&](const Error &error) {
            (void)append_event(
                "MiraAgentRoleMemoryTimeWindowFailed",
                JsonValue::Object{{"role", agent_role_name(role)},
                                  {"through", std::to_string(closed)},
                                  {"reason", error.safe_message}},
                context);
        };
        auto recorded = record_role_memory(role, prefix.value(), context);
        if (!recorded) {
            report_failure(recorded.error());
            continue;
        }
        if (recorded.value())
            (void)append_event(
                "MiraAgentRoleMemoryTimeWindowRecorded",
                JsonValue::Object{{"role", agent_role_name(role)},
                                  {"through", std::to_string(closed)}},
                context);
        // A busy role may have skipped release while Record finished. Retry
        // the checkpoint even if the existing cursor covered this scan.
        if (prefix.value().history_end) {
            auto saved = persist_role_checkpoint(role, false, prefix.value().history_end);
            if (!saved)
                report_failure(saved.error());
        }
    }
    return {};
}

Result<void> AgentRoleRuntime::start_memory_time_window_scan() {
    // Closed task records need maintenance even when role history scans are off.
    // Share this timer and its stop/drain path with the optional role scan.
    const auto interval = memory_time_scan_interval_.count() > 0
                              ? memory_time_scan_interval_
                              : std::chrono::milliseconds{1000};
    const auto timeout = std::chrono::milliseconds{30'000};
    auto timer = memory_recording_detail::PeriodicRecoveryTimer::start(
        executor_, interval, timeout, "mira.memory_time_window",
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
