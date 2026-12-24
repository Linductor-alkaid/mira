#include <mira/agent_role_runtime.hpp>
#include <mira/json.hpp>
#include <mira/runtime.hpp>

#include <kairo/executor.hpp>

#include <algorithm>
#include <condition_variable>
#include <utility>

#include "subagent_support.hpp"

namespace mira {
namespace {

Error role_error(ErrorCode code, std::string message) {
    Error error;
    error.code = code;
    error.domain = "mira.agent_role_runtime";
    error.safe_message = std::move(message);
    return error;
}

std::string bounded_summary(std::string value) {
    constexpr std::size_t kMaxSummaryBytes = 4096;
    if (value.size() > kMaxSummaryBytes)
        value.resize(kMaxSummaryBytes);
    return value;
}

[[nodiscard]] std::string role_name(AgentRole role) {
    return agent_role_name(role);
}

} // namespace

AgentRoleRuntime::AgentRoleRuntime(MiraRuntime &runtime, kairo::Executor &executor,
                                   RuntimeId runtime_id, AgentRoleRuntimeConfig config)
    : runtime_(runtime), executor_(executor), runtime_id_(runtime_id),
      event_session_(SessionId::generate()), events_(std::move(config.events)),
      outward_session_(SessionId::generate()), outward_task_(TaskId::generate()),
      decision_task_(TaskId::generate()) {
    if (!config.loop)
        return;

    auto loop_config = std::move(*config.loop);
    loop_profile_ = loop_config.profile;
    gateway_ = std::make_unique<ModelGateway>(executor_, std::move(loop_config.router),
                                              std::move(loop_config.gateway_artifacts),
                                              std::move(loop_config.prices),
                                              std::move(loop_config.gateway_config));
    for (const auto &provider : loop_config.providers)
        gateway_->register_provider(provider);
    gateway_->set_event_store(events_, runtime_id_, event_session_);

    outward_loop_ = std::make_shared<ConversationLoop>(*gateway_, loop_config.conversation);
    decision_loop_ = std::make_shared<ConversationLoop>(*gateway_, loop_config.conversation);
    outward_loop_->set_event_store(events_, runtime_id_, event_session_);
    decision_loop_->set_event_store(events_, runtime_id_, event_session_);
    if (loop_config.tools) {
        outward_loop_->set_tool_registry(loop_config.tools);
        decision_loop_->set_tool_registry(loop_config.tools);
    }
}

AgentRoleRuntime::~AgentRoleRuntime() {
    (void)close(std::chrono::seconds(5));
}

Result<void> AgentRoleRuntime::append_event(std::string type, JsonValue payload,
                                            const OperationContext &context,
                                            std::optional<TaskId> task) {
    if (!events_)
        return role_error(ErrorCode::InvalidState, "agent role runtime has no event store");
    AppendRequest request;
    request.event_id = EventId::generate();
    request.runtime_id = runtime_id_;
    request.session_id = event_session_;
    request.task_id = task ? task : context.task;
    request.payload = {std::move(type), to_json_string(payload), EventClass::State};
    request.required = Durability::ProcessCrash;
    auto appended = events_->append(request);
    if (!appended)
        return appended.error();
    return {};
}

Result<void> AgentRoleRuntime::append_entry(AgentRole role, Entry entry) {
    auto &context = role == AgentRole::Outward       ? outward_context_
                    : role == AgentRole::Decision    ? decision_context_
                    : role == AgentRole::Task        ? task_context_
                                                       : memory_context_;
    context.push_back(std::move(entry));
    return {};
}

const AgentRoleRuntime::Entry *AgentRoleRuntime::find_entry(
    AgentRole role, const std::string &input_id) const {
    const auto &context = role == AgentRole::Outward ? outward_context_ : decision_context_;
    const auto found = std::find_if(context.rbegin(), context.rend(), [&](const Entry &entry) {
        return entry.id == input_id;
    });
    return found == context.rend() ? nullptr : &*found;
}

Result<AgentRoleRuntime::ActiveRoleLoop *> AgentRoleRuntime::active_loop(AgentRole role) {
    if (role == AgentRole::Outward)
        return &outward_active_;
    if (role == AgentRole::Decision)
        return &decision_active_;
    return role_error(ErrorCode::InvalidArgument, "only outward and decision roles have loops");
}

Result<ExternalAgentReceipt>
AgentRoleRuntime::accept_external(ExternalAgentMessage message, const OperationContext &context) {
    if (message.input_id.empty() || message.content.empty())
        return role_error(ErrorCode::InvalidArgument, "external message id and content are required");
    std::lock_guard lock(mutex_);
    if (closed_)
        return role_error(ErrorCode::InvalidState, "agent role runtime is closed");

    const auto sequence = ++outward_sequence_;
    const auto id = message.input_id;
    const auto content_bytes = message.content.size();
    const auto summary = bounded_summary(message.content);
    if (auto appended = append_entry(
            AgentRole::Outward,
            Entry{id, AgentRole::Outward, summary, std::move(message.content), sequence});
        !appended)
        return appended.error();
    if (auto event = append_event(
            "MiraAgentRoleExternalAccepted",
            JsonValue::Object{{"role", "outward"}, {"input_id", id},
                              {"sequence", static_cast<std::int64_t>(sequence)},
                              {"content_bytes", static_cast<std::int64_t>(content_bytes)}},
            context);
        !event)
        return event.error();

    // Admission does not wake the decision role or start a model turn. The
    // outward role must explicitly advance and explicitly offer relevant facts.
    return ExternalAgentReceipt{id, AgentRole::Outward, sequence, false};
}

Result<void> AgentRoleRuntime::offer_to_decision(DecisionAgentSignal signal,
                                                 const OperationContext &context) {
    if (signal.input_id.empty() || signal.summary.empty())
        return role_error(ErrorCode::InvalidArgument, "decision signal id and summary are required");
    std::lock_guard lock(mutex_);
    if (closed_)
        return role_error(ErrorCode::InvalidState, "agent role runtime is closed");
    const auto sequence = ++handoff_sequence_;
    if (auto appended = append_entry(
            AgentRole::Decision,
            Entry{signal.input_id, AgentRole::Outward, bounded_summary(signal.summary),
                  bounded_summary(signal.summary), sequence});
        !appended)
        return appended.error();
    return append_event(
        "MiraAgentRoleDecisionOffered",
        JsonValue::Object{{"source_role", "outward"}, {"target_role", "decision"},
                          {"input_id", signal.input_id},
                          {"sequence", static_cast<std::int64_t>(sequence)}},
        context);
}

Result<std::shared_future<Result<ConversationLoopResult>>>
AgentRoleRuntime::advance_outward(std::string input_id, const OperationContext &context) {
    return advance(AgentRole::Outward, std::move(input_id), context);
}

Result<std::shared_future<Result<ConversationLoopResult>>>
AgentRoleRuntime::advance_decision(std::string input_id, const OperationContext &context) {
    return advance(AgentRole::Decision, std::move(input_id), context);
}

Result<std::shared_future<Result<ConversationLoopResult>>>
AgentRoleRuntime::advance(AgentRole role, std::string input_id, const OperationContext &context) {
    if (input_id.empty())
        return role_error(ErrorCode::InvalidArgument, "role loop input id is required");

    std::unique_lock lock(mutex_);
    if (closed_)
        return role_error(ErrorCode::InvalidState, "agent role runtime is closed");
    if (human_takeover_)
        return role_error(ErrorCode::InvalidState,
                          "agent role runtime is under human takeover");
    if (!gateway_)
        return role_error(ErrorCode::InvalidState, "agent role loops are not configured");

    auto active = active_loop(role);
    if (!active)
        return active.error();
    if (active.value()->running)
        return role_error(ErrorCode::AlreadyExists, "role loop is already running");
    // A completed blocking worker still owns its Executor slot until its
    // handle is stopped. Retire it before starting the next explicit turn.
    auto retired_worker = std::move(active.value()->worker);
    lock.unlock();
    if (retired_worker && retired_worker->started())
        retired_worker->stop();
    lock.lock();
    if (closed_)
        return role_error(ErrorCode::InvalidState, "agent role runtime is closed");

    const auto *entry = find_entry(role, input_id);
    if (!entry)
        return role_error(ErrorCode::NotFound, "role loop input was not admitted");

    const auto loop = role == AgentRole::Outward ? outward_loop_ : decision_loop_;
    if (!loop)
        return role_error(ErrorCode::InvalidState, "role loop is not configured");
    if (auto queued = loop->enqueue_user_message(entry->content); !queued)
        return queued.error();

    const auto profile = gateway_->router().find(loop_profile_);
    if (!profile)
        return role_error(ErrorCode::InvalidState, "role loop model profile is unavailable");

    AgentLoopSpec spec;
    spec.task_id = role == AgentRole::Outward ? outward_task_ : decision_task_;
    spec.session_id = role == AgentRole::Outward ? outward_session_ : event_session_;
    spec.profile_id = profile->id;
    spec.role = role;
    spec.goal = role == AgentRole::Outward ? "Handle the external interaction" :
                                              "Maintain Mira's internal decision state";

    OperationContext run_context = context;
    run_context.session = spec.session_id;
    run_context.task = spec.task_id;
    run_context.operation = OperationId::generate();
    run_context.started_at = Timestamp::now();
    const auto inherited = context.cancellation_requested;
    const auto generation = ++active.value()->generation;

    auto promise = std::make_shared<std::promise<Result<ConversationLoopResult>>>();
    active.value()->result = promise->get_future().share();
    active.value()->running = true;
    active.value()->worker_id = {};
    const auto events = events_;
    const auto runtime_id = runtime_id_;
    const auto input = input_id;
    auto *active_state = active.value();
    const auto worker_role = role;

    kairo::BlockingWorkerSpec worker;
    worker.name = std::string("mira-role-") + role_name(role) + "-" + input_id;
    worker.config.thread_name = worker.name;
    worker.worker = std::make_unique<subagent_support::Worker>(
        [this, active_state, loop, spec, run_context, inherited, promise, events, runtime_id,
         input, worker_role, generation](kairo::StopToken stop) mutable {
            {
                std::lock_guard guard(mutex_);
                active_state->worker_id = std::this_thread::get_id();
            }
            auto execution_context = run_context;
            execution_context.cancellation_requested = [stop, inherited] {
                return stop.stop_requested() || (inherited && inherited());
            };
            Result<ConversationLoopResult> result{
                role_error(ErrorCode::Internal, "role conversation failed")};
            try {
                result = loop->run(spec, execution_context);
            } catch (...) {
                result = role_error(ErrorCode::Internal, "role conversation raised an exception");
            }
            // A provider may return after stop was requested. Such a late
            // answer is not allowed to become an actionable role result.
            if (stop.stop_requested() || (inherited && inherited())) {
                ConversationLoopResult cancelled;
                cancelled.outcome = ConversationOutcome::Cancelled;
                cancelled.safe_summary = "role conversation cancelled";
                result = std::move(cancelled);
            }
            {
                std::lock_guard guard(mutex_);
                if (active_state->generation == generation) {
                    active_state->running = false;
                    active_state->worker_id = {};
                }
            }
            if (events) {
                JsonValue::Object payload{{"role", role_name(worker_role)},
                                          {"input_id", input},
                                          {"outcome", result ? conversation_outcome_name(
                                                                     result.value().outcome)
                                                               : "error"}};
                AppendRequest request;
                request.event_id = EventId::generate();
                request.runtime_id = runtime_id;
                request.session_id = event_session_;
                request.task_id = spec.task_id;
                request.payload = {"MiraAgentRoleLoopSettled", to_json_string(payload),
                                   EventClass::State};
                request.required = Durability::ProcessCrash;
                (void)events->append(request);
            }
            promise->set_value(std::move(result));
            close_cv_.notify_all();
        },
        [] {});

    auto handle = executor_.start_worker(std::move(worker));
    if (!handle.started()) {
        active_state->running = false;
        active_state->worker_id = {};
        auto failure = role_error(ErrorCode::ResourceExhausted,
                                  std::string("Executor rejected role loop: ") +
                                      handle.start_result().message);
        (void)append_event("MiraAgentRoleLoopRejected",
                           JsonValue::Object{{"role", role_name(role)},
                                             {"input_id", input_id},
                                             {"reason", failure.safe_message}},
                           context, spec.task_id);
        promise->set_value(failure);
        close_cv_.notify_all();
        return failure;
    }
    active_state->worker = std::make_unique<kairo::WorkerHandle>(std::move(handle));
    return active_state->result;
}

Result<void> AgentRoleRuntime::stop_active_locked(const char *reason) {
    if (closed_)
        return role_error(ErrorCode::InvalidState, "agent role runtime is closed");
    if (outward_active_.worker)
        outward_active_.worker->request_stop();
    if (decision_active_.worker)
        decision_active_.worker->request_stop();
    return append_event(
        "MiraAgentRoleStopRequested",
        JsonValue::Object{{"reason", reason}, {"outward_running", outward_active_.running},
                          {"decision_running", decision_active_.running}},
        {});
}

Result<void> AgentRoleRuntime::request_cancel() {
    std::lock_guard lock(mutex_);
    return stop_active_locked("cancelled");
}

Result<void> AgentRoleRuntime::request_human_takeover() {
    std::lock_guard lock(mutex_);
    if (closed_)
        return role_error(ErrorCode::InvalidState, "agent role runtime is closed");
    human_takeover_ = true;
    return stop_active_locked("human-takeover");
}

Result<void> AgentRoleRuntime::release_human_takeover() {
    std::lock_guard lock(mutex_);
    if (closed_)
        return role_error(ErrorCode::InvalidState, "agent role runtime is closed");
    if (!human_takeover_)
        return {};
    human_takeover_ = false;
    return append_event("MiraAgentRoleTakeoverReleased",
                        JsonValue::Object{{"role_runtime", "mira"}}, {});
}

Result<TaskAgentActivation>
AgentRoleRuntime::dispatch_decision_task(TaskAgentActivationRequest request) {
    if (request.task.is_nil())
        return role_error(ErrorCode::InvalidArgument, "decision task ID must not be nil");
    request.trigger = TaskAgentTrigger::Decision;
    auto activated = runtime_.activate_task_agent(std::move(request));
    if (!activated)
        return activated.error();
    std::lock_guard lock(mutex_);
    if (closed_)
        return role_error(ErrorCode::InvalidState, "agent role runtime is closed");
    task_context_.push_back(
        Entry{activated.value().task.to_string(), AgentRole::Decision, "decision-dispatched", {}, 0});
    return activated;
}

Result<void> AgentRoleRuntime::offer_to_memory(AgentRole source, std::string record_id,
                                               std::string summary,
                                               const OperationContext &context) {
    if (record_id.empty() || summary.empty())
        return role_error(ErrorCode::InvalidArgument, "memory record id and summary are required");
    std::lock_guard lock(mutex_);
    if (closed_)
        return role_error(ErrorCode::InvalidState, "agent role runtime is closed");
    summary = bounded_summary(std::move(summary));
    if (auto appended = append_entry(
            AgentRole::Memory,
            Entry{std::move(record_id), source, summary, {}, 0});
        !appended)
        return appended.error();
    return append_event(
        "MiraAgentRoleMemoryOffered",
        JsonValue::Object{{"source_role", agent_role_name(source)},
                          {"target_role", "memory"}, {"summary", summary}},
        context);
}

AgentRoleContextSnapshot AgentRoleRuntime::context_snapshot(AgentRole role) const {
    std::lock_guard lock(mutex_);
    const auto &context = role == AgentRole::Outward       ? outward_context_
                          : role == AgentRole::Decision    ? decision_context_
                          : role == AgentRole::Task        ? task_context_
                                                             : memory_context_;
    AgentRoleContextSnapshot snapshot;
    snapshot.role = role;
    snapshot.message_count = context.size();
    snapshot.message_ids.reserve(context.size());
    for (const auto &entry : context)
        snapshot.message_ids.push_back(entry.id);
    return snapshot;
}

Result<void> AgentRoleRuntime::close(std::chrono::milliseconds timeout) {
    const std::lock_guard serialize(close_mutex_);
    {
        std::unique_lock lock(mutex_);
        const auto self = std::this_thread::get_id();
        if ((outward_active_.running && outward_active_.worker_id == self) ||
            (decision_active_.running && decision_active_.worker_id == self))
            return role_error(ErrorCode::InvalidState, "role runtime close requires an external owner");
        closed_ = true;
        if (outward_active_.worker)
            outward_active_.worker->request_stop();
        if (decision_active_.worker)
            decision_active_.worker->request_stop();
        if (!close_cv_.wait_for(lock, std::max(timeout, std::chrono::milliseconds::zero()), [&] {
                return !outward_active_.running && !decision_active_.running;
            }))
            return role_error(ErrorCode::DeadlineExceeded,
                              "role runtime is waiting for cooperative loop cleanup");
    }
    if (outward_active_.worker && outward_active_.worker->started())
        outward_active_.worker->stop();
    if (decision_active_.worker && decision_active_.worker->started())
        decision_active_.worker->stop();
    return {};
}

} // namespace mira
