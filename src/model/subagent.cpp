#include "subagent_support.hpp"
#include <mira/runtime.hpp>

#include <algorithm>

namespace mira {
using subagent_support::error;

std::string subagent_status_name(SubagentStatus status) {
    switch (status) {
    case SubagentStatus::Starting:
        return "Starting";
    case SubagentStatus::Running:
        return "Running";
    case SubagentStatus::Answered:
        return "Answered";
    case SubagentStatus::Failed:
        return "Failed";
    case SubagentStatus::Cancelled:
        return "Cancelled";
    case SubagentStatus::TimedOut:
        return "TimedOut";
    }
    return "Unknown";
}

Result<void> SubagentCoordinator::State::validate() const {
    if (parent.session_id.is_nil() || parent.task_id.is_nil() || runtime.is_nil() || !events ||
        !artifacts || config.max_active == 0 || config.max_active > 16 ||
        config.max_pending_results == 0 || config.max_pending_results > 64) {
        return error(ErrorCode::InvalidArgument, "invalid subagent coordinator configuration");
    }
    return {};
}

Result<void> SubagentCoordinator::State::emit(const char *type, const SubagentSnapshot *child,
                                              const char *reason) {
    JsonValue::Object detail{{"schema_version", 1},
                             {"parent_session_id", parent.session_id.to_string()},
                             {"parent_task_id", parent.task_id.to_string()},
                             {"parent_task_epoch", std::to_string(parent.task_epoch)},
                             {"parent_execution_id", parent_execution.to_string()}};
    if (child) {
        detail.emplace_back("child_session_id", child->handle.session_id.to_string());
        detail.emplace_back("child_task_id", child->handle.task_id.to_string());
        detail.emplace_back("execution_id", child->handle.execution_id.to_string());
        detail.emplace_back("status", subagent_status_name(child->status));
        detail.emplace_back("claimed", child->claimed);
        detail.emplace_back("used_for_judgment", child->used_for_judgment);
        detail.emplace_back("verified_effects", static_cast<std::int64_t>(child->verified_effects));
        detail.emplace_back("effects_uncertain", child->effects_uncertain);
        detail.emplace_back("answer_bytes", static_cast<std::int64_t>(child->answer.size()));
        if (child->result_artifact) {
            detail.emplace_back("artifact_id", child->result_artifact->id.to_string());
            detail.emplace_back("artifact_digest", child->result_artifact->digest.to_string());
            detail.emplace_back("artifact_bytes",
                                static_cast<std::int64_t>(child->result_artifact->byte_size));
        }
    }
    if (reason)
        detail.emplace_back("reason", reason);
    AppendRequest append;
    append.event_id = EventId::generate();
    append.runtime_id = runtime;
    append.session_id = parent.session_id;
    append.task_id = parent.task_id;
    append.payload =
        EventPayload{type, to_json_string(JsonValue{std::move(detail)}), EventClass::State};
    try {
        if (!events || !events->append(append)) {
            return error(ErrorCode::DataLoss, "subagent event could not be stored");
        }
    } catch (...) {
        return error(ErrorCode::DataLoss, "subagent event store raised an exception");
    }
    return {};
}

SubagentCoordinator::SubagentCoordinator(kairo::Executor &executor, const TaskSnapshot &task,
                                         std::shared_ptr<IEventStore> events,
                                         std::shared_ptr<IArtifactStore> artifacts,
                                         RuntimeId runtime, SubagentConfig config)
    : state_(std::make_shared<State>(executor, task, std::move(events), std::move(artifacts),
                                     runtime, config)) {}

SubagentCoordinator::~SubagentCoordinator() { (void)close(); }

Result<void> SubagentCoordinator::register_profile(SubagentProfile profile) {
    auto &s = *state_;
    if (auto valid = s.validate(); !valid)
        return valid;
    if (profile.name.empty() || profile.name.size() > 64 || profile.description.size() > 1024 ||
        !profile.create_resources || !profile.model.validate() ||
        (profile.tool_access != SubagentToolAccess::StaticReadOnly &&
         profile.tool_access != SubagentToolAccess::Discover) ||
        (profile.tool_access == SubagentToolAccess::Discover &&
         (!profile.allowed_tools.empty() ||
          profile.model.capabilities.limits.max_tools_per_request < 3))) {
        return error(ErrorCode::InvalidArgument, "invalid subagent profile");
    }
    if (profile.output_schema &&
        (!profile.output_schema->valid() || !gate_schema_subset(*profile.output_schema))) {
        return error(ErrorCode::InvalidArgument, "invalid subagent output schema");
    }
    const std::lock_guard lock(s.mutex);
    if (s.parent_loop || s.closed || s.profiles_sealed)
        return error(ErrorCode::InvalidState, "subagent profiles are sealed");
    if (s.profiles.size() == 32)
        return error(ErrorCode::ResourceExhausted, "subagent profile capacity exceeded");
    const auto name = profile.name;
    if (!s.profiles.emplace(name, std::make_shared<const SubagentProfile>(std::move(profile)))
             .second) {
        return error(ErrorCode::AlreadyExists, "subagent profile already exists");
    }
    return {};
}

Result<SubagentHandle> SubagentCoordinator::State::spawn(const std::string &name,
                                                         std::string prompt,
                                                         const OperationContext &caller) {
    if (caller.session != parent.session_id || caller.task != parent.task_id ||
        caller.task_epoch != parent.task_epoch) {
        return error(ErrorCode::PermissionDenied, "delegation caller does not own this parent");
    }
    if (caller.cancelled_or_expired(Timestamp::now()) || cancelled.load()) {
        return error(caller.cancelled() || cancelled.load() ? ErrorCode::Cancelled
                                                            : ErrorCode::DeadlineExceeded,
                     "delegation caller is interrupted");
    }
    const std::lock_guard lock(mutex);
    if (!accepting || closed || task_claim.expired())
        return error(ErrorCode::InvalidState, "subagent admission is closed");
    const auto found = profiles.find(name);
    if (found == profiles.end())
        return error(ErrorCode::NotFound, "subagent profile is not registered");
    if (prompt.empty()) {
        return error(ErrorCode::InvalidArgument, "subagent prompt is empty");
    }
    const auto active =
        std::count_if(children.begin(), children.end(), [](const auto &c) { return !c->done; });
    const auto pending = std::count_if(children.begin(), children.end(),
                                       [](const auto &c) { return !c->snapshot.claimed; });
    if (static_cast<std::size_t>(active) >= config.max_active ||
        static_cast<std::size_t>(pending) >= config.max_pending_results) {
        return error(ErrorCode::ResourceExhausted, "subagent execution/result capacity exceeded");
    }
    const auto &profile = *found->second;
    auto child = std::make_shared<Child>();
    child->snapshot.handle = {SessionId::generate(), TaskId::generate(), OperationId::generate()};
    child->snapshot.profile = name;
    child->profile = found->second;
    child->prompt = std::move(prompt);
    child->spec = {child->snapshot.handle.task_id, child->snapshot.handle.session_id, 1,
                   child->prompt, profile.model.id};
    child->context = caller;
    child->context.session = child->spec.session_id;
    child->context.task = child->spec.task_id;
    child->context.task_epoch = child->spec.task_epoch;
    child->context.operation = child->snapshot.handle.execution_id;
    child->context.started_at = Timestamp::now();
    children.push_back(child);
    if (auto stored = emit("SubagentSpawned", &child->snapshot); !stored) {
        child->done = true;
        child->snapshot.claimed = true;
        child->snapshot.status = SubagentStatus::Failed;
        child->snapshot.safe_summary = stored.error().safe_message;
        return stored.error();
    }
    kairo::BlockingWorkerSpec worker;
    worker.name = "mira-child-" + child->snapshot.handle.execution_id.to_string();
    worker.config.thread_name = worker.name;
    const auto weak = weak_from_this();
    worker.worker = std::make_unique<subagent_support::Worker>(
        [weak, work = std::weak_ptr{child}](kairo::StopToken stop) {
            if (const auto state = weak.lock())
                if (auto active_child = work.lock())
                    state->run_child(active_child, stop);
        },
        [weak] {
            if (const auto state = weak.lock())
                state->cv.notify_all();
        });
    try {
        child->worker = executor.start_worker(std::move(worker));
    } catch (...) {
        child->worker.reset();
    }
    if (!child->worker || !child->worker->started()) {
        child->done = true;
        child->snapshot.claimed = true;
        child->snapshot.status = SubagentStatus::Failed;
        child->snapshot.safe_summary = "Executor rejected child worker";
        if (auto stored = emit("SubagentSettled", &child->snapshot, "submission-rejected"); !stored)
            audit_error = stored.error();
        cv.notify_all();
        return error(ErrorCode::ResourceExhausted, "Executor rejected child worker");
    }
    return child->snapshot.handle;
}

Result<SubagentSnapshot> SubagentCoordinator::State::get(const SubagentHandle &handle) const {
    const std::lock_guard lock(mutex);
    for (const auto &child : children)
        if (child->snapshot.handle == handle)
            return child->snapshot;
    return error(ErrorCode::NotFound, "subagent execution is not owned by this coordinator");
}

Result<void> SubagentCoordinator::State::cancel(const SubagentHandle &handle) {
    const std::lock_guard lock(mutex);
    for (const auto &child : children) {
        if (child->snapshot.handle != handle)
            continue;
        if (!child->done) {
            child->cancelled.store(true);
            if (child->worker)
                child->worker->request_stop();
            cv.notify_all();
            return emit("SubagentCancellationRequested", &child->snapshot);
        }
        return {};
    }
    return error(ErrorCode::NotFound, "subagent execution is not owned by this coordinator");
}

void SubagentCoordinator::State::stop(const char *cancellation_reason) {
    const std::lock_guard lock(mutex);
    accepting = false;
    if (!cancelled.load() && run) {
        const auto *reason = cancellation_reason ? cancellation_reason : "parent-settled";
        if (auto stored = emit("SubagentParentStopping", nullptr, reason); !stored)
            audit_error = stored.error();
    }
    if (cancellation_reason)
        cancelled.store(true);
    for (const auto &child : children) {
        if (child->done)
            continue;
        child->cancelled.store(true);
        if (child->worker)
            child->worker->request_stop();
    }
    if (cancellation_reason && parent_worker && parent_worker->started())
        parent_worker->request_stop();
    cv.notify_all();
}

Result<SubagentHandle> SubagentCoordinator::spawn(const std::string &profile, std::string prompt,
                                                  const OperationContext &caller) {
    return state_->spawn(profile, std::move(prompt), caller);
}
Result<SubagentSnapshot> SubagentCoordinator::get(const SubagentHandle &handle) const {
    return state_->get(handle);
}
Result<void> SubagentCoordinator::cancel(const SubagentHandle &handle) {
    return state_->cancel(handle);
}
void SubagentCoordinator::request_cancel() { state_->stop("cancelled"); }

Result<std::shared_future<Result<ConversationLoopResult>>> SubagentCoordinator::start_parent(
    MiraRuntime &runtime, ModelGateway &gateway, ModelProfileId profile,
    std::shared_ptr<BuiltinToolRegistry> tools, OperationContext context) {
    auto s = state_;
    if (auto valid = s->validate(); !valid)
        return valid.error();
    if (profile.is_nil())
        return error(ErrorCode::InvalidArgument, "task model profile is required");
    ConversationLoopConfig config;
    config.system_prompt = ConversationSystemPrompt{"Mira: task agent.", "mira.task.system.v1"};
    const std::lock_guard lock(s->mutex);
    if (s->parent_loop || s->closed || s->cancelled.load())
        return error(ErrorCode::InvalidState, "parent already started or closed");
    s->parent.profile_id = profile;
    s->parent.role = AgentRole::Task;
    auto &loop = s->parent_loop;
    loop = std::make_unique<ConversationLoop>(gateway, std::move(config), &s->history);
    loop->set_tool_registry(std::move(tools));
    const auto weak = std::weak_ptr<State>(s);
    loop->set_event_store(s->events, s->runtime, s->parent.session_id);
    loop->set_continuation_source(
        [weak](const AgentLoopSpec &spec, const OperationContext &ctx, bool wait) {
            if (const auto state = weak.lock())
                return state->collect(spec, ctx, wait);
            return Result<std::vector<std::string>>{
                error(ErrorCode::InvalidState, "subagent owner expired")};
        });
    loop->set_continuation_observer(
        [weak](const AgentLoopSpec &, std::size_t item_count) -> Result<void> {
            if (const auto state = weak.lock())
                return state->mark_continuation_used(item_count);
            return error(ErrorCode::InvalidState, "subagent owner expired");
        });
    if (auto started = s->start_worker(std::move(context)); !started)
        return started.error();
    // Only the first admission claims the task. The worker cannot see a run
    // until the claim and its context have been published under this lock.
    auto work = runtime.claim_task(s->run->context);
    if (!work) {
        s->run.reset();
        if (auto stored = s->emit("SubagentParentRejected", nullptr, "task-not-available"); !stored)
            s->audit_error = stored.error();
        return work.error();
    }
    s->parent.goal = std::move(work.value().goal);
    s->parent.constraints = std::move(work.value().constraints);
    s->task_claim = std::move(work.value().active);
    s->accepting = true;
    s->parent_result = s->run->promise.get_future().share();
    return s->parent_result;
}

Result<void> SubagentCoordinator::receive(std::string message) {
    auto &s = *state_;
    const std::lock_guard lock(s.mutex);
    // A task is a single parent execution. Once the parent settles, a late
    // message is an auditable skipped delivery, not permission to revive the
    // task with a second implicit execution.
    if (s.closed || s.cancelled.load() || !s.accepting || s.task_claim.expired())
        return error(ErrorCode::InvalidState, "task no longer accepts messages");
    if (s.audit_error)
        return *s.audit_error;
    if (s.run)
        return s.parent_loop->enqueue_user_message(std::move(message));

    // The previous worker has published its result and released this lock.
    // Join before reusing its Kairo registration, never while it can need us.
    s.parent_worker->stop();
    if (const auto &previous = s.parent_result.get(); !previous)
        return previous.error();
    s.parent_execution = OperationId::generate();
    if (auto started = s.start_worker({}); !started)
        return started.error();
    if (auto queued = s.parent_loop->enqueue_user_message(std::move(message)); !queued) {
        s.run.reset();
        return queued.error();
    }
    s.parent_result = s.run->promise.get_future().share();
    return {};
}

Result<void> SubagentCoordinator::State::start_worker(OperationContext context) {
    if (auto stored = emit("SubagentParentStarting"); !stored)
        return stored.error();
    context.session = parent.session_id;
    context.task = parent.task_id;
    context.task_epoch = parent.task_epoch;
    context.step = {};
    context.operation = parent_execution;
    context.started_at = Timestamp::now();
    run.emplace().context = std::move(context);
    try {
        if (parent_worker) {
            if (executor.start_blocking_io_worker(parent_worker->name()).ok)
                return {};
        } else {
            kairo::BlockingWorkerSpec worker;
            worker.name = "mira-parent-" + parent_execution.to_string();
            worker.config.thread_name = worker.name;
            worker.config.startup_timeout = std::chrono::milliseconds::zero();
            const auto weak = weak_from_this();
            worker.worker = std::make_unique<subagent_support::Worker>(
                [weak](kairo::StopToken stop) {
                    if (const auto state = weak.lock())
                        state->run_parent(stop);
                },
                [weak] {
                    if (const auto state = weak.lock())
                        state->cv.notify_all();
                });
            parent_worker = executor.start_worker(std::move(worker));
            if (parent_worker->started())
                return {};
        }
    } catch (...) {
        // Same explicit rejection and audit path as a refused registration.
    }
    run.reset();
    if (auto stored = emit("SubagentParentRejected", nullptr, "submission-rejected"); !stored)
        return stored.error();
    return error(ErrorCode::ResourceExhausted, "Executor rejected parent worker");
}

void SubagentCoordinator::State::run_parent(kairo::StopToken stop_token) {
    std::unique_lock lock(mutex);
    if (!run)
        return;
    parent_worker_id = std::this_thread::get_id();
    auto &context = run->context;
    context.cancellation_requested = [claim = task_claim, stop_token,
                                      inherited = std::move(context.cancellation_requested)] {
        return claim.expired() || stop_token.stop_requested() || (inherited && inherited());
    };
    for (;;) {
        accepting = !cancelled.load();
        lock.unlock();
        Result<ConversationLoopResult> result{
            error(ErrorCode::Internal, "parent execution failed")};
        try {
            result = parent_loop->run(parent, context);
        } catch (...) {
            result = error(ErrorCode::Internal, "parent execution raised an exception");
        }
        stop();
        lock.lock();
        cv.wait(lock, [&] {
            return std::all_of(children.begin(), children.end(),
                               [](const auto &c) { return c->done; });
        });
        // A message may arrive after the last model output or during child
        // cleanup. Check under the same lock that publishes idle to receive().
        const bool again = result && !audit_error && parent_loop->has_pending_input() &&
                           !context.cancelled_or_expired(Timestamp::now());
        if (!again) {
            if (auto stored = emit("SubagentParentSettled"); !stored)
                audit_error = stored.error();
            if (audit_error)
                result = *audit_error;
        }
        if (result && result.value().outcome == ConversationOutcome::Answered &&
            context.cancelled()) {
            result.value().outcome = ConversationOutcome::Cancelled;
            result.value().answer.clear();
            result.value().safe_summary = "parent execution cancelled";
        }
        if (result && result.value().outcome == ConversationOutcome::Answered) {
            parent_loop->retain_role_output(result.value().answer);
        }
        if (again)
            continue;
        run->promise.set_value(std::move(result));
        run.reset();
        parent_worker_id = {};
        cv.notify_all();
        return;
    }
}

Result<void> SubagentCoordinator::close(std::chrono::milliseconds timeout) {
    auto s = state_;
    {
        const std::lock_guard lock(s->mutex);
        const auto self = std::this_thread::get_id();
        if ((s->run && self == s->parent_worker_id) ||
            std::any_of(s->children.begin(), s->children.end(),
                        [&](const auto &c) { return !c->done && c->worker_id == self; })) {
            return error(ErrorCode::InvalidState, "subagent close requires an external owner");
        }
    }
    const std::lock_guard serialize(s->close_mutex);
    s->stop("owner-close");
    {
        std::unique_lock lock(s->mutex);
        if (!s->cv.wait_for(lock, std::max(timeout, std::chrono::milliseconds{0}), [&] {
                return !s->run && std::all_of(s->children.begin(), s->children.end(),
                                              [](const auto &c) { return c->done; });
            }))
            return error(ErrorCode::DeadlineExceeded,
                         "subagent close is waiting for cooperative execution cleanup");
    }
    if (s->parent_worker && s->parent_worker->started())
        s->parent_worker->stop();
    for (const auto &child : s->children)
        if (child->worker && child->worker->started())
            child->worker->stop();
    const std::lock_guard lock(s->mutex);
    s->closed = true;
    if (s->parent_result.valid()) {
        if (const auto &result = s->parent_result.get(); !result)
            return result.error();
    }
    if (s->audit_error)
        return *s->audit_error;
    return {};
}

Result<void> SubagentCoordinator::State::mark_continuation_used(std::size_t item_count) {
    std::lock_guard lock(mutex);
    if (item_count != continuation_batch.size())
        return error(ErrorCode::InvalidState, "continuation batch changed before request assembly");
    for (const auto &child : continuation_batch) {
        if (!child || !child->snapshot.claimed)
            return error(ErrorCode::InvalidState, "continuation result was not claimed");
        child->snapshot.used_for_judgment = true;
        if (auto stored = emit("SubagentResultUsedForJudgment", &child->snapshot); !stored) {
            child->snapshot.used_for_judgment = false;
            audit_error = stored.error();
            return stored.error();
        }
    }
    continuation_batch.clear();
    return {};
}
} // namespace mira
