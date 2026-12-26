#include <mira/agent_role_runtime.hpp>
#include <mira/json.hpp>

#include <kairo/executor.hpp>

#include <algorithm>
#include <condition_variable>
#include <chrono>
#include <future>
#include <set>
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

std::string message_body(std::string_view encoded) {
    auto parsed = parse_json(encoded);
    if (parsed && parsed.value().find("content") &&
        parsed.value().find("content")->as_string())
        return *parsed.value().find("content")->as_string();
    return std::string(encoded);
}

const char *commitment_state_name(CommitmentLifecycleState state) noexcept {
    switch (state) {
    case CommitmentLifecycleState::Pending:
        return "pending";
    case CommitmentLifecycleState::Fulfilled:
        return "fulfilled";
    case CommitmentLifecycleState::Cancelled:
        return "cancelled";
    case CommitmentLifecycleState::Expired:
        return "expired";
    case CommitmentLifecycleState::Erased:
        return "erased";
    }
    return "unknown";
}

JsonValue commitment_json(const CommitmentSnapshot &commitment) {
    JsonValue::Object object{{"id", commitment.id},
                             {"revision", static_cast<std::int64_t>(commitment.revision)},
                             {"state", commitment_state_name(commitment.state)},
                             {"title", commitment.title}};
    if (commitment.due_at)
        object.emplace_back(
            "due_at_unix_nanos",
            static_cast<std::int64_t>(commitment.due_at->time_since_epoch().count()));
    else
        object.emplace_back("due_at_unix_nanos", JsonValue{});
    if (commitment.expires_at)
        object.emplace_back(
            "expires_at_unix_nanos",
            static_cast<std::int64_t>(commitment.expires_at->time_since_epoch().count()));
    else
        object.emplace_back("expires_at_unix_nanos", JsonValue{});
    return JsonValue{std::move(object)};
}

Result<std::uint64_t> required_revision(const JsonValue &args) {
    const auto *revision = args.find("revision");
    if (!revision || !revision->as_integer() || *revision->as_integer() <= 0)
        return role_error(ErrorCode::InvalidArgument, "commitment revision must be positive");
    return static_cast<std::uint64_t>(*revision->as_integer());
}

Result<std::optional<WallTimePoint>> optional_timestamp(const JsonValue &value,
                                                        std::string_view name) {
    if (value.is_null())
        return std::optional<WallTimePoint>{};
    const auto nanos = value.as_integer();
    if (!nanos || *nanos <= 0)
        return role_error(ErrorCode::InvalidArgument,
                          std::string(name) + " must be a positive unix nanosecond timestamp or null");
    return std::optional<WallTimePoint>{WallTimePoint{std::chrono::nanoseconds{*nanos}}};
}

} // namespace

AgentRoleRuntime::AgentRoleRuntime(kairo::Executor &executor, RuntimeId runtime_id,
                                   AgentRoleRuntimeConfig config)
    : executor_(executor), runtime_id_(runtime_id), event_session_(SessionId::generate()),
      events_(std::move(config.events)) {
    auto &loop_config = config.loop;
    memory_time_window_ = loop_config.memory_time_window;
    memory_time_scan_interval_ = loop_config.memory_time_scan_interval;
    outward_active_.spec = {TaskId::generate(),
                            event_session_,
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
    context_retriever_ = std::move(loop_config.context_retriever);
    external_publisher_ = std::move(loop_config.external_publisher);
    context_retrieval_budget_ = loop_config.context_retrieval_budget;
    commitments_ = std::move(config.commitments);
    if (context_retriever_) {
        gateway_->set_context_supplier([this](const ModelRequest &request,
                                              const OperationContext &context) {
            return role_context(request, context);
        });
    }
    (void)restore_role_history(outward_active_);
    (void)restore_role_history(decision_active_);
    restore_scheduled_messages();
    restore_commitment_due_schedule();
}

AgentRoleRuntime::~AgentRoleRuntime() {
    (void)close(std::chrono::seconds(5));
}

Result<AppendReceipt> AgentRoleRuntime::append_event_receipt(
    std::string type, JsonValue payload, const OperationContext &context,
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
    return events_->append(request);
}

Result<void> AgentRoleRuntime::append_event(std::string type, JsonValue payload,
                                            const OperationContext &context,
                                            std::optional<TaskId> task) {
    auto appended = append_event_receipt(std::move(type), std::move(payload), context, task);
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
    auto registry = ToolDiscovery::role_view(tools_.get());
    BuiltinToolSpec message;
    message.wire_name = "send_message";
    message.description =
        "Send an internal message to an allowed Mira role or existing task, immediately or at a "
        "wall-clock time. Use self to wake this role. Acceptance is not a reply or external delivery.";
    message.has_side_effects = true;
    message.parameters_schema = JsonSchema{parse_json(R"({"type":"object","properties":{
        "recipient":{"type":"string","minLength":1},
        "content":{"type":"string","minLength":1},
        "send_at_unix_nanos":{"type":"integer","minimum":1}},
        "required":["recipient","content"],"additionalProperties":false})")
                                               .value()};
    auto registered = registry->register_tool(
        std::move(message),
        [this, role, tasks](const JsonValue &args,
                            const OperationContext &caller) -> Result<JsonValue> {
            std::optional<WallTimePoint> send_at;
            if (const auto *at = args.find("send_at_unix_nanos")) {
                const auto nanos = at->as_integer();
                if (!nanos || *nanos <= 0)
                    return role_error(ErrorCode::InvalidArgument,
                                      "send_at_unix_nanos must be positive");
                send_at = WallTimePoint{std::chrono::nanoseconds{*nanos}};
            }
            auto sent = send_message(role, *args.find("recipient")->as_string(),
                                     *args.find("content")->as_string(), send_at, caller, tasks);
            if (!sent)
                return sent.error();
            return JsonValue{JsonValue::Object{{"accepted", true}}};
        });
    if (!registered)
        return registered.error();

    if (role == AgentRole::Outward && external_publisher_) {
        BuiltinToolSpec publish;
        publish.wire_name = "publish_external";
        publish.description =
            "Explicitly publish a message to an external destination. Model text is not sent "
            "unless this tool is called.";
        publish.has_side_effects = true;
        publish.parameters_schema = JsonSchema{parse_json(R"({"type":"object","properties":{
            "destination":{"type":"string","minLength":1},
            "content":{"type":"string","minLength":1}},
            "required":["destination","content"],"additionalProperties":false})")
                                                   .value()};
        auto published = registry->register_tool(
            std::move(publish),
            [this](const JsonValue &args, const OperationContext &caller) -> Result<JsonValue> {
                const auto *destination = args.find("destination");
                const auto *content = args.find("content");
                if (!destination || !destination->as_string() || !content || !content->as_string())
                    return role_error(ErrorCode::InvalidArgument,
                                      "publish_external requires destination and content");
                return external_publisher_(ExternalPublicationRequest{
                                               *destination->as_string(), *content->as_string()},
                                           caller);
            });
        if (!published)
            return published.error();
    }

    auto register_context_tool = [&](std::string wire_name, std::string description,
                                     JsonValue schema, auto handler) -> Result<void> {
        BuiltinToolSpec spec;
        spec.wire_name = std::move(wire_name);
        spec.description = std::move(description);
        spec.has_side_effects = false;
        spec.parameters_schema = JsonSchema{std::move(schema)};
        return registry->register_tool(std::move(spec), std::move(handler));
    };
    if (context_retriever_) {
        auto recalled = register_context_tool(
            "context_recall", "Recall shared Mira memory for a new association.",
            parse_json(R"({"type":"object","properties":{"query":{"type":"string","minLength":1}},"required":["query"],"additionalProperties":false})")
                .value(),
            [this, role](const JsonValue &args, const OperationContext &caller) {
                return recall_role_context(role, *args.find("query")->as_string(), caller);
            });
        if (!recalled)
            return recalled.error();
        auto retained = register_context_tool(
            "context_retain", "Keep one recalled context item in this role's working context.",
            parse_json(R"({"type":"object","properties":{"context_id":{"type":"string","minLength":1}},"required":["context_id"],"additionalProperties":false})")
                .value(),
            [this, role](const JsonValue &args, const OperationContext &caller) {
                return retain_role_context(role, *args.find("context_id")->as_string(), caller);
            });
        if (!retained)
            return retained.error();
        auto removed = register_context_tool(
            "context_remove", "Remove one item from this role's working context without erasing memory.",
            parse_json(R"({"type":"object","properties":{"context_id":{"type":"string","minLength":1}},"required":["context_id"],"additionalProperties":false})")
                .value(),
            [this, role](const JsonValue &args, const OperationContext &caller) {
                return remove_role_context(role, *args.find("context_id")->as_string(), caller);
            });
        if (!removed)
            return removed.error();
    }
    if (commitments_ && role == AgentRole::Decision) {
        BuiltinToolSpec list;
        list.wire_name = "commitment_list";
        list.description =
            "List Mira's currently known commitments. Reading does not decide whether to act.";
        list.has_side_effects = false;
        list.parameters_schema = JsonSchema{parse_json(
            R"({"type":"object","properties":{},"additionalProperties":false})")
                                                   .value()};
        auto listed = registry->register_tool(
            std::move(list), [this](const JsonValue &, const OperationContext &caller) {
                return list_commitments(caller);
            });
        if (!listed)
            return listed.error();

        BuiltinToolSpec adjust;
        adjust.wire_name = "commitment_adjust";
        adjust.description =
            "Adjust one commitment using its current revision; null timestamps clear a field.";
        adjust.has_side_effects = true;
        adjust.parameters_schema = JsonSchema{parse_json(R"({"type":"object","properties":{
            "id":{"type":"string","minLength":1},
            "revision":{"type":"integer","minimum":1},
            "title":{"type":"string","minLength":1},
            "due_at_unix_nanos":{"type":["integer","null"]},
            "expires_at_unix_nanos":{"type":["integer","null"]}},
            "required":["id","revision"],"additionalProperties":false})")
                                                     .value()};
        auto adjusted = registry->register_tool(
            std::move(adjust), [this](const JsonValue &args, const OperationContext &caller) {
                return adjust_commitment(args, caller);
            });
        if (!adjusted)
            return adjusted.error();

        auto register_settlement = [&](std::string wire_name, std::string description,
                                       CommitmentLifecycleState state) -> Result<void> {
            BuiltinToolSpec settle;
            settle.wire_name = std::move(wire_name);
            settle.description = std::move(description);
            settle.has_side_effects = true;
            settle.parameters_schema = JsonSchema{parse_json(R"({"type":"object","properties":{
                "id":{"type":"string","minLength":1},
                "revision":{"type":"integer","minimum":1}},
                "required":["id","revision"],"additionalProperties":false})")
                                                         .value()};
            return registry->register_tool(
                std::move(settle), [this, state](const JsonValue &args,
                                                const OperationContext &caller) {
                    return settle_commitment(args, state, caller);
                });
        };
        auto cancelled = register_settlement("commitment_cancel", "Cancel one commitment.",
                                             CommitmentLifecycleState::Cancelled);
        if (!cancelled)
            return cancelled.error();
        auto fulfilled = register_settlement("commitment_fulfill", "Record one commitment as fulfilled.",
                                             CommitmentLifecycleState::Fulfilled);
        if (!fulfilled)
            return fulfilled.error();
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
        auto added = registry->register_tool(
            std::move(spec), [tasks](const JsonValue &args, const OperationContext &caller) {
                return tasks->create_task(args, caller);
            });
        if (!added)
            return added.error();
    }
    return registry;
}

AgentRoleRuntime::ActiveRoleLoop *AgentRoleRuntime::active_role(AgentRole role) noexcept {
    if (role == AgentRole::Outward)
        return &outward_active_;
    if (role == AgentRole::Decision)
        return &decision_active_;
    return nullptr;
}

Result<JsonValue> AgentRoleRuntime::list_commitments(const OperationContext &context) const {
    if (!commitments_)
        return role_error(ErrorCode::InvalidState, "commitment service is not configured");
    auto listed = commitments_->list(context);
    if (!listed)
        return listed.error();
    JsonValue::Array records;
    records.reserve(listed.value().size());
    for (const auto &commitment : listed.value())
        records.emplace_back(commitment_json(commitment));
    return JsonValue{JsonValue::Object{{"commitments", std::move(records)}}};
}

Result<JsonValue> AgentRoleRuntime::adjust_commitment(const JsonValue &args,
                                                      const OperationContext &context) {
    if (!commitments_)
        return role_error(ErrorCode::InvalidState, "commitment service is not configured");
    const auto *id = args.find("id");
    if (!id || !id->as_string() || id->as_string()->empty())
        return role_error(ErrorCode::InvalidArgument, "commitment id is required");
    auto revision = required_revision(args);
    if (!revision)
        return revision.error();

    CommitmentAdjustment adjustment;
    adjustment.id = *id->as_string();
    adjustment.expected_revision = revision.value();
    if (const auto *title = args.find("title")) {
        if (!title->as_string() || title->as_string()->empty())
            return role_error(ErrorCode::InvalidArgument, "commitment title must be non-empty");
        adjustment.title = *title->as_string();
    }
    if (const auto *due = args.find("due_at_unix_nanos")) {
        auto parsed = optional_timestamp(*due, "due_at_unix_nanos");
        if (!parsed)
            return parsed.error();
        adjustment.due_at = parsed.value();
    }
    if (const auto *expires = args.find("expires_at_unix_nanos")) {
        auto parsed = optional_timestamp(*expires, "expires_at_unix_nanos");
        if (!parsed)
            return parsed.error();
        adjustment.expires_at = parsed.value();
    }
    auto changed = commitments_->adjust(adjustment, EventId::generate(), context);
    if (!changed)
        return changed.error();
    restore_commitment_due_schedule();
    return JsonValue{JsonValue::Object{{"commitment", commitment_json(changed.value().commitment)},
                                       {"evidence", changed.value().evidence.to_string()}}};
}

Result<JsonValue> AgentRoleRuntime::settle_commitment(const JsonValue &args,
                                                      CommitmentLifecycleState state,
                                                      const OperationContext &context) {
    if (!commitments_)
        return role_error(ErrorCode::InvalidState, "commitment service is not configured");
    const auto *id = args.find("id");
    if (!id || !id->as_string() || id->as_string()->empty())
        return role_error(ErrorCode::InvalidArgument, "commitment id is required");
    auto revision = required_revision(args);
    if (!revision)
        return revision.error();
    auto settled = commitments_->settle(*id->as_string(), revision.value(), state,
                                        EventId::generate(), context);
    if (!settled)
        return settled.error();
    restore_commitment_due_schedule();
    return JsonValue{JsonValue::Object{{"commitment", commitment_json(settled.value().commitment)},
                                       {"evidence", settled.value().evidence.to_string()}}};
}

const AgentRoleRuntime::ActiveRoleLoop *AgentRoleRuntime::active_role(AgentRole role) const noexcept {
    if (role == AgentRole::Outward)
        return &outward_active_;
    if (role == AgentRole::Decision)
        return &decision_active_;
    return nullptr;
}

Result<void> AgentRoleRuntime::send_message(AgentRole sender, std::string recipient,
                                            std::string content,
                                            std::optional<WallTimePoint> send_at,
                                            const OperationContext &caller,
                                            std::shared_ptr<TaskAgentRuntime> tasks,
                                            std::optional<std::string> message_id,
                                            std::string source) {
    if (recipient.empty() || content.empty())
        return role_error(ErrorCode::InvalidArgument, "message recipient and content are required");
    if (caller.cancelled_or_expired(Timestamp::now()))
        return role_error(caller.cancelled() ? ErrorCode::Cancelled : ErrorCode::DeadlineExceeded,
                          "sender interrupted before message admission");
    if (!tasks)
        tasks = task_runtime_.lock();

    std::optional<TaskId> target_task;
    AgentRole target_role = AgentRole::Outward;
    if (recipient == "self") {
        if (sender == AgentRole::Task) {
            if (caller.task.is_nil())
                return role_error(ErrorCode::InvalidState, "task sender has no task identity");
            target_task = caller.task;
        } else {
            target_role = sender;
        }
    } else if (recipient == "outward" || recipient == "decision") {
        if (sender == AgentRole::Task && recipient != "outward" && recipient != "decision")
            return role_error(ErrorCode::PermissionDenied, "task cannot address this role");
        target_role = recipient == "outward" ? AgentRole::Outward : AgentRole::Decision;
    } else if (const auto parsed = TaskId::parse(recipient)) {
        if (sender == AgentRole::Task && (caller.task.is_nil() || caller.task != *parsed))
            return role_error(ErrorCode::PermissionDenied, "task cannot address another task");
        target_task = *parsed;
    } else {
        return role_error(ErrorCode::InvalidArgument, "unknown message recipient");
    }
    if (target_task && !tasks)
        return role_error(ErrorCode::InvalidState, "task message service is not configured");

    const auto now = Timestamp::now().wall;
    const auto due = send_at.value_or(now);
    if (due.time_since_epoch().count() <= 0)
        return role_error(ErrorCode::InvalidArgument, "message send time is invalid");
    const auto id = message_id.value_or(EventId::generate().to_string());
    if (id.empty())
        return role_error(ErrorCode::InvalidArgument, "message id is required");
    PendingMessage message{id,
                           sender,
                           target_task ? target_task->to_string() : agent_role_name(target_role),
                           target_task,
                           to_json_string(JsonValue{JsonValue::Object{
                               {"sender", agent_role_name(sender)}, {"content", content}}}),
                           due,
                           std::move(source)};
    {
        const std::lock_guard lock(mutex_);
        if (closed_)
            return role_error(ErrorCode::InvalidState, "agent role runtime is closed");
        if (restore_error_)
            return *restore_error_;
        if (pending_messages_.contains(message.id) || settled_messages_.contains(message.id))
            return {};
        JsonValue::Object scheduled_payload{{"message_id", message.id},
                                            {"sender", agent_role_name(sender)},
                                            {"recipient_kind", target_task ? "task" : "role"},
                                            {"recipient", message.recipient},
                                            {"content", message.content},
                                            {"send_at_unix_nanos", wall_nanos(message.send_at)}};
        if (!message.source.empty())
            scheduled_payload.emplace_back("source", message.source);
        if (auto stored = append_event("MiraAgentMessageScheduled", std::move(scheduled_payload),
                                       caller, target_task);
            !stored)
            return stored.error();
        pending_messages_.emplace(message.id, message);
    }
    if (due <= now)
        return dispatch_scheduled(message.id);
    return arm_scheduled(message);
}

void AgentRoleRuntime::bind_task_runtime(std::shared_ptr<TaskAgentRuntime> tasks) {
    {
        const std::lock_guard lock(mutex_);
        task_runtime_ = tasks;
    }
    std::vector<std::string> due;
    {
        const std::lock_guard lock(mutex_);
        const auto now = Timestamp::now().wall;
        for (const auto &[id, message] : pending_messages_)
            if (message.task && message.send_at <= now)
                due.push_back(id);
    }
    for (auto &id : due)
        (void)dispatch_scheduled(std::move(id));
}

Result<void> AgentRoleRuntime::send_from_task(std::string recipient, std::string content,
                                              std::optional<WallTimePoint> send_at,
                                              const OperationContext &caller) {
    return send_message(AgentRole::Task, std::move(recipient), std::move(content), send_at, caller,
                        task_runtime_.lock());
}

Result<void> AgentRoleRuntime::arm_scheduled(const PendingMessage &message) {
    const auto now = Timestamp::now().wall;
    auto delay = std::chrono::duration_cast<std::chrono::milliseconds>(message.send_at - now);
    if (delay <= std::chrono::milliseconds::zero())
        return dispatch_scheduled(message.id);

    std::optional<Error> submission_error;
    {
        std::lock_guard lock(mutex_);
        if (closed_ || !pending_messages_.contains(message.id))
            return {};
        try {
            auto submission = executor_.submit_delayed(delay.count(), [this, id = message.id] {
                (void)dispatch_scheduled(id);
            });
            scheduled_timers_.emplace(message.id,
                                       ScheduledTimer{std::move(submission.handle),
                                                      submission.future.share()});
        } catch (...) {
            submission_error =
                role_error(ErrorCode::ResourceExhausted, "Executor rejected scheduled message");
        }
    }
    if (!submission_error)
        return {};

    // A schedule that cannot be owned by the Executor must not remain a
    // phantom pending message. Make the rejection observable at the same
    // message seam before removing it from the in-memory admission set.
    JsonValue::Object skipped_payload{{"message_id", message.id},
                                      {"reason", submission_error->safe_message}};
    if (!message.source.empty())
        skipped_payload.emplace_back("source", message.source);
    auto skipped = append_event("MiraAgentMessageSkipped", std::move(skipped_payload), {},
                                message.task);
    if (!skipped)
        return skipped.error();
    {
        std::lock_guard lock(mutex_);
        pending_messages_.erase(message.id);
        scheduled_timers_.erase(message.id);
        if (message.source != kCommitmentDueSource)
            settled_messages_.insert(message.id);
    }
    return *submission_error;
}

Result<void> AgentRoleRuntime::dispatch_scheduled(std::string message_id) {
    PendingMessage message;
    std::shared_ptr<TaskAgentRuntime> tasks;
    {
        const std::lock_guard lock(mutex_);
        const auto found = pending_messages_.find(message_id);
        if (found == pending_messages_.end() || settled_messages_.contains(message_id) ||
            dispatching_messages_.contains(message_id))
            return {};
        if (closed_)
            return role_error(ErrorCode::InvalidState, "agent role runtime is closed");
        dispatching_messages_.insert(message_id);
        message = found->second;
        tasks = task_runtime_.lock();
    }
    if (message.task && !tasks) {
        std::lock_guard lock(mutex_);
        dispatching_messages_.erase(message.id);
        return role_error(ErrorCode::InvalidState, "task message service is not configured");
    }

    Result<void> delivered;
    if (message.task) {
        delivered = tasks->receive(*message.task, message.content);
    } else {
        auto admitted = receive(message.recipient == "outward" ? AgentRole::Outward
                                                                 : AgentRole::Decision,
                                message.id, message.content, {}, tasks);
        if (!admitted)
            delivered = admitted.error();
    }
    if (!delivered) {
        // Delivery failure is a terminal outcome for this scheduled admission.
        // In particular, a role that is stopping must not leave a durable
        // pending message behind after its timer has fired.
        JsonValue::Object skipped_payload{{"message_id", message.id},
                                          {"reason", delivered.error().safe_message}};
        if (!message.source.empty())
            skipped_payload.emplace_back("source", message.source);
        const auto skipped = append_event("MiraAgentMessageSkipped", std::move(skipped_payload), {},
                                          message.task);
        if (!skipped) {
            std::lock_guard lock(mutex_);
            dispatching_messages_.erase(message.id);
            return skipped.error();
        }
        const std::lock_guard lock(mutex_);
        pending_messages_.erase(message.id);
        scheduled_timers_.erase(message.id);
        dispatching_messages_.erase(message.id);
        settled_messages_.insert(message.id);
        return {};
    }
    if (auto recorded = append_event("MiraAgentMessageDelivered",
                                     JsonValue::Object{{"message_id", message.id}}, {},
                                     message.task);
        !recorded) {
        std::lock_guard lock(mutex_);
        dispatching_messages_.erase(message.id);
        return recorded.error();
    }
    const std::lock_guard lock(mutex_);
    pending_messages_.erase(message.id);
    scheduled_timers_.erase(message.id);
    dispatching_messages_.erase(message.id);
    settled_messages_.insert(message.id);
    return {};
}

void AgentRoleRuntime::restore_scheduled_messages() {
    if (!events_)
        return;
    std::vector<EventEnvelope> schedules;
    std::optional<EventSourceSession> cursor;
    for (;;) {
        EventSourceQuery query{"MiraAgentMessageScheduled", runtime_id_, cursor, 128};
        auto page = events_->read_sources(query);
        if (!page) {
            if (page.error().code == ErrorCode::UnsupportedCapability)
                return;
            restore_error_ = page.error();
            return;
        }
        for (const auto &source : page.value().sources) {
            EventQuery event_query{source.session, std::nullopt, 4096};
            for (;;) {
                auto events = events_->read(event_query);
                if (!events) {
                    restore_error_ = events.error();
                    return;
                }
                schedules.insert(schedules.end(), events.value().events.begin(),
                                 events.value().events.end());
                if (!events.value().has_more || events.value().events.empty())
                    break;
                event_query.after_sequence = events.value().events.back().session_sequence;
            }
        }
        if (!page.value().has_more || page.value().sources.empty())
            break;
        cursor = page.value().sources.back();
    }

    std::set<std::string> settled;
    for (const auto &event : schedules) {
        if (event.payload.type != "MiraAgentMessageDelivered" &&
            event.payload.type != "MiraAgentMessageSkipped")
            continue;
        auto payload = parse_json(event.payload.data);
        if (!payload)
            continue;
        const auto *id = payload.value().find("message_id");
        const auto *source = payload.value().find("source");
        if (!id || !id->as_string())
            continue;
        // A due notification is durable before message admission. A skipped
        // retryable delivery must therefore remain recoverable after restart;
        // a delivered notification is terminal and remains deduplicated.
        if (event.payload.type == "MiraAgentMessageDelivered" ||
            !source || !source->as_string() || *source->as_string() != kCommitmentDueSource)
            settled.insert(*id->as_string());
    }
    {
        const std::lock_guard lock(mutex_);
        settled_messages_.insert(settled.begin(), settled.end());
    }
    for (const auto &event : schedules) {
        if (event.payload.type != "MiraAgentMessageScheduled")
            continue;
        auto payload = parse_json(event.payload.data);
        if (!payload)
            continue;
        const auto *id = payload.value().find("message_id");
        const auto *sender = payload.value().find("sender");
        const auto *kind = payload.value().find("recipient_kind");
        const auto *recipient = payload.value().find("recipient");
        const auto *content = payload.value().find("content");
        const auto *at = payload.value().find("send_at_unix_nanos");
        const auto *source = payload.value().find("source");
        if (!id || !id->as_string() || !sender || !sender->as_string() || !kind ||
            !kind->as_string() || !recipient || !recipient->as_string() || !content ||
            !content->as_string() || !at || !at->as_integer() || settled.contains(*id->as_string()))
            continue;
        std::optional<TaskId> task;
        if (*kind->as_string() == "task") {
            task = TaskId::parse(*recipient->as_string());
            if (!task)
                continue;
        }
        const auto role = *sender->as_string() == "decision" ? AgentRole::Decision
                          : *sender->as_string() == "task" ? AgentRole::Task
                                                             : AgentRole::Outward;
        PendingMessage message{*id->as_string(), role, *recipient->as_string(), task,
                               *content->as_string(),
                               WallTimePoint{std::chrono::nanoseconds{*at->as_integer()}},
                               source && source->as_string() ? *source->as_string() : std::string{}};
        pending_messages_.emplace(message.id, std::move(message));
    }
    std::vector<PendingMessage> pending;
    for (const auto &[id, message] : pending_messages_)
        pending.push_back(message);
    for (const auto &message : pending)
        (void)arm_scheduled(message);
}


void AgentRoleRuntime::restore_commitment_due_schedule() {
    if (!commitments_)
        return;
    std::uint64_t generation;
    {
        const std::lock_guard lock(mutex_);
        if (closed_)
            return;
        generation = ++commitment_due_generation_;
    }
    dispatch_commitments_due(generation);
}

void AgentRoleRuntime::dispatch_commitments_due(std::uint64_t generation) {
    {
        const std::lock_guard lock(mutex_);
        if (closed_ || generation != commitment_due_generation_)
            return;
    }
    if (!commitments_)
        return;

    const auto now = Timestamp::now().wall;
    auto due = commitments_->due(now, {});
    if (!due) {
        (void)append_event(
            "MiraCommitmentDueDiscoveryFailed",
            JsonValue::Object{{"reason", due.error().safe_message}}, {});
        arm_next_commitment_due_timer();
        return;
    }
    for (const auto &commitment : due.value()) {
        if (!commitment.due_at)
            continue;
        const auto evidence = EventId::generate();
        auto notified = commitments_->notify_due(commitment.id, commitment.revision,
                                                 *commitment.due_at, evidence, now, {});
        if (!notified) {
            (void)append_event(
                "MiraCommitmentDueNotificationSkipped",
                JsonValue::Object{{"commitment_id", commitment.id},
                                  {"reason", notified.error().safe_message}}, {});
            continue;
        }
        const auto notification_evidence = notified.value().evidence;
        if (auto delivered = schedule_commitment_due_message(
                notified.value().commitment, notification_evidence, notified.value().notified_at);
            !delivered) {
            (void)append_event(
                "MiraCommitmentDueNotificationDispatchFailed",
                JsonValue::Object{{"commitment_id", commitment.id},
                                  {"evidence", notification_evidence.to_string()},
                                  {"reason", delivered.error().safe_message}}, {});
        }
    }
    arm_next_commitment_due_timer();
}

void AgentRoleRuntime::arm_next_commitment_due_timer() {
    if (!commitments_)
        return;
    auto listed = commitments_->list({});
    if (!listed) {
        (void)append_event(
            "MiraCommitmentDueScheduleFailed",
            JsonValue::Object{{"reason", listed.error().safe_message}}, {});
        return;
    }

    const auto now = Timestamp::now().wall;
    std::optional<WallTimePoint> next_due;
    for (const auto &commitment : listed.value()) {
        if (commitment.state != CommitmentLifecycleState::Pending || !commitment.due_at ||
            *commitment.due_at <= now)
            continue;
        if (!next_due || *commitment.due_at < *next_due)
            next_due = commitment.due_at;
    }

    std::optional<ScheduledTimer> previous;
    std::uint64_t generation;
    {
        const std::lock_guard lock(mutex_);
        if (closed_)
            return;
        generation = ++commitment_due_generation_;
        if (commitment_due_timer_)
            previous = std::move(commitment_due_timer_);
        commitment_due_timer_.reset();
    }
    if (previous)
        (void)previous->handle.cancel();
    if (!next_due)
        return;

    auto delay = std::chrono::duration_cast<std::chrono::milliseconds>(*next_due - now);
    if (delay <= std::chrono::milliseconds::zero())
        delay = std::chrono::milliseconds{1};
    try {
        auto submission = executor_.submit_delayed(delay.count(), [this, generation] {
            dispatch_commitments_due(generation);
        });
        std::lock_guard lock(mutex_);
        if (closed_ || generation != commitment_due_generation_) {
            (void)submission.handle.cancel();
            return;
        }
        commitment_due_timer_ =
            ScheduledTimer{std::move(submission.handle), submission.future.share()};
    } catch (...) {
        (void)append_event(
            "MiraCommitmentDueScheduleFailed",
            JsonValue::Object{{"reason", "Executor rejected commitment due timer"}}, {});
    }
}

Result<void> AgentRoleRuntime::schedule_commitment_due_message(
    const CommitmentSnapshot &commitment, EventId evidence, WallTimePoint notified_at) {
    if (commitment.id.empty() || evidence.is_nil() || !commitment.due_at)
        return role_error(ErrorCode::InvalidArgument, "invalid commitment due notification");
    const auto content = std::string{"Commitment due notification. Mira must decide whether to "
                                    "act, adjust, cancel, or leave it unresolved.\n"} +
                         to_json_string(JsonValue{JsonValue::Object{
                             {"commitment", commitment_json(commitment)},
                             {"notification_evidence", evidence.to_string()},
                             {"notified_at_unix_nanos", wall_nanos(notified_at)}}});
    return send_message(AgentRole::Decision, "decision", content, std::nullopt, {},
                        task_runtime_.lock(), evidence.to_string(),
                        std::string{kCommitmentDueSource});
}

Result<std::uint64_t> AgentRoleRuntime::receive(AgentRole role, std::string input_id,
                                                std::string content, const OperationContext &caller,
                                                std::shared_ptr<TaskAgentRuntime> tasks) {
    {
        const std::lock_guard lock(mutex_);
        const auto *active = active_role(role);
        if (!active || closed_ || active->stopping)
            return role_error(ErrorCode::InvalidState, "role is stopping or closed");
        if (active->failure)
            return *active->failure;
        if (caller.cancelled_or_expired(Timestamp::now()))
            return role_error(caller.cancelled() ? ErrorCode::Cancelled
                                                 : ErrorCode::DeadlineExceeded,
                              "sender interrupted before message admission");
    }
    begin_role_context_generation(role);
    if (context_retriever_) {
        const auto query = message_body(content);
        if (!query.empty()) {
            auto refreshed = refresh_role_context(role, query);
            if (!refreshed)
                (void)append_event(
                    "MiraAgentContextRetrievalDegraded",
                    JsonValue::Object{{"role", agent_role_name(role)},
                                      {"reason", refreshed.error().safe_message}},
                    caller);
        }
    }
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
        Result<AppendReceipt> recorded{role_error(ErrorCode::Internal, "role settlement recording failed")};
        try {
            JsonValue::Object payload{
                {"role", agent_role_name(spec.role)},
                {"outcome", cancelled ? "Cancelled"
                            : result  ? conversation_outcome_name(result.value().outcome)
                                      : "error"},
                {"tool_executions",
                 result ? static_cast<std::int64_t>(result.value().tool_executions) : 0}};
            recorded = append_event_receipt("MiraAgentRoleLoopSettled", std::move(payload), context,
                                            spec.task_id);
        } catch (...) {
            recorded =
                role_error(ErrorCode::Internal, "role settlement recording raised an exception");
        }
        Result<void> memory_recorded;
        if (recorded && !stop.stop_requested() && result &&
            result.value().outcome != ConversationOutcome::Cancelled &&
            role_memory_window_ready(spec.role, result.value())) {
            memory_recorded =
                record_role_memory(spec.role, recorded.value().session_sequence, context);
            if (memory_recorded)
                memory_recorded = release_role_history_window(spec.role, result.value(), context);
            if (!memory_recorded)
                (void)append_event(
                    "MiraAgentRoleMemoryRecordFailed",
                    JsonValue::Object{{"role", agent_role_name(spec.role)},
                                      {"reason", memory_recorded.error().safe_message}},
                    context, spec.task_id);
        }
        const auto checkpoint = stop.stop_requested() ? Result<void>{}
                                                        : persist_role_checkpoint(spec.role, context);
        lock.lock();
        if (!checkpoint)
            active.failure = checkpoint.error();
        else if (!recorded)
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
    std::vector<std::shared_future<void>> timer_futures;
    {
        std::lock_guard lock(mutex_);
        closed_ = true;
        // Stop role workers before waiting for timer cancellation. Otherwise a
        // worker that is settling concurrently can observe `closed_` while
        // persisting its checkpoint, turn that expected shutdown race into a
        // role failure, and make close() nondeterministically fail.
        for (auto *active : {&outward_active_, &decision_active_}) {
            if (active->worker) {
                active->stopping = true;
                active->worker->request_stop();
            }
        }
        timer_futures.reserve(scheduled_timers_.size() + (commitment_due_timer_ ? 1 : 0));
        for (auto &[id, timer] : scheduled_timers_) {
            (void)timer.handle.cancel();
            timer_futures.push_back(timer.completion);
        }
        if (commitment_due_timer_) {
            (void)commitment_due_timer_->handle.cancel();
            timer_futures.push_back(commitment_due_timer_->completion);
        }
    }
    const auto timer_deadline = std::chrono::steady_clock::now() +
                                std::max(timeout, std::chrono::milliseconds::zero());
    if (memory_time_window_timer_) {
        const auto remaining = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::max(timer_deadline - std::chrono::steady_clock::now(),
                     std::chrono::steady_clock::duration::zero()));
        if (auto stopped = memory_time_window_timer_->close(remaining); !stopped)
            return stopped.error();
        memory_time_window_timer_.reset();
    }
    for (auto &future : timer_futures) {
        if (future.valid()) {
            const auto remaining = std::chrono::duration_cast<std::chrono::milliseconds>(
                std::max(timer_deadline - std::chrono::steady_clock::now(),
                         std::chrono::steady_clock::duration::zero()));
            if (future.wait_for(remaining) != std::future_status::ready)
                return role_error(ErrorCode::DeadlineExceeded,
                                  "role runtime is waiting for scheduled message cleanup");
            try {
                future.get();
            } catch (...) {
                // Cancellation and dispatch failures are already recorded at the message seam.
            }
        }
    }
    {
        std::unique_lock lock(mutex_);
        const auto self = std::this_thread::get_id();
        if (outward_active_.worker_id == self || decision_active_.worker_id == self)
            return role_error(ErrorCode::InvalidState, "role runtime close requires an external owner");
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
