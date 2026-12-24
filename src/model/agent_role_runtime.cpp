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
      events_(std::move(config.events)) {
    auto &loop_config = config.loop;
    outward_active_.spec = {TaskId::generate(),
                            SessionId::generate(),
                            0,
                            "Handle the external interaction",
                            loop_config.profile,
                            {},
                            AgentRole::Outward};
    decision_active_.spec = {TaskId::generate(),
                             event_session_,
                             0,
                             "Maintain Mira's internal decision state",
                             loop_config.profile,
                             {},
                             AgentRole::Decision};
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

Result<ExternalAgentReceipt>
AgentRoleRuntime::accept_external(ExternalAgentMessage message, const OperationContext &context,
                                  std::shared_ptr<TaskAgentRuntime> tasks) {
    if (message.input_id.empty() || message.content.empty())
        return role_error(ErrorCode::InvalidArgument, "external message id and content are required");
    auto content = to_json_string(JsonValue{
        JsonValue::Object{{"sender", "external"}, {"content", std::move(message.content)}}});
    auto admitted = receive(AgentRole::Outward, message.input_id, std::move(content), context,
                            std::move(tasks));
    if (!admitted)
        return admitted.error();
    return ExternalAgentReceipt{std::move(message.input_id), admitted.value()};
}

Result<std::shared_ptr<BuiltinToolRegistry>>
AgentRoleRuntime::role_tools(AgentRole role, const std::shared_ptr<TaskAgentRuntime> &tasks) {
    auto tools = ToolDiscovery::role_view(tools_.get());
    BuiltinToolSpec message;
    message.wire_name = "send_message";
    message.description = "Send an internal message to outward or decision";
    if (tasks)
        message.description += " or an existing task_id";
    message.description += ". Acceptance is not a reply or external delivery.";
    message.has_side_effects = true;
    message.parameters_schema = JsonSchema{parse_json(R"({"type":"object","properties":{
        "recipient":{"type":"string","minLength":1},"content":{"type":"string","minLength":1}},
        "required":["recipient","content"],"additionalProperties":false})")
                                               .value()};
    auto registered = tools->register_tool(
        std::move(message),
        [this, tasks, role](const JsonValue &args,
                            const OperationContext &caller) -> Result<JsonValue> {
            const auto &recipient = *args.find("recipient")->as_string();
            auto content = to_json_string(JsonValue{JsonValue::Object{
                {"sender", agent_role_name(role)}, {"content", *args.find("content")}}});
            if (recipient == "outward" || recipient == "decision") {
                const auto target =
                    recipient == "outward" ? AgentRole::Outward : AgentRole::Decision;
                if (auto admitted = receive(target, caller.operation.to_string(),
                                            std::move(content), caller, tasks);
                    !admitted)
                    return admitted.error();
            } else {
                const auto id = TaskId::parse(recipient);
                if (!id || !tasks)
                    return role_error(ErrorCode::InvalidArgument, "unknown message recipient");
                if (caller.cancelled_or_expired(Timestamp::now()))
                    return role_error(caller.cancelled() ? ErrorCode::Cancelled
                                                         : ErrorCode::DeadlineExceeded,
                                      "sender interrupted before message admission");
                if (auto received = tasks->receive(*id, std::move(content)); !received)
                    return received.error();
            }
            return JsonValue{JsonValue::Object{{"accepted", true}}};
        });
    if (!registered)
        return registered.error();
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
            std::move(spec), [tasks](const JsonValue &args, const OperationContext &caller) {
                return tasks->create_task(args, caller);
            });
        if (!added)
            return added.error();
    }

    return tools;
}

Result<std::uint64_t> AgentRoleRuntime::receive(AgentRole role, std::string input_id,
                                                std::string content, const OperationContext &caller,
                                                std::shared_ptr<TaskAgentRuntime> tasks) {
    std::lock_guard lock(mutex_);
    auto &active = role == AgentRole::Outward ? outward_active_ : decision_active_;
    if (closed_ || active.stopping)
        return role_error(ErrorCode::InvalidState, "role is stopping or closed");
    if (active.failure)
        return *active.failure;
    if (caller.cancelled_or_expired(Timestamp::now()))
        return role_error(caller.cancelled() ? ErrorCode::Cancelled : ErrorCode::DeadlineExceeded,
                          "sender interrupted before message admission");
    // This is an attempt, not an acceptance: either the queue or Kairo may refuse it.
    if (auto logged = append_event(
            "MiraAgentRoleMessageOffered",
            JsonValue::Object{{"role", agent_role_name(role)},
                              {"input_id", input_id},
                              {"content_bytes", static_cast<std::int64_t>(content.size())}},
            caller, active.spec.task_id);
        !logged)
        return logged.error();
    if (active.loop) {
        if (auto queued = active.loop->enqueue_user_message(std::move(content)); !queued)
            return queued.error();
        return ++active.sequence;
    }

    auto tools = role_tools(role, tasks);
    if (!tools)
        return tools.error();
    auto config = conversation_;
    config.system_prompt = ConversationSystemPrompt{"Mira: " + agent_role_name(role) + " agent.",
                                                    "mira." + agent_role_name(role) + ".system.v1"};
    auto loop = std::make_unique<ConversationLoop>(*gateway_, std::move(config), &active.history);
    loop->set_event_store(events_, runtime_id_, event_session_);
    loop->set_tool_registry(std::move(tools.value()));
    if (auto queued = loop->enqueue_user_message(std::move(content)); !queued)
        return queued.error();

    // stop() joins the worker, but Kairo keeps its name and callback until
    // shutdown. Register once per role, never once per external message.
    kairo::ExecutorResult start;
    try {
        if (active.worker) {
            active.worker->stop();
            start = executor_.start_blocking_io_worker(active.worker->name());
        } else {
            kairo::BlockingWorkerSpec worker;
            worker.name = "mira-role-" + agent_role_name(role) + "-" + runtime_id_.to_string();
            worker.config.thread_name = worker.name;
            // Do not wait for readiness under the admission lock.
            worker.config.startup_timeout = std::chrono::milliseconds::zero();
            worker.worker = std::make_unique<subagent_support::Worker>(
                [this, &active](kairo::StopToken stop) { run_turn(active, stop); }, [] {});
            auto handle = executor_.start_worker(std::move(worker));
            start = handle.start_result();
            if (start.ok)
                active.worker = std::make_unique<kairo::WorkerHandle>(std::move(handle));
        }
    } catch (...) {
        start.ok = false;
        start.message = "worker submission raised an exception";
    }
    if (!start.ok) {
        auto failure = role_error(ErrorCode::ResourceExhausted,
                                  "Executor rejected role loop: " + start.message);
        if (auto logged = append_event("MiraAgentRoleLoopRejected",
                                       JsonValue::Object{{"role", agent_role_name(role)},
                                                         {"input_id", input_id},
                                                         {"reason", failure.safe_message}},
                                       caller, active.spec.task_id);
            !logged)
            return logged.error();
        return failure;
    }
    active.loop = std::move(loop);
    return ++active.sequence;
}

void AgentRoleRuntime::run_turn(ActiveRoleLoop &active, kairo::StopToken stop) {
    std::unique_lock lock(mutex_);
    active.worker_id = std::this_thread::get_id();
    const auto &spec = active.spec;
    // Delivery ends the sender's ownership. Its deadline and cancellation
    // callback must not become the receiver's execution context.
    auto context = make_control_context();
    context.session = spec.session_id;
    context.task = spec.task_id;
    context.cancellation_requested = [stop] { return stop.stop_requested(); };
    for (;;) {
        const auto before = active.history.size();
        lock.unlock();
        Result<ConversationLoopResult> result{role_error(ErrorCode::Internal, "role loop failed")};
        try {
            result = active.loop->run(spec, context);
        } catch (...) {
            result = role_error(ErrorCode::Internal, "role conversation raised an exception");
        }
        lock.lock();
        const bool cancelled = stop.stop_requested() ||
                               (result && result.value().outcome == ConversationOutcome::Cancelled);
        if (cancelled)
            active.history.resize(before);
        else if (result && result.value().outcome == ConversationOutcome::Answered)
            active.loop->retain_role_output(result.value().answer);
        lock.unlock();
        Result<void> recorded;
        try {
            JsonValue::Object payload{
                {"role", agent_role_name(spec.role)},
                {"outcome", cancelled ? "Cancelled"
                            : result  ? conversation_outcome_name(result.value().outcome)
                                      : "error"},
                {"tool_executions",
                 result ? static_cast<std::int64_t>(result.value().tool_executions) : 0}};
            recorded =
                append_event("MiraAgentRoleLoopSettled", std::move(payload), context, spec.task_id);
        } catch (...) {
            recorded =
                role_error(ErrorCode::Internal, "role settlement recording raised an exception");
        }
        lock.lock();
        if (!recorded)
            active.failure = recorded.error();
        else if (!result)
            active.failure = result.error();
        // A message can arrive even while settlement is being recorded.
        // Publish idle under the same lock as receive(), never between checks.
        if (active.failure || stop.stop_requested() || !active.loop->has_pending_input())
            break;
    }
    active.worker_id = {};
    active.loop.reset();
    active.stopping = false;
    close_cv_.notify_all();
}

Result<void> AgentRoleRuntime::request_cancel() {
    std::lock_guard lock(mutex_);
    if (closed_)
        return role_error(ErrorCode::InvalidState, "agent role runtime is closed");
    for (auto *active : {&outward_active_, &decision_active_}) {
        if (active->loop) {
            active->stopping = true;
            active->worker->request_stop();
        }
    }
    return append_event("MiraAgentRoleStopRequested",
                        JsonValue::Object{{"reason", "cancelled"},
                                          {"outward_running", bool(outward_active_.loop)},
                                          {"decision_running", bool(decision_active_.loop)}},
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
                                [&] { return !outward_active_.loop && !decision_active_.loop; }))
            return role_error(ErrorCode::DeadlineExceeded,
                              "role runtime is waiting for cooperative loop cleanup");
    }
    if (outward_active_.worker && outward_active_.worker->started())
        outward_active_.worker->stop();
    if (decision_active_.worker && decision_active_.worker->started())
        decision_active_.worker->stop();
    if (outward_active_.failure)
        return *outward_active_.failure;
    if (decision_active_.failure)
        return *decision_active_.failure;
    return {};
}

} // namespace mira
