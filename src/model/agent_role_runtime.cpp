#include <mira/agent_role_runtime.hpp>
#include <mira/json.hpp>
#include <mira/text_segmentation.hpp>

#include <kairo/executor.hpp>

#include <algorithm>
#include <condition_variable>
#include <utility>

#include "subagent_support.hpp"
#include "tool_discovery.hpp"

namespace mira {
namespace {

Error role_error(ErrorCode code, std::string message) {
    Error error;
    error.code = code;
    error.domain = "mira.agent_role_runtime";
    error.safe_message = std::move(message);
    return error;
}

std::string bounded_summary(std::string_view value) {
    return std::string(truncate_utf8(value, 4096));
}

} // namespace

AgentRoleRuntime::AgentRoleRuntime(kairo::Executor &executor, RuntimeId runtime_id,
                                   AgentRoleRuntimeConfig config)
    : executor_(executor), runtime_id_(runtime_id), event_session_(SessionId::generate()),
      events_(std::move(config.events)), outward_session_(SessionId::generate()),
      outward_task_(TaskId::generate()), decision_task_(TaskId::generate()) {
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

    conversation_ = std::move(loop_config.conversation);
    tools_ = std::move(loop_config.tools);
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

const AgentRoleRuntime::Entry *AgentRoleRuntime::find_entry(
    AgentRole role, const std::string &input_id) const {
    const auto &context = role == AgentRole::Outward ? outward_context_ : decision_context_;
    const auto found = std::find_if(context.rbegin(), context.rend(), [&](const Entry &entry) {
        return entry.id == input_id;
    });
    return found == context.rend() ? nullptr : &*found;
}

Result<ExternalAgentReceipt>
AgentRoleRuntime::accept_external(ExternalAgentMessage message, const OperationContext &context) {
    if (message.input_id.empty() || message.content.empty())
        return role_error(ErrorCode::InvalidArgument, "external message id and content are required");
    std::lock_guard lock(mutex_);
    if (closed_)
        return role_error(ErrorCode::InvalidState, "agent role runtime is closed");

    const auto sequence = outward_context_.size() + 1;
    const auto id = message.input_id;
    const auto content_bytes = message.content.size();
    if (auto event = append_event(
            "MiraAgentRoleExternalAccepted",
            JsonValue::Object{{"role", "outward"}, {"input_id", id},
                              {"sequence", static_cast<std::int64_t>(sequence)},
                              {"content_bytes", static_cast<std::int64_t>(content_bytes)}},
            context);
        !event)
        return event.error();

    outward_context_.push_back({id, std::move(message.content)});

    // Admission does not wake the decision role or start a model turn. The
    // outward role must explicitly advance and explicitly offer relevant facts.
    return ExternalAgentReceipt{id, AgentRole::Outward, sequence, false};
}

Result<void> AgentRoleRuntime::offer_to_decision(DecisionAgentSignal signal,
                                                 const OperationContext &context) {
    if (signal.input_id.empty() || signal.summary.empty())
        return role_error(ErrorCode::InvalidArgument,
                          "decision signal id and summary are required");
    std::lock_guard lock(mutex_);
    if (closed_)
        return role_error(ErrorCode::InvalidState, "agent role runtime is closed");
    const auto sequence = decision_context_.size() + 1;
    if (auto logged =
            append_event("MiraAgentRoleDecisionOffered",
                         JsonValue::Object{{"source_role", "outward"},
                                           {"target_role", "decision"},
                                           {"input_id", signal.input_id},
                                           {"sequence", static_cast<std::int64_t>(sequence)}},
                         context);
        !logged)
        return logged.error();
    decision_context_.push_back({std::move(signal.input_id), bounded_summary(signal.summary)});
    return {};
}

Result<std::shared_future<Result<ConversationLoopResult>>>
AgentRoleRuntime::advance_outward(std::string input_id, const OperationContext &context,
                                  std::shared_ptr<TaskAgentRuntime> tasks) {
    return advance(AgentRole::Outward, std::move(input_id), context, std::move(tasks));
}

Result<std::shared_future<Result<ConversationLoopResult>>>
AgentRoleRuntime::advance_decision(std::string input_id, const OperationContext &context,
                                   std::shared_ptr<TaskAgentRuntime> tasks) {
    return advance(AgentRole::Decision, std::move(input_id), context, std::move(tasks));
}

Result<std::shared_future<Result<ConversationLoopResult>>>
AgentRoleRuntime::advance(AgentRole role, std::string input_id, const OperationContext &context,
                          std::shared_ptr<TaskAgentRuntime> tasks) {
    if (input_id.empty())
        return role_error(ErrorCode::InvalidArgument, "role loop input id is required");
    auto tools = tasks ? ToolDiscovery::role_view(tools_.get()) : tools_;
    if (tasks) {
        BuiltinToolSpec message;
        message.wire_name = "send_message";
        message.description = "Send a message to an existing task_id. Acceptance is not a reply.";
        message.has_side_effects = true;
        message.parameters_schema = JsonSchema{parse_json(R"({"type":"object","properties":{
            "recipient":{"type":"string","minLength":1},"content":{"type":"string","minLength":1}},
            "required":["recipient","content"],"additionalProperties":false})")
                                                   .value()};
        auto added =
            tools->register_tool(std::move(message), [tasks, role](const JsonValue &args,
                                                                   const OperationContext &caller) {
                return tasks->send_message(role, args, caller);
            });
        if (!added)
            return added.error();
    }
    if (tasks && role == AgentRole::Decision) {
        BuiltinToolSpec spec;
        spec.wire_name = "create_task";
        spec.description = "Start a new independent task. Returns its task_id, not its outcome.";
        spec.has_side_effects = true;
        spec.parameters_schema = JsonSchema{parse_json(R"({"type":"object","properties":{
            "goal":{"type":"string","minLength":1},
            "constraints":{"type":"array","items":{"type":"string"}}},
            "required":["goal"],"additionalProperties":false})")
                                                .value()};
        auto added = tools->register_tool(
            std::move(spec),
            [tasks = std::move(tasks)](const JsonValue &args, const OperationContext &caller) {
                return tasks->create_task(args, caller);
            });
        if (!added)
            return added.error();
    }

    std::lock_guard lock(mutex_);
    if (closed_)
        return role_error(ErrorCode::InvalidState, "agent role runtime is closed");
    if (!gateway_)
        return role_error(ErrorCode::InvalidState, "agent role loops are not configured");

    auto &active = role == AgentRole::Outward ? outward_active_ : decision_active_;
    if (active.turn)
        return role_error(ErrorCode::AlreadyExists, "role loop is already running");
    const auto *entry = find_entry(role, input_id);
    if (!entry)
        return role_error(ErrorCode::NotFound, "role loop input was not admitted");
    if (!gateway_->router().find(loop_profile_))
        return role_error(ErrorCode::InvalidState, "role loop model profile is unavailable");

    // A cleared turn means the worker has released the role lock for the last
    // time. Join without reopening admission between the busy check and start.
    if (active.worker)
        active.worker->stop();
    auto &turn = active.turn.emplace();
    turn.tools = std::move(tools);
    turn.input_id = std::move(input_id);
    turn.content = entry->content;
    auto &spec = turn.spec;
    spec.task_id = role == AgentRole::Outward ? outward_task_ : decision_task_;
    spec.session_id = role == AgentRole::Outward ? outward_session_ : event_session_;
    spec.profile_id = loop_profile_;
    spec.role = role;
    spec.goal = role == AgentRole::Outward ? "Handle the external interaction" :
                                              "Maintain Mira's internal decision state";
    turn.context = context;
    turn.context.session = spec.session_id;
    turn.context.task = spec.task_id;
    turn.context.operation = OperationId::generate();
    turn.context.started_at = Timestamp::now();

    // stop() joins the worker, but Kairo keeps its name and callback until
    // shutdown. Register once per role, never once per external message.
    kairo::ExecutorResult start;
    if (active.worker) {
        start = executor_.start_blocking_io_worker(active.worker->name());
    } else {
        kairo::BlockingWorkerSpec worker;
        worker.name = "mira-role-" + agent_role_name(role) + "-" + runtime_id_.to_string();
        worker.config.thread_name = worker.name;
        // Do not wait for readiness under the admission lock; the future reports completion.
        worker.config.startup_timeout = std::chrono::milliseconds::zero();
        worker.worker = std::make_unique<subagent_support::Worker>(
            [this, &active](kairo::StopToken stop) { run_turn(active, stop); }, [] {});
        auto handle = executor_.start_worker(std::move(worker));
        start = handle.start_result();
        if (start.ok)
            active.worker = std::make_unique<kairo::WorkerHandle>(std::move(handle));
    }
    if (!start.ok) {
        const auto task = spec.task_id;
        auto rejected_id = std::move(turn.input_id);
        active.turn.reset();
        auto failure = role_error(ErrorCode::ResourceExhausted,
                                  "Executor rejected role loop: " + start.message);
        if (auto logged = append_event("MiraAgentRoleLoopRejected",
                                       JsonValue::Object{{"role", agent_role_name(role)},
                                                         {"input_id", rejected_id},
                                                         {"reason", failure.safe_message}},
                                       context, task);
            !logged)
            return logged.error();
        return failure;
    }
    return turn.promise.get_future().share();
}

void AgentRoleRuntime::run_turn(ActiveRoleLoop &active, kairo::StopToken stop) {
    std::unique_lock lock(mutex_);
    active.worker_id = std::this_thread::get_id();
    auto &turn = *active.turn;
    lock.unlock();

    auto &context = turn.context;
    Result<ConversationLoopResult> result{
        role_error(ErrorCode::Internal, "role conversation failed")};
    try {
        context.cancellation_requested = [stop,
                                          inherited = std::move(context.cancellation_requested)] {
            return stop.stop_requested() || (inherited && inherited());
        };
        // The timeline belongs to the role. The inbox belongs to just this
        // run, even when cancellation or expiry precedes its first drain.
        ConversationLoop loop(*gateway_, conversation_);
        loop.set_event_store(events_, runtime_id_, event_session_);
        loop.set_tool_registry(turn.tools);
        if (auto queued = loop.enqueue_user_message(std::move(turn.content)); queued)
            result = loop.run(turn.spec, context);
        else
            result = queued.error();
    } catch (...) {
        result = role_error(ErrorCode::Internal, "role conversation raised an exception");
    }

    const bool cancelled = context.cancelled();
    lock.lock();
    // Serialize settlement with cancellation. A late success cannot authorize
    // more work, but cancellation cannot undo an already executed tool either.
    if ((cancelled || stop.stop_requested()) &&
        (!result || result.value().outcome != ConversationOutcome::Cancelled)) {
        ConversationLoopResult discarded;
        discarded.outcome = ConversationOutcome::Cancelled;
        discarded.safe_summary = "role conversation cancelled";
        if (result)
            discarded.tool_executions = result.value().tool_executions;
        result = std::move(discarded);
    }
    // The outcome is fixed. Keep the slot occupied until publication, but do
    // not hold the role lock across event-store I/O.
    lock.unlock();
    try {
        JsonValue::Object payload{
            {"role", agent_role_name(turn.spec.role)},
            {"input_id", turn.input_id},
            {"outcome", result ? conversation_outcome_name(result.value().outcome) : "error"}};
        if (auto logged = append_event("MiraAgentRoleLoopSettled", std::move(payload), context,
                                       turn.spec.task_id);
            !logged)
            result = logged.error();
    } catch (...) {
        result = role_error(ErrorCode::Internal, "role settlement recording raised an exception");
    }
    lock.lock();
    turn.promise.set_value(std::move(result));
    active.worker_id = {};
    active.turn.reset();
    close_cv_.notify_all();
}

Result<void> AgentRoleRuntime::request_cancel() {
    std::lock_guard lock(mutex_);
    if (closed_)
        return role_error(ErrorCode::InvalidState, "agent role runtime is closed");
    if (outward_active_.worker)
        outward_active_.worker->request_stop();
    if (decision_active_.worker)
        decision_active_.worker->request_stop();
    return append_event("MiraAgentRoleStopRequested",
                        JsonValue::Object{{"reason", "cancelled"},
                                          {"outward_running", outward_active_.turn.has_value()},
                                          {"decision_running", decision_active_.turn.has_value()}},
                        {});
}

Result<void> AgentRoleRuntime::offer_to_memory(AgentRole source, std::string record_id,
                                               std::string summary,
                                               const OperationContext &context) {
    if (record_id.empty() || summary.empty())
        return role_error(ErrorCode::InvalidArgument, "memory record id and summary are required");
    std::lock_guard lock(mutex_);
    if (closed_)
        return role_error(ErrorCode::InvalidState, "agent role runtime is closed");
    summary = bounded_summary(summary);
    if (auto logged = append_event("MiraAgentRoleMemoryOffered",
                                   JsonValue::Object{{"source_role", agent_role_name(source)},
                                                     {"target_role", "memory"},
                                                     {"summary", summary}},
                                   context);
        !logged)
        return logged.error();
    memory_context_.push_back({std::move(record_id), std::move(summary)});
    return {};
}

AgentRoleContextSnapshot AgentRoleRuntime::context_snapshot(AgentRole role) const {
    std::lock_guard lock(mutex_);
    // Task state belongs to the individual TaskId, not a shared role inbox.
    if (role == AgentRole::Task)
        return {role, 0, {}};
    const auto &context = role == AgentRole::Outward    ? outward_context_
                          : role == AgentRole::Decision ? decision_context_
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
        if (outward_active_.worker_id == self || decision_active_.worker_id == self)
            return role_error(ErrorCode::InvalidState, "role runtime close requires an external owner");
        closed_ = true;
        if (outward_active_.worker)
            outward_active_.worker->request_stop();
        if (decision_active_.worker)
            decision_active_.worker->request_stop();
        if (!close_cv_.wait_for(lock, std::max(timeout, std::chrono::milliseconds::zero()),
                                [&] { return !outward_active_.turn && !decision_active_.turn; }))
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
