#include <mira/action_journal_internal.hpp>
#include <mira/agent_role_runtime.hpp>
#include <mira/content_markers.hpp>
#include <mira/runtime.hpp>
#include <mira/subagent.hpp>
#include <mira/task_agent_runtime.hpp>
#include <mira/tool_executor.hpp>

#include <kairo/blocking_io.hpp>
#include <kairo/executor.hpp>

#include <optional>
#include <set>
#include <thread>
#include <utility>
#include <vector>

#include "tool_discovery.hpp"

namespace mira {
namespace {

Error make_task_agent_error(ErrorCode code, std::string message, bool retryable = false) {
    Error error;
    error.retryable = retryable;
    error.code = code;
    error.domain = "mira.task_agent_runtime";
    error.safe_message = std::move(message);
    return error;
}

class TaskInputLease final : public IActionDispatchLease {
  public:
    TaskInputLease(std::unique_lock<std::mutex> reservation, TaskId task, std::uint64_t epoch)
        : reservation_(std::move(reservation)), task_(task), epoch_(epoch) {}

    Result<void> validate(const ActionIntent &intent, const OperationContext &) override {
        if (intent.task_id != task_ || intent.task_epoch != epoch_)
            return make_task_agent_error(ErrorCode::InvalidState,
                                         "input belongs to another task execution");
        return {};
    }

  private:
    std::unique_lock<std::mutex> reservation_;
    TaskId task_;
    std::uint64_t epoch_;
};

// Only durable goals need a handoff. Store instructions once, separate from the
// event journal; later attempts reference their predecessor rather than copying it.
Result<void> bind_work(const TaskAgentRuntimeConfig &config, RuntimeId runtime,
                       const GoalVersion &goal, const AgentLoopSpec &spec,
                       std::optional<TaskId> prior) {
    JsonValue::Object binding{{"session", spec.session_id.to_string()}};
    goal.append_to(binding);
    if (prior)
        binding.emplace_back("prior", prior->to_string());
    else {
        JsonValue::Array constraints;
        for (const auto &constraint : spec.constraints)
            constraints.emplace_back(constraint);
        auto body = to_json_string(
            JsonValue::Object{{"goal", spec.goal}, {"constraints", std::move(constraints)}});
        ArtifactWriteSpec write;
        write.media_type = "application/json";
        write.encoding = ArtifactEncoding::Utf8;
        write.sensitivity = Sensitivity::Sensitive;
        write.content_schema = {1, 0};
        auto writer = config.artifacts->begin(write);
        if (!writer)
            return writer.error();
        if (auto written = writer.value().write(body.data(), body.size()); !written)
            return written.error();
        auto original = config.artifacts->commit(writer.value());
        if (!original)
            return original.error();
        binding.emplace_back("instructions", json_artifact_reference(original.value()));
    }
    auto stored = config.events->append(
        {EventId::generate(),
         runtime,
         agent_role_session(runtime),
         spec.task_id,
         {"MiraGoalTaskStarted", to_json_string(JsonValue{std::move(binding)}),
          EventClass::Critical}});
    if (!stored)
        return stored.error();
    return {};
}

// Read the original execution's evidence, never dispatch an old action or tool call.
Result<void> restore_work(const TaskAgentRuntimeConfig &config, RuntimeId runtime,
                          const GoalVersion &goal, TaskId prior, TaskSpec &spec,
                          std::vector<std::string> &evidence) {
    const auto invalid =
        make_task_agent_error(ErrorCode::DataLoss, "goal task evidence missing or inconsistent");
    std::vector<std::pair<TaskId, SessionId>> attempts;
    std::set<TaskId> seen;
    for (;;) {
        if (!seen.insert(prior).second)
            return invalid;
        EventSliceQuery lookup;
        lookup.session_id = agent_role_session(runtime);
        lookup.task_id = prior;
        lookup.event_type = "MiraGoalTaskStarted";
        auto saved = config.events->read_slice(lookup);
        while (saved && saved.value().events.empty() && saved.value().has_more) {
            lookup.after_sequence = saved.value().scanned_through;
            lookup.through_sequence = saved.value().snapshot_through;
            saved = config.events->read_slice(lookup);
        }
        if (!saved)
            return saved.error();
        if (saved.value().events.empty() || saved.value().events.front().runtime_id != runtime)
            return invalid;
        auto data = parse_json(saved.value().events.front().payload.data);
        if (!data)
            return invalid;
        const auto &binding = data.value();
        const auto *session = binding.find("session");
        if (GoalVersion::parse(binding) != goal || !session || !session->as_string())
            return invalid;
        auto sid = SessionId::parse(*session->as_string());
        if (!sid)
            return invalid;
        attempts.emplace_back(prior, *sid);
        if (const auto *parent = binding.find("prior")) {
            auto previous =
                parent->as_string() ? TaskId::parse(*parent->as_string()) : std::nullopt;
            if (!previous)
                return invalid;
            prior = *previous;
            continue;
        }
        const auto *ref = binding.find("instructions");
        const auto descriptor = ref ? sensitive_json_artifact(*ref) : std::nullopt;
        if (!descriptor)
            return invalid;
        auto reader = config.artifacts->open(*descriptor);
        if (!reader)
            return reader.error();
        const auto &bytes = reader.value().bytes();
        auto body = parse_json({reinterpret_cast<const char *>(bytes.data()), bytes.size()});
        const auto *title = body ? body.value().find("goal") : nullptr,
                   *constraints = body ? body.value().find("constraints") : nullptr;
        if (!title || !title->as_string() || !constraints || !constraints->as_array())
            return invalid;
        spec.goal = *title->as_string();
        for (const auto &item : *constraints->as_array()) {
            if (!item.as_string())
                return invalid;
            spec.user_constraints.push_back(*item.as_string());
        }
        break;
    }
    for (auto it = attempts.rbegin(); it != attempts.rend(); ++it) {
        EventQuery query{it->second, {}, 128};
        for (;;) {
            auto page = config.events->read(query);
            if (!page)
                return page.error();
            for (const auto &event : page.value().events) {
                if (event.runtime_id != runtime || event.task_id != it->first)
                    continue;
                const auto &type = event.payload.type;
                JsonValue::Object item{{"prior_task_id", it->first.to_string()}, {"kind", type}};
                if (type == "ActionDispatchStarted" || type == "ActionReceipt" ||
                    type == "ActionExecutionUncertain") {
                    auto action = journal_internal::parse(event.payload.data);
                    if (!action)
                        return invalid;
                    item.emplace_back("action_id", action->action_id.to_string());
                    if (type == "ActionReceipt")
                        item.emplace_back("status", action->suffix);
                } else if (type == "VerificationResult" || type == "ToolExecuted" ||
                           type == "MiraTaskAgentSettled") {
                    auto data = parse_json(event.payload.data);
                    if (!data)
                        return invalid;
                    auto *detail = data.value().find("detail");
                    item.emplace_back("receipt", detail ? *detail : data.value());
                } else if (type == "SubagentSettled") {
                    auto data = parse_json(event.payload.data);
                    if (!data)
                        return invalid;
                    const auto &record = data.value();
                    auto *status = record.find("status");
                    if (!status || *status != JsonValue{"Answered"})
                        continue;
                    auto *id = record.find("artifact_id"), *digest = record.find("artifact_digest"),
                         *size = record.find("artifact_bytes");
                    if (!id || !digest || !size)
                        return invalid;
                    auto ref = sensitive_json_artifact(
                        JsonValue::Object{{"id", *id}, {"digest", *digest}, {"bytes", *size}});
                    if (!ref)
                        return invalid;
                    ref->media_type = "text/plain; charset=utf-8";
                    auto answer = config.artifacts->open(*ref);
                    if (!answer)
                        return answer.error();
                    const auto &bytes = answer.value().bytes();
                    item.emplace_back(
                        "answer",
                        std::string(reinterpret_cast<const char *>(bytes.data()), bytes.size()));
                } else
                    continue;
                evidence.push_back(to_json_string(JsonValue{std::move(item)}));
            }
            if (!page.value().has_more || page.value().events.empty())
                break;
            query.after_sequence = page.value().events.back().session_sequence;
        }
    }
    return {};
}

class TaskWorker final : public kairo::IBlockingIoWorker {
  public:
    TaskWorker(std::function<void(kairo::StopToken)> run, std::function<void()> wakeup)
        : run_(std::move(run)), wakeup_(std::move(wakeup)) {}

    void run(kairo::StopToken stop) override { run_(stop); }
    void wakeup() noexcept override { wakeup_(); }

  private:
    std::function<void(kairo::StopToken)> run_;
    std::function<void()> wakeup_;
};

} // namespace

struct TaskAgentRuntime::TaskExecution final {
    TaskSnapshot task;
    std::optional<GoalVersion> goal;
    AgentLoopSpec spec;
    std::vector<ContextItem> recalled;
    OperationContext context;
    std::shared_ptr<AgentLoop> loop;
    std::shared_ptr<SubagentCoordinator> children;
    std::atomic<bool> cancelled{false};
    std::atomic<bool> settled{false};
    std::optional<kairo::WorkerHandle> worker;
    std::shared_ptr<MemoryAgentService> memory_agent;
    std::optional<MemoryWorkId> memory_work_id;
    std::optional<MemoryScope> memory_scope;
    std::condition_variable lifecycle_cv;
    bool worker_start_finished = false;
    std::thread::id worker_id;
    std::mutex lifecycle_mutex;
};

TaskAgentRuntime::TaskAgentRuntime(MiraRuntime &runtime, kairo::Executor &executor,
                                   RuntimeId runtime_id, TaskAgentRuntimeConfig config)
    : runtime_(runtime), executor_(executor), runtime_id_(runtime_id), config_(std::move(config)) {
    gateway_ = std::make_unique<ModelGateway>(executor_, ModelRouter{}, config_.gateway_artifacts,
                                              config_.prices, config_.gateway_config);
    config_.models->register_with(*gateway_);
    gateway_->set_context_supplier([this](const ModelRequest &request, const OperationContext &) {
        ModelContextSnapshot snapshot;
        const std::lock_guard lock(mutex_);
        if (const auto it = tasks_.find(request.task_id); it != tasks_.end())
            snapshot.candidates = it->second->recalled;
        return Result<ModelContextSnapshot>{std::move(snapshot)};
    });
}

TaskAgentRuntime::~TaskAgentRuntime() {
    std::lock_guard lock(mutex_);
    for (const auto &[id, task] : tasks_)
        task->cancelled.store(true, std::memory_order_release);
}

void TaskAgentRuntime::set_message_sender(InternalMessageSender sender) {
    std::lock_guard lock(mutex_);
    message_sender_ = std::move(sender);
}

Result<std::shared_ptr<BuiltinToolRegistry>>
TaskAgentRuntime::task_tools(TaskId task_id, const std::shared_ptr<AgentModels> &models) {
    auto tools = ToolDiscovery::role_view(config_.tools.get());
    if (auto added = AgentModels::add_tools(*tools, models); !added)
        return added.error();
    BuiltinToolSpec spec;
    spec.wire_name = "send_message";
    spec.description =
        "Send an internal message to outward or decision, immediately or at a wall-clock time. "
        "Use self to wake this task. Acceptance is not a reply or external delivery.";
    spec.has_side_effects = true;
    spec.parameters_schema = JsonSchema{parse_json(R"({"type":"object","properties":{
        "recipient":{"type":"string","minLength":1},
        "content":{"type":"string","minLength":1},
        "send_at_unix_nanos":{"type":"integer","minimum":1}},
        "required":["recipient","content"],"additionalProperties":false})").value()};
    auto registered = tools->register_tool(
        std::move(spec), [this, task_id](const JsonValue &args,
                                         const OperationContext &caller) -> Result<JsonValue> {
            InternalMessageSender sender;
            {
                const std::lock_guard lock(mutex_);
                sender = message_sender_;
            }
            if (!sender)
                return make_task_agent_error(ErrorCode::InvalidState,
                                             "role message sender is not configured");
            std::optional<WallTimePoint> send_at;
            if (const auto *at = args.find("send_at_unix_nanos")) {
                const auto nanos = at->as_integer();
                if (!nanos || *nanos <= 0)
                    return make_task_agent_error(ErrorCode::InvalidArgument,
                                                 "send_at_unix_nanos must be positive");
                send_at = WallTimePoint{std::chrono::nanoseconds{*nanos}};
            }
            auto result = sender(AgentRole::Task, *args.find("recipient")->as_string(),
                                *args.find("content")->as_string(), send_at, caller);
            if (!result)
                return result.error();
            return JsonValue{JsonValue::Object{{"accepted", true},
                                               {"sender_task_id", task_id.to_string()}}};
        });
    if (!registered)
        return registered.error();
    return tools;
}

void TaskAgentRuntime::withdraw(const GoalVersion &goal) {
    const std::lock_guard lock(mutex_);
    for (const auto &[id, work] : tasks_)
        if (work->goal && work->goal->id == goal.id && work->goal->revision == goal.revision)
            work->cancelled.store(true, std::memory_order_release);
}

Result<JsonValue> TaskAgentRuntime::create_task(const JsonValue &arguments,
                                                const OperationContext &decision,
                                                std::optional<GoalVersion> goal) {
    TaskSpec spec{{}, {}, decision.operation};
    std::optional<TaskId> prior;
    std::vector<std::string> evidence;
    if (const auto *resume = arguments.find("resume_task_id")) {
        prior = TaskId::parse(*resume->as_string());
        if (!goal || !prior || !config_.artifacts || arguments.find("goal") ||
            arguments.find("constraints"))
            return make_task_agent_error(ErrorCode::InvalidArgument,
                                         "resume requires a goal version and original task id, not "
                                         "replacement instructions");
        {
            const std::lock_guard lock(mutex_);
            const auto it = tasks_.find(*prior);
            if (it != tasks_.end() && !it->second->settled.load())
                return make_task_agent_error(ErrorCode::InvalidState, "original task still active");
        }
        auto restored = restore_work(config_, runtime_id_, *goal, *prior, spec, evidence);
        if (!restored)
            return restored.error();
    } else {
        const auto *title = arguments.find("goal");
        if (!title || !title->as_string())
            return make_task_agent_error(ErrorCode::InvalidArgument, "task goal required");
        spec.goal = *title->as_string();
        if (const auto *constraints = arguments.find("constraints"))
            for (const auto &item : *constraints->as_array())
                spec.user_constraints.push_back(*item.as_string());
    }
    {
        std::lock_guard lock(mutex_);
        if (closed_)
            return make_task_agent_error(ErrorCode::InvalidState, "task agent runtime is closed");
    }
    if (decision.cancelled_or_expired(Timestamp::now()))
        return make_task_agent_error(decision.cancelled() ? ErrorCode::Cancelled
                                                          : ErrorCode::DeadlineExceeded,
                                     "decision expired before task admission");
    auto submission = runtime_.submit_task(std::move(spec));
    if (!submission)
        return submission.error();

    constexpr auto command_wait = std::chrono::seconds(5);
    const auto id = submission.value().id;
    const auto reject = [&](Error reason) -> Result<JsonValue> {
        auto rejected = runtime_.reject_task_start(id, reason);
        if (!rejected)
            return rejected.error();
        const auto settled = rejected.value().outcome(command_wait);
        if (!settled)
            return settled.error();
        if (settled.value().error)
            return *settled.value().error;
        return reason;
    };
    const auto admitted = submission.value().command.outcome(command_wait);
    if (!admitted)
        return reject(admitted.error());
    if (admitted.value().error)
        return *admitted.value().error;
    if (admitted.value().status != SettlementStatus::Applied || !admitted.value().task)
        return reject(make_task_agent_error(ErrorCode::InvalidState, "task admission not applied"));
    const auto *model = arguments.find("model");
    if (auto started = start(*admitted.value().task, decision,
                             model ? *model->as_string() : std::string_view{}, std::move(goal),
                             prior, std::move(evidence));
        !started)
        return reject(started.error());
    return JsonValue{JsonValue::Object{{"task_id", id.to_string()}}};
}

Result<void> TaskAgentRuntime::start(const TaskSnapshot &task, const OperationContext &decision,
                                     std::string_view model, std::optional<GoalVersion> goal,
                                     std::optional<TaskId> prior,
                                     std::vector<std::string> evidence) {
    if (decision.cancelled_or_expired(Timestamp::now()))
        return make_task_agent_error(decision.cancelled() ? ErrorCode::Cancelled
                                                          : ErrorCode::DeadlineExceeded,
                                     "decision expired before task start");

    auto environment = runtime_.task_environment(task.id);
    if (!environment)
        return environment.error();
    auto models = config_.models->for_task(task.id, model, config_.events, runtime_id_);
    if (!models)
        return models.error();
    auto tools = task_tools(task.id, models.value());
    if (!tools)
        return tools.error();
    OperationContext admission;
    admission.session = task.session_id;
    admission.task = task.id;
    admission.task_epoch = task.epoch;
    admission.operation = OperationId::generate();
    admission.started_at = Timestamp::now();
    if (auto added = BasicToolOperations{config_.basic_tools}.bind(*tools.value(), admission);
        !added)
        return added.error();
    auto claim_result = runtime_.claim_task(admission);
    if (!claim_result)
        return claim_result.error();
    bool claim_committed = true;
    auto execution = std::make_shared<TaskExecution>();
    execution->goal = std::move(goal);
    execution->task = task;
    execution->task.state = TaskState::Observing;
    execution->spec.task_id = task.id;
    execution->spec.session_id = task.session_id;
    execution->spec.task_epoch = task.epoch;
    execution->spec.goal = claim_result.value().goal;
    execution->spec.constraints = claim_result.value().constraints;
    execution->spec.models = std::move(models).value();
    execution->spec.role = AgentRole::Task;
    // Runtime owns the claim. Never extend its life or lock Runtime from an adapter.
    admission.cancellation_requested = [active = claim_result.value().active] {
        return active.expired();
    };
    execution->context = admission;
    const auto settle_start_failure = [&](Error reason) -> Result<void> {
        if (execution->memory_agent && execution->memory_work_id) {
            (void)execution->memory_agent->revoke(task.id);
            (void)execution->memory_agent->release_work(task.id);
            execution->memory_work_id.reset();
            execution->memory_scope.reset();
        }
        if (!claim_committed)
            return reason;
        auto command = reason.code == ErrorCode::Cancelled
                           ? runtime_.cancel_task(task.id)
                           : runtime_.complete_task(task.id, {TaskState::Failed, reason});
        if (!command)
            return command.error();
        auto outcome = command.value().outcome(std::chrono::seconds(5));
        if (!outcome)
            return outcome.error();
        if (outcome.value().error && outcome.value().status == SettlementStatus::Failed)
            return *outcome.value().error;
        claim_committed = false;
        return reason;
    };

    execution->loop = std::make_shared<AgentLoop>(environment.value(), *gateway_);
    execution->loop->set_event_store(config_.events, runtime_id_, task.session_id);
    if (config_.artifacts) {
        execution->children = std::make_shared<SubagentCoordinator>(executor_, task, config_.events,
                                                                    config_.artifacts, runtime_id_);
        if (auto attached = execution->children->attach(
                claim_result.value().active, execution->spec.models->current(), *tools.value(),
                config_.basic_tools, config_.tools);
            !attached)
            return settle_start_failure(attached.error());
        execution->loop->set_children(execution->children);
        execution->loop->set_prior_work(std::move(evidence));
        if (execution->goal) {
            auto recorded =
                bind_work(config_, runtime_id_, *execution->goal, execution->spec, prior);
            if (!recorded)
                return settle_start_failure(recorded.error());
        }
    }
    execution->loop->set_tool_registry(std::move(tools.value()));
    execution->loop->set_action_dispatcher(std::make_shared<JournaledActionDispatcher>(
        runtime_id_, task.session_id, config_.events,
        [this, id = task.id, epoch = task.epoch, env = environment.value()](
            const ActionIntent &,
            const OperationContext &) -> Result<std::unique_ptr<IActionDispatchLease>> {
            if (!env->capabilities().discrete_input)
                return make_task_agent_error(ErrorCode::UnsupportedCapability,
                                             "environment does not support discrete input");
            std::unique_lock reservation(input_mutex_, std::try_to_lock);
            if (!reservation)
                return make_task_agent_error(ErrorCode::Unavailable, "environment input is busy");
            return std::unique_ptr<IActionDispatchLease>(
                std::make_unique<TaskInputLease>(std::move(reservation), id, epoch));
        }));

    if (config_.memory_agent && config_.memory_principal) {
        MemoryWorkBinding binding;
        binding.principal = *config_.memory_principal;
        binding.work = execution->spec;
        binding.scopes = task_memory_scopes(binding.principal, task.id);
        binding.request_current = [this] {
            std::lock_guard guard(mutex_);
            return !closed_;
        };
        if (auto bound = config_.memory_agent->bind(std::move(binding)); !bound)
            return settle_start_failure(bound.error());
        auto work_id = config_.memory_agent->work_id_for(task.id);
        if (!work_id) {
            (void)config_.memory_agent->revoke(task.id);
            (void)config_.memory_agent->release_work(task.id);
            return settle_start_failure(work_id.error());
        }
        execution->memory_agent = config_.memory_agent;
        execution->memory_work_id = work_id.value();
        execution->memory_scope = MemoryScope{MemoryScopeKind::Task, task.id.to_string(),
                                              config_.memory_principal->tenant_id.to_string()};
    }

    std::optional<Error> registration_failure;
    {
        std::lock_guard lock(mutex_);
        if (closed_) {
            registration_failure =
                make_task_agent_error(ErrorCode::InvalidState, "task agent runtime is closed");
        } else if (!tasks_.emplace(task.id, execution).second) {
            registration_failure =
                make_task_agent_error(ErrorCode::AlreadyExists, "task is already running");
        }
    }
    if (registration_failure)
        return settle_start_failure(std::move(*registration_failure));

    kairo::BlockingWorkerSpec worker_spec;
    worker_spec.name = "mira-task-agent-" + task.id.to_string();
    worker_spec.config.thread_name = worker_spec.name;
    worker_spec.config.startup_timeout = std::chrono::milliseconds::zero();
    // Kairo keeps stopped registrations until the external owner shuts down.
    // The task table, not that registration, owns the loop.
    const std::weak_ptr<TaskExecution> weak = execution;
    worker_spec.worker = std::make_unique<TaskWorker>(
        [this, weak](kairo::StopToken stop) {
            if (auto work = weak.lock())
                run_task(work, stop);
        },
        [weak] {
            if (auto work = weak.lock())
                work->cancelled.store(true, std::memory_order_release);
        });
    kairo::WorkerHandle worker;
    try {
        worker = executor_.start_worker(std::move(worker_spec));
    } catch (const std::exception &exception) {
        {
            const std::lock_guard lifecycle_lock(execution->lifecycle_mutex);
            execution->worker_start_finished = true;
        }
        execution->lifecycle_cv.notify_all();
        {
            std::lock_guard lock(mutex_);
            tasks_.erase(task.id);
        }
        return settle_start_failure(make_task_agent_error(
            ErrorCode::Unavailable,
            std::string("task AgentLoop worker submission raised: ") + exception.what()));
    } catch (...) {
        {
            const std::lock_guard lifecycle_lock(execution->lifecycle_mutex);
            execution->worker_start_finished = true;
        }
        execution->lifecycle_cv.notify_all();
        {
            std::lock_guard lock(mutex_);
            tasks_.erase(task.id);
        }
        return settle_start_failure(make_task_agent_error(
            ErrorCode::Unavailable, "task AgentLoop worker submission raised an exception"));
    }
    if (!worker.started()) {
        {
            const std::lock_guard lifecycle_lock(execution->lifecycle_mutex);
            execution->worker_start_finished = true;
        }
        execution->lifecycle_cv.notify_all();
        {
            std::lock_guard lock(mutex_);
            tasks_.erase(task.id);
        }
        return settle_start_failure(make_task_agent_error(
            ErrorCode::Unavailable, "task AgentLoop worker was rejected by Executor"));
    }
    {
        const std::lock_guard lifecycle_lock(execution->lifecycle_mutex);
        execution->worker.emplace(std::move(worker));
        execution->worker_start_finished = true;
    }
    execution->lifecycle_cv.notify_all();
    claim_committed = false;
    return {};
}

void TaskAgentRuntime::run_task(const std::shared_ptr<TaskExecution> &execution,
                                kairo::StopToken stop) {
    {
        const std::lock_guard lifecycle_lock(execution->lifecycle_mutex);
        execution->worker_id = std::this_thread::get_id();
    }
    auto context = execution->context;
    const auto inherited = context.cancellation_requested;
    context.cancellation_requested = [weak = std::weak_ptr{execution}, stop, inherited] {
        const auto active = weak.lock();
        return !active || active->cancelled.load(std::memory_order_acquire) ||
               stop.stop_requested() || (inherited && inherited());
    };
    Result<AgentLoopResult> result{make_task_agent_error(ErrorCode::Internal,
                                                         "task AgentLoop did not produce a result")};
    try {
        if (auto memory = runtime_.memory_agent_owner()) {
            if (const auto principal = runtime_.deployment_principal()) {
                auto items = memory->recall_agent_context(
                    *principal, execution->spec.goal, task_memory_scopes(*principal, execution->spec.task_id));
                if (items) {
                    const std::lock_guard lock(mutex_);
                    execution->recalled.clear();
                    for (auto &hit : items.value())
                        execution->recalled.push_back(std::move(hit.item));
                } else {
                    (void)config_.events->append(
                        {EventId::generate(),
                         runtime_id_,
                         execution->spec.session_id,
                         execution->spec.task_id,
                         {"MiraAgentContextRetrievalDegraded", "{}", EventClass::State}});
                }
            }
        }
        result = execution->loop->run(execution->spec, context);
    } catch (const std::exception &exception) {
        result = make_task_agent_error(ErrorCode::Internal,
                                       std::string("task AgentLoop raised: ") + exception.what());
    } catch (...) {
        result = make_task_agent_error(ErrorCode::Internal, "task AgentLoop raised an exception");
    }
    if (execution->children) {
        // Caller close can time out while a provider cooperates, but the parent cannot settle
        // early.
        auto drained = execution->children->close();
        while (!drained && drained.error().code == ErrorCode::DeadlineExceeded)
            drained = execution->children->close();
        if (!drained)
            result = drained.error();
    }
    (void)settle_task(execution, std::move(result));
    {
        const std::lock_guard lifecycle_lock(execution->lifecycle_mutex);
        execution->worker_id = {};
    }
    execution->lifecycle_cv.notify_all();
}

Result<void> TaskAgentRuntime::project_task_phases(
    const std::shared_ptr<TaskExecution> &execution, const AgentLoopResult &result) {
    TaskState current = TaskState::Observing;
    const auto advance = [&](TaskState target) -> Result<void> {
        if (current == target)
            return {};
        auto command = runtime_.advance_task_state(execution->task.id, target);
        if (!command)
            return command.error();
        auto outcome = command.value().outcome(std::chrono::seconds(5));
        if (!outcome)
            return outcome.error();
        if (outcome.value().error && outcome.value().status == SettlementStatus::Failed)
            return *outcome.value().error;
        current = target;
        return {};
    };
    const auto ensure_reasoning = [&]() -> Result<void> {
        if (current == TaskState::Recovering || current == TaskState::Verifying)
            if (auto moved = advance(TaskState::Observing); !moved)
                return moved.error();
        if (current == TaskState::Observing)
            if (auto moved = advance(TaskState::Reasoning); !moved)
                return moved.error();
        return {};
    };
    for (const auto &step : result.steps) {
        if (step.phase == StepPhase::Observed) {
            if (current != TaskState::Observing)
                if (auto moved = advance(TaskState::Observing); !moved)
                    return moved.error();
            continue;
        }
        if (auto moved = ensure_reasoning(); !moved)
            return moved.error();
        if (step.phase == StepPhase::Reasoned)
            continue;
        if (step.phase == StepPhase::Recovering) {
            if (auto moved = advance(TaskState::Recovering); !moved)
                return moved.error();
            current = TaskState::Recovering;
            continue;
        }
        // The AgentLoop does not need a separate planning implementation, but
        // the runtime state still exposes the agreed Observe -> Reason -> Plan
        // -> Act -> Verify contract. A terminal `done` decision is represented
        // as a verified planned action with no platform side effect.
        if (current == TaskState::Reasoning)
            if (auto moved = advance(TaskState::Planning); !moved)
                return moved.error();
        if (step.phase == StepPhase::Acted) {
            if (auto moved = advance(TaskState::Acting); !moved)
                return moved.error();
            continue;
        }
        if (step.phase == StepPhase::Verified) {
            if (current == TaskState::Planning)
                if (auto moved = advance(TaskState::Acting); !moved)
                    return moved.error();
            if (auto moved = advance(TaskState::Verifying); !moved)
                return moved.error();
        }
    }
    return {};
}

Result<void> TaskAgentRuntime::settle_task(const std::shared_ptr<TaskExecution> &execution,
                                           Result<AgentLoopResult> result) {
    Result<void> settled;
    const bool withdrawn = execution->context.cancelled();
    const bool cancelled = withdrawn || execution->cancelled.load(std::memory_order_acquire);
    bool committed = false;
    if (withdrawn) {
        // Runtime already withdrew this claim. Record the loop's exit without
        // replaying phases or settling a task that may now have another owner.
    } else if (cancelled || (result && result.value().outcome == LoopOutcome::Cancelled)) {
        auto command = runtime_.cancel_task(execution->task.id);
        if (!command)
            settled = command.error();
        else if (auto outcome = command.value().outcome(std::chrono::seconds(5)); !outcome)
            settled = outcome.error();
        else if (outcome.value().error && outcome.value().status == SettlementStatus::Failed)
            settled = *outcome.value().error;
    } else {
        if (result) {
            if (auto projected = project_task_phases(execution, result.value()); !projected)
                result = projected.error();
        }
        TaskOutcome outcome;
        if (result && result.value().outcome == LoopOutcome::Completed) {
            outcome.terminal_state = TaskState::Completed;
        } else {
            outcome.terminal_state = TaskState::Failed;
            outcome.error = result ? std::optional<Error>(make_task_agent_error(
                                      ErrorCode::Internal, result.value().safe_summary))
                                   : std::optional<Error>(result.error());
        }
        auto command = runtime_.complete_task(execution->task.id, std::move(outcome));
        if (!command)
            settled = command.error();
        else if (auto completion = command.value().outcome(std::chrono::seconds(5)); !completion)
            settled = completion.error();
        else if (completion.value().error && completion.value().status == SettlementStatus::Failed)
            settled = *completion.value().error;
        else
            committed = completion.value().status == SettlementStatus::Applied;
    }

    {
        const std::lock_guard lock(mutex_);
        execution->settled.store(true, std::memory_order_release);
        execution->loop.reset();
        execution->children.reset();
        execution->spec.models.reset();
        execution->recalled.clear();
    }
    execution->lifecycle_cv.notify_all();
    JsonValue::Object detail{
        {"schema_version", 1},
        {"task_id", execution->task.id.to_string()},
        {"outcome", cancelled ? loop_outcome_name(LoopOutcome::Cancelled)
                    : result  ? loop_outcome_name(result.value().outcome)
                              : "error"},
        {"steps", result ? static_cast<std::int64_t>(result.value().steps.size()) : 0},
        {"recoveries", result ? static_cast<std::int64_t>(result.value().recoveries) : 0},
        {"repairs", result ? static_cast<std::int64_t>(result.value().repairs) : 0}};
    if (committed && result && result.value().outcome == LoopOutcome::Completed &&
        result.value().task_evidence) {
        detail.emplace_back("task_epoch", execution->spec.task_epoch);
        detail.emplace_back("task_evidence", *result.value().task_evidence);
    }
    if (execution->goal)
        execution->goal->append_to(detail);
    // Record can read this task after the creating role's turn has left its window.
    if (!matches_content_marker(execution->spec.goal, default_forbidden_content_markers()))
        detail.emplace_back("goal", execution->spec.goal);
    if (result) {
        JsonValue::Array phases;
        for (const auto &step : result.value().steps) {
            phases.emplace_back(static_cast<std::int64_t>(step.phase));
        }
        detail.emplace_back("phases", JsonValue{std::move(phases)});
    }
    if (!result)
        detail.emplace_back("safe_summary", result.error().safe_message);
    if (!settled)
        detail.emplace_back("settlement_error", settled.error().safe_message);
    AppendRequest append;
    append.event_id = EventId::generate();
    append.runtime_id = runtime_id_;
    append.session_id = execution->task.session_id;
    append.task_id = execution->task.id;
    append.payload = EventPayload{"MiraTaskAgentSettled", to_json_string(JsonValue{std::move(detail)}),
                                  EventClass::State};
    AppendReceipt settlement_receipt;
    try {
        if (!config_.events)
            return make_task_agent_error(ErrorCode::DataLoss,
                                         "task settlement event store is unavailable");
        auto stored = config_.events->append(append);
        if (!stored)
            return make_task_agent_error(ErrorCode::DataLoss,
                                         "task settlement event could not be stored");
        settlement_receipt = stored.value();
    } catch (...) {
        return make_task_agent_error(ErrorCode::DataLoss,
                                     "task settlement event store raised an exception");
    }

    // The task is now closed. Hand its complete event prefix to the one
    // runtime-owned MemoryAgentService. A Record failure is memory maintenance
    // failure, not a reason to reactivate or re-fail the already settled task:
    // the retired binding remains owned by Mira and the maintenance path retries
    // the same closed prefix later. TaskAgentRuntime never writes MemoryRecord
    // directly and never creates a second retry loop.
    if (execution->memory_agent && execution->memory_work_id && execution->memory_scope) {
        auto memory = execution->memory_agent;
        const auto append_memory_deferred = [&](std::string reason) {
            (void)config_.events->append(
                {EventId::generate(), runtime_id_, execution->spec.session_id,
                 execution->spec.task_id,
                 {"MiraTaskMemoryRecordDeferred",
                  to_json_string(JsonValue::Object{
                      {"task_id", execution->task.id.to_string()},
                      {"through", std::to_string(settlement_receipt.session_sequence)},
                      {"reason", std::move(reason)}}),
                  EventClass::State}});
        };

        // Publish the retry watermark only after the initial writer has finished.
        // Otherwise a timer tick between retirement and submit can race this writer.
        auto retired = memory->retire(execution->task.id);
        if (!retired) {
            // The business task is already terminal. Memory maintenance failure
            // is recorded for the owner but must not turn a completed task into
            // a second failure or reactivate its Task Agent.
            append_memory_deferred(retired.error().safe_message);
        } else {
            auto record_context = make_control_context();
            record_context.session = execution->spec.session_id;
            record_context.task = execution->spec.task_id;
            record_context.task_epoch = execution->spec.task_epoch;
            auto recorded = memory->record_closed_prefix(
                *execution->memory_work_id, *execution->memory_scope,
                settlement_receipt.session_sequence, std::move(record_context), {});
            auto released = recorded ? memory->release_work(execution->task.id)
                                     : Result<void>{recorded.error()};
            if (!released) {
                auto pending = memory->retire(execution->task.id, settlement_receipt.session_sequence);
                append_memory_deferred(pending ? released.error().safe_message
                                               : pending.error().safe_message);
            }
        }
        execution->memory_work_id.reset();
        execution->memory_scope.reset();
        execution->memory_agent.reset();
    }
    return settled;
}

Result<void> TaskAgentRuntime::receive(TaskId recipient, std::string message) {
    std::shared_ptr<AgentLoop> target;
    {
        const std::lock_guard lock(mutex_);
        if (closed_)
            return make_task_agent_error(ErrorCode::InvalidState, "task agent runtime is closed");
        const auto found = tasks_.find(recipient);
        if (found == tasks_.end())
            return make_task_agent_error(ErrorCode::NotFound, "recipient task not found");
        if (found->second->settled.load(std::memory_order_acquire))
            return make_task_agent_error(ErrorCode::InvalidState,
                                         "task no longer accepts messages");
        target = found->second->loop;
    }
    return target->enqueue_user_message(std::move(message));
}

Result<void> TaskAgentRuntime::close(std::chrono::milliseconds timeout) {
    const std::lock_guard serialize(close_mutex_);
    std::vector<std::shared_ptr<TaskExecution>> executions;
    {
        std::lock_guard lock(mutex_);
        closed_ = true;
        executions.reserve(tasks_.size());
        for (const auto &[id, task] : tasks_) {
            (void)id;
            task->cancelled.store(true, std::memory_order_release);
            executions.push_back(task);
        }
    }

    const auto deadline = std::chrono::steady_clock::now() +
                          std::max(timeout, std::chrono::milliseconds::zero());
    for (const auto &execution : executions) {
        std::unique_lock lifecycle_lock(execution->lifecycle_mutex);
        const auto remaining = std::max(deadline - std::chrono::steady_clock::now(),
                                        std::chrono::steady_clock::duration::zero());
        if (!execution->lifecycle_cv.wait_for(
                lifecycle_lock, remaining, [&] { return execution->worker_start_finished; }))
            return make_task_agent_error(ErrorCode::DeadlineExceeded,
                                         "task AgentLoop worker startup did not settle", true);
        if (execution->worker_id == std::this_thread::get_id())
            return make_task_agent_error(ErrorCode::InvalidState,
                                         "task agent runtime close requires an external owner");
        if (execution->worker)
            execution->worker->request_stop();
    }

    for (const auto &execution : executions) {
        std::unique_lock lifecycle_lock(execution->lifecycle_mutex);
        const auto remaining = std::max(deadline - std::chrono::steady_clock::now(),
                                        std::chrono::steady_clock::duration::zero());
        if (!execution->worker) // Startup was rejected; no worker can signal settlement.
            continue;
        if (!execution->settled.load(std::memory_order_acquire) &&
            !execution->lifecycle_cv.wait_for(
                lifecycle_lock, remaining,
                [&] { return execution->settled.load(std::memory_order_acquire); }))
            return make_task_agent_error(ErrorCode::DeadlineExceeded,
                                         "task AgentLoop is waiting for cooperative cleanup", true);
        lifecycle_lock.unlock();
        execution->worker->stop();
    }

    std::lock_guard lock(mutex_);
    tasks_.clear();
    return {};
}

} // namespace mira
