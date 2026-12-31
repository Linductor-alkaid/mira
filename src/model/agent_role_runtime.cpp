#include <mira/agent_role_runtime.hpp>
#include <mira/json.hpp>

#include <kairo/executor.hpp>

#include <algorithm>
#include <condition_variable>
#include <chrono>
#include <future>
#include <set>
#include <utility>

#include "outward_inbox.hpp"
#include "subagent_support.hpp"
#include "tool_discovery.hpp"

namespace mira {
namespace {

Error role_error(ErrorCode code, std::string message, bool retryable = false) {
    Error error;
    error.retryable = retryable;
    error.code = code;
    error.domain = "mira.agent_role_runtime";
    error.safe_message = std::move(message);
    return error;
}

std::string message_body(std::string_view encoded) {
    auto parsed = parse_json(encoded);
    if (parsed && parsed.value().find("content") &&
        parsed.value().find("content")->as_string())
        return *parsed.value().find("content")->as_string();
    return std::string(encoded);
}

} // namespace

SessionId agent_role_session(RuntimeId runtime_id) {
    return SessionId{context_asset_id_from_seed("mira.roles:" + runtime_id.to_string()).value};
}

ExternalAgentMessage::ExternalAgentMessage(std::string id, std::string content, JsonValue input,
                                           JsonValue refers_to)
    : input_id(std::move(id)) {
    if (content.empty())
        return;
    JsonValue::Object message{{"sender", "external"}, {"content", std::move(content)}};
    if (!input.is_null())
        message.emplace_back("input", std::move(input));
    if (!refers_to.is_null())
        message.emplace_back("refers_to", std::move(refers_to));
    encoded = to_json_string(std::move(message));
}

AgentRoleRuntime::AgentRoleRuntime(kairo::Executor &executor, RuntimeId runtime_id,
                                   AgentRoleRuntimeConfig config, const PrincipalContext &principal)
    : executor_(executor), runtime_id_(runtime_id), event_session_(agent_role_session(runtime_id)),
      events_(std::move(config.events)) {
    auto &loop_config = config.loop;
    memory_time_window_ = loop_config.memory_time_window;
    memory_time_scan_interval_ = loop_config.memory_time_scan_interval;
    outward_active_.spec = {
        TaskId{context_asset_id_from_seed("mira.outward:" + runtime_id.to_string()).value},
        event_session_,
        0,
        "Handle the external interaction",
        {},
        {},
        AgentRole::Outward,
        loop_config.outward};
    decision_active_.spec = {
        TaskId{context_asset_id_from_seed("mira.decision:" + runtime_id.to_string()).value},
        event_session_,
        0,
        "Maintain Mira's internal decision state",
        {},
        {},
        AgentRole::Decision,
        loop_config.decision};
    gateway_ = std::make_unique<ModelGateway>(
        executor_, ModelRouter{}, std::move(loop_config.gateway_artifacts),
        std::move(loop_config.prices), std::move(loop_config.gateway_config));
    loop_config.outward->register_with(*gateway_);
    loop_config.decision->register_with(*gateway_);
    gateway_->set_event_store(events_, runtime_id_, event_session_);

    conversation_ = std::move(loop_config.conversation);
    basic_tools_ = std::move(loop_config.basic_tools);
    tools_ = std::move(loop_config.tools);
    context_retriever_ = std::move(loop_config.context_retriever);
    read_input_ = std::move(loop_config.read_input);
    revisit_fence_ = std::move(loop_config.revisit_fence);
    read_publication_ = std::move(loop_config.read_publication);
    originals_may_have_changed_ = std::move(loop_config.originals_may_have_changed);
    external_memory_scopes_ = std::move(loop_config.external_memory_scopes);
    outward_settled_ = std::move(loop_config.outward_settled);
    external_publisher_ = std::move(loop_config.external_publisher);
    context_retrieval_budget_ = loop_config.context_retrieval_budget;
    prior_tasks_ = std::move(config.prior_tasks);
    deliveries_ = std::move(config.deliveries);
    time_zones_ = std::move(config.time_zones);
    if (config.commitments)
        commitments_ = config.commitments(principal);
    gateway_->set_context_supplier(
        [this](const ModelRequest &request, const OperationContext &context) {
            return role_context(request, context);
        });
}

Result<void> AgentRoleRuntime::initialize() { return restore_role_histories(); }

void AgentRoleRuntime::resume_schedules() {
    // Restored timers may wake either role immediately. Bind services first.
    restore_scheduled_messages();
    review_goals();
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
    request.task_id = task;
    if (!task && !context.task.is_nil())
        request.task_id = context.task;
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
    if (message.input_id.empty() ||
        (message.encoded.empty() && (!message.stored_bytes || !read_input_)))
        return role_error(ErrorCode::InvalidArgument, "external message id and content are required");
    auto admitted = receive(AgentRole::Outward, message.input_id, std::move(message.encoded),
                            context, std::move(tasks), message.stored_bytes);
    if (!admitted)
        return admitted.error();
    return ExternalAgentReceipt{std::move(message.input_id), admitted.value()};
}

Result<std::shared_ptr<BuiltinToolRegistry>>
AgentRoleRuntime::role_tools(AgentRole role, const std::shared_ptr<TaskAgentRuntime> &tasks) {
    auto registry = ToolDiscovery::role_view(tools_.get());
    OperationContext work;
    work.session = active_role(role)->spec.session_id;
    work.task = active_role(role)->spec.task_id;
    if (auto added = BasicToolOperations{basic_tools_}.bind(*registry, work); !added)
        return added.error();
    if (auto added = AgentModels::add_tools(*registry, active_role(role)->spec.models); !added)
        return added.error();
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
    const bool outward = role == AgentRole::Outward && read_input_;
    if (outward) {
        message.description += " To revisit an external input first when due, send to self with "
                               "send_at_unix_nanos and input_reference; content is an optional "
                               "note for that reminder, otherwise required.";
        auto &schema = message.parameters_schema.root;
        schema.find("properties")
            ->set("input_reference", JsonValue::Object{{"type", "string"}, {"minLength", 1}});
        schema.set("required", JsonValue::Array{"recipient"});
    }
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
            const auto &recipient = *args.find("recipient")->as_string();
            const auto *content = args.find("content");
            std::optional<EventId> revisit;
            if (const auto *ref = args.find("input_reference")) {
                revisit = EventId::parse(*ref->as_string());
                if (!revisit || recipient != "self" || !send_at)
                    return role_error(ErrorCode::InvalidArgument,
                                      "input_reference needs self and send_at_unix_nanos");
            }
            auto sent = send_message(role, recipient, content ? *content->as_string() : "", send_at,
                                     caller, tasks, {}, {}, revisit);
            if (!sent)
                return sent.error();
            JsonValue result{JsonValue::Object{{"accepted", true}}};
            if (revisit)
                result.set("pending_input", revisit->to_string());
            return result;
        });
    if (!registered)
        return registered.error();

    if (role == AgentRole::Outward && external_publisher_) {
        BuiltinToolSpec publish;
        publish.wire_name = "publish_external";
        publish.description =
            "Publish to a destination. Specify source and channel to distinguish matching "
            "destinations. For a goal's final delivery supply commitment_id and revision; "
            "for a recurring plan copy the notified due time to occurrence_at_unix_nanos. "
            "Do not resend an unresolved operation. Ordinary model text is not sent.";
        publish.has_side_effects = true;
        publish.parameters_schema = JsonSchema{parse_json(R"({"type":"object","properties":{
            "commitment_id":{"type":"string","minLength":1},"revision":{"type":"integer","minimum":1},
            "occurrence_at_unix_nanos":{"type":"integer"},
            "destination":{"type":"string","minLength":1},
            "source":{"type":"string","minLength":1},
            "channel":{"type":"string","minLength":1},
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
                ExternalPublicationRequest request{*destination->as_string(),
                                                   *content->as_string()};
                if (const auto *source = args.find("source"))
                    request.source = *source->as_string();
                if (const auto *channel = args.find("channel"))
                    request.channel = *channel->as_string();
                auto goal = goal_version(args, caller);
                if (!goal)
                    return goal.error();
                request.goal = std::move(goal).value();
                return external_publisher_(request, caller);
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
    if (context_retriever_ || memory_agent_ || outward) {
        auto recalled = register_context_tool(
            "context_recall",
            outward ? "Recall memory by query OR read an external input by input_reference. Follow "
                      "next_offset_bytes for more."
                    : "Recall shared Mira memory for a new association.",
            parse_json(
                outward
                    ? R"({"type":"object","properties":{"query":{"type":"string","minLength":1},"input_reference":{"type":"string","minLength":1},"offset_bytes":{"type":"integer","minimum":0}},"additionalProperties":false})"
                    : R"({"type":"object","properties":{"query":{"type":"string","minLength":1}},"required":["query"],"additionalProperties":false})")
                .value(),
            [this, role](const JsonValue &args, const OperationContext &caller) {
                if (args.find("input_reference") && !args.find("query"))
                    return read_outward_input(args);
                if (!args.find("query") || args.find("input_reference") ||
                    args.find("offset_bytes"))
                    return Result<JsonValue>{
                        role_error(ErrorCode::InvalidArgument, "choose query or input_reference")};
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
            "context_remove",
            outward ? "Remove context_id OR ignore input_reference. same_source also ignores that "
                      "source in the same batch only. Originals remain available."
                    : "Remove one item from this role's working context without erasing memory.",
            parse_json(
                outward
                    ? R"({"type":"object","properties":{"context_id":{"type":"string","minLength":1},"input_reference":{"type":"string","minLength":1},"same_source":{"type":"boolean"}},"additionalProperties":false})"
                    : R"({"type":"object","properties":{"context_id":{"type":"string","minLength":1}},"required":["context_id"],"additionalProperties":false})")
                .value(),
            [this, role](const JsonValue &args, const OperationContext &caller) {
                if (args.find("input_reference") && !args.find("context_id"))
                    return ignore_outward_input(args, caller);
                if (!args.find("context_id") || args.find("input_reference") ||
                    args.find("same_source"))
                    return Result<JsonValue>{role_error(ErrorCode::InvalidArgument,
                                                        "choose context_id or input_reference")};
                return remove_role_context(role, *args.find("context_id")->as_string(), caller);
            });
        if (!removed)
            return removed.error();
    }
    if (memory_agent_) {
        if (auto added = register_history_tools(*registry, role); !added)
            return added.error();
    }
    if (memory_agent_ && role == AgentRole::Decision) {
        BuiltinToolSpec revise;
        revise.wire_name = "revise_self";
        revise.description =
            "Replace Mira's own personality and preferences, not anyone else's. Give the complete "
            "description and current revision (0 for the first).";
        revise.has_side_effects = true;
        revise.parameters_schema = JsonSchema{parse_json(R"({"type":"object","properties":{
            "description":{"type":"string","minLength":1,"maxLength":8192},
            "revision":{"type":"integer","minimum":0}},
            "required":["description","revision"],"additionalProperties":false})").value()};
        auto added = registry->register_tool(
            std::move(revise), [this](const JsonValue &args, const OperationContext &caller) {
                return revise_self(args, caller);
            });
        if (!added)
            return added.error();
    }
    if (commitments_ && role == AgentRole::Decision) {
        BuiltinToolSpec list;
        list.wire_name = "commitment_list";
        list.description =
            "List Mira's commitments and autonomous goals. Reading does not decide whether to act.";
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

        BuiltinToolSpec create;
        create.wire_name = "commitment_create";
        create.description =
            "Save an unscheduled personal goal with autonomous=true, or schedule decision review. "
            "Set due_at_unix_nanos for one occurrence or "
            "add interval_ms for fixed repetition. For weekly local time use time_zone, weekday "
            "(Monday=1), local_hour and local_minute instead. Optional due_at_unix_nanos then "
            "sets the earliest start (default now). Available zones:";
        if (time_zones_.empty())
            create.description += " none";
        for (const auto &zone : time_zones_)
            create.description += " " + zone.first;
        create.has_side_effects = true;
        create.parameters_schema = JsonSchema{parse_json(R"({"type":"object","properties":{
            "autonomous":{"type":"boolean"},
            "title":{"type":"string","minLength":1},
            "due_at_unix_nanos":{"type":"integer","minimum":1},
            "time_zone":{"type":"string","minLength":1},
            "weekday":{"type":"integer","minimum":1,"maximum":7},
            "local_hour":{"type":"integer","minimum":0,"maximum":23},
            "local_minute":{"type":"integer","minimum":0,"maximum":59},
            "interval_ms":{"type":"integer","minimum":1000,"maximum":31536000000}},
            "required":["title"],"additionalProperties":false})")
                                                  .value()};
        auto created = registry->register_tool(
            std::move(create), [this](const JsonValue &args, const OperationContext &caller) {
                return create_commitment(args, caller);
            });
        if (!created)
            return created.error();

        BuiltinToolSpec adjust;
        adjust.wire_name = "commitment_adjust";
        adjust.description =
            "Adjust the whole commitment. For only the next fixed-interval or weekly occurrence, "
            "copy its current due time to occurrence_at_unix_nanos. Set due_at_unix_nanos to "
            "null to skip it, or a future time before the following occurrence and within "
            "calendar coverage for weekly plans. notify records intent only; it does not send.";
        adjust.has_side_effects = true;
        adjust.parameters_schema = JsonSchema{parse_json(R"({"type":"object","properties":{
            "id":{"type":"string","minLength":1},
            "revision":{"type":"integer","minimum":1},
            "notify":{"type":"boolean"},
            "title":{"type":"string","minLength":1},
            "occurrence_at_unix_nanos":{"type":"integer","minimum":1},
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
                "revision":{"type":"integer","minimum":1}, "notify":{"type":"boolean"}},
                "required":["id","revision"],"additionalProperties":false})")
                                                      .value()};
            return registry->register_tool(
                std::move(settle), [this, state](const JsonValue &args,
                                                const OperationContext &caller) {
                    return settle_commitment(args, state, caller);
                });
        };
        auto cancelled = register_settlement("commitment_cancel",
                                             "Cancel the whole commitment, including future "
                                             "occurrences. notify records intent only.",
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
        spec.description =
            "Start a task. For an existing goal supply commitment_id and its current revision. "
            "For a recurring plan copy the notified due time to occurrence_at_unix_nanos. "
            "To continue a goal's prior work supply resume_task_id instead of goal and "
            "constraints. "
            "Returns its task_id, not its outcome.";
        spec.has_side_effects = true;
        JsonValue::Object properties{
            {"occurrence_at_unix_nanos", JsonValue::Object{{"type", "integer"}}},
            {"resume_task_id", JsonValue::Object{{"type", "string"}, {"minLength", 1}}},
            {"commitment_id", JsonValue::Object{{"type", "string"}, {"minLength", 1}}},
            {"revision", JsonValue::Object{{"type", "integer"}, {"minimum", 1}}},
            {"goal", JsonValue::Object{{"type", "string"}, {"minLength", 1}}},
            {"constraints", JsonValue::Object{{"type", "array"},
                                              {"items", JsonValue::Object{{"type", "string"}}}}}};
        if (tasks->config_.models->multiple()) {
            properties.emplace_back("model", tasks->config_.models->model_schema());
            spec.description += " Optional model sets the initial task model; default: " +
                                tasks->config_.models->current().key;
        }
        spec.parameters_schema = JsonSchema{JsonValue::Object{{"type", "object"},
                                                              {"properties", std::move(properties)},
                                                              {"required", JsonValue::Array{}},
                                                              {"additionalProperties", false}}};
        auto added = registry->register_tool(
            std::move(spec),
            [this, tasks](const JsonValue &args,
                          const OperationContext &caller) -> Result<JsonValue> {
                auto goal = goal_version(args, caller);
                if (!goal)
                    return goal.error();
                return tasks->create_task(args, caller, std::move(goal).value());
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

const AgentRoleRuntime::ActiveRoleLoop *AgentRoleRuntime::active_role(AgentRole role) const noexcept {
    if (role == AgentRole::Outward)
        return &outward_active_;
    if (role == AgentRole::Decision)
        return &decision_active_;
    return nullptr;
}

Result<void>
AgentRoleRuntime::send_message(AgentRole sender, std::string recipient, std::string content,
                               std::optional<WallTimePoint> send_at, const OperationContext &caller,
                               std::shared_ptr<TaskAgentRuntime> tasks,
                               std::optional<std::string> message_id, std::string source,
                               std::optional<EventId> input_reference) {
    if (recipient.empty() || (content.empty() && !input_reference))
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
    JsonValue::Object envelope{{"sender", agent_role_name(sender)}, {"content", content}};
    if (sender == AgentRole::Task)
        envelope.emplace_back("sender_task_id", caller.task.to_string());
    PendingMessage message{id,
                           sender,
                           target_task ? target_task->to_string() : agent_role_name(target_role),
                           target_task,
                           input_reference ? std::move(content)
                                           : to_json_string(JsonValue{std::move(envelope)}),
                           due,
                           std::move(source),
                           input_reference};
    {
        std::unique_lock<std::mutex> registration;
        if (input_reference) {
            if (revisit_fence_) {
                registration = std::unique_lock(revisit_fence_->mutex);
                ++revisit_fence_->revision;
            }
            if (!read_input_)
                return role_error(ErrorCode::InvalidState, "missing input reader");
            if (auto original = read_input_(*input_reference); !original)
                return original.error();
        }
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
        if (input_reference)
            scheduled_payload.emplace_back("input_reference", input_reference->to_string());
        if (!message.source.empty())
            scheduled_payload.emplace_back("source", message.source);
        if (auto stored = append_event("MiraAgentMessageScheduled", std::move(scheduled_payload),
                                       caller, target_task);
            !stored)
            return stored.error();
        pending_messages_.emplace(message.id, message);
    }
    // A due notification is released by its caller after the occurrence has
    // been recorded. It shares normal pending-message recovery on restart.
    if (message.source == kCommitmentDueSource)
        return {};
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
    auto delay = std::chrono::ceil<std::chrono::milliseconds>(message.send_at - now);
    if (delay <= std::chrono::milliseconds::zero())
        return dispatch_scheduled(message.id);

    std::optional<Error> submission_error;
    {
        std::lock_guard lock(mutex_);
        if (closed_ || !pending_messages_.contains(message.id))
            return {};
        try {
            auto submission = executor_.submit_delayed(
                delay.count(), [weak = weak_from_this(), id = message.id] {
                    if (auto owner = weak.lock())
                        (void)owner->dispatch_scheduled(id);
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

    // A rejected timer ends an ordinary schedule. A reminder can still be resumed on reopen.
    JsonValue::Object payload{{"message_id", message.id},
                              {"reason", submission_error->safe_message}};
    if (!message.source.empty())
        payload.emplace_back("source", message.source);
    auto recorded = append_event(message.input_reference ? "MiraAgentMessageDeferred"
                                                         : "MiraAgentMessageSkipped",
                                 std::move(payload), {}, message.task);
    if (!recorded)
        return recorded.error();
    if (message.input_reference)
        return *submission_error;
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
        auto admitted =
            receive(message.recipient == "outward" ? AgentRole::Outward : AgentRole::Decision,
                    message.id, message.content, {}, tasks, 0, message.input_reference);
        // The receiving turn acknowledges a reminder after inference, not at enqueue.
        if (admitted && message.input_reference)
            return {};
        if (!admitted)
            delivered = admitted.error();
    }
    if (!delivered) {
        JsonValue::Object payload{{"message_id", message.id},
                                  {"reason", delivered.error().safe_message}};
        if (!message.source.empty())
            payload.emplace_back("source", message.source);
        const auto recorded = append_event(message.input_reference ? "MiraAgentMessageDeferred"
                                                                   : "MiraAgentMessageSkipped",
                                           std::move(payload), {}, message.task);
        const std::lock_guard lock(mutex_);
        dispatching_messages_.erase(message.id);
        if (!recorded)
            return recorded.error();
        if (message.input_reference)
            return delivered.error();
        pending_messages_.erase(message.id);
        scheduled_timers_.erase(message.id);
        settled_messages_.insert(message.id);
        return {};
    }
    return record_delivery(message.id, message.task);
}

Result<void> AgentRoleRuntime::record_delivery(const std::string &id, std::optional<TaskId> task) {
    if (auto recorded = append_event("MiraAgentMessageDelivered",
                                     JsonValue::Object{{"message_id", id}}, {}, task);
        !recorded) {
        std::lock_guard lock(mutex_);
        dispatching_messages_.erase(id);
        return recorded.error();
    }
    const std::lock_guard lock(mutex_);
    pending_messages_.erase(id);
    scheduled_timers_.erase(id);
    dispatching_messages_.erase(id);
    settled_messages_.insert(id);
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
        PendingMessage message{*id->as_string(),
                               role,
                               *recipient->as_string(),
                               task,
                               *content->as_string(),
                               WallTimePoint{std::chrono::nanoseconds{*at->as_integer()}},
                               source && source->as_string() ? *source->as_string() : std::string{},
                               {}};
        if (const auto *ref = payload.value().find("input_reference")) {
            if (!ref->as_string() ||
                !(message.input_reference = EventId::parse(*ref->as_string()))) {
                restore_error_ =
                    role_error(ErrorCode::DataLoss, "invalid reminder input reference");
                return;
            }
        }
        pending_messages_.emplace(message.id, std::move(message));
    }
    std::vector<PendingMessage> pending;
    for (const auto &[id, message] : pending_messages_)
        pending.push_back(message);
    std::ranges::sort(pending, {}, &PendingMessage::send_at);
    for (const auto &message : pending)
        (void)arm_scheduled(message);
}

void AgentRoleRuntime::refresh_message_context(AgentRole role, const std::string &content,
                                               const OperationContext &caller,
                                               std::optional<EventId> external_input) {
    auto query = message_body(content);
    if (query.empty())
        return;
    if (auto refreshed =
            refresh_role_context(role, std::move(query), caller, true, external_input);
        !refreshed)
        (void)append_event("MiraAgentContextRetrievalDegraded",
                           JsonValue::Object{{"role", agent_role_name(role)},
                                             {"reason", refreshed.error().safe_message}},
                           caller);
}

Result<std::uint64_t> AgentRoleRuntime::receive(AgentRole role, std::string input_id,
                                                std::string content, const OperationContext &caller,
                                                std::shared_ptr<TaskAgentRuntime> tasks,
                                                std::uint64_t stored_bytes,
                                                std::optional<EventId> revisit) {
    std::lock_guard lock(mutex_);
    auto *target = active_role(role);
    if (!target || closed_ || target->stopping)
        return role_error(ErrorCode::InvalidState, "role is stopping or closed");
    auto &active = *target;
    if (active.failure)
        return *active.failure;
    if (caller.cancelled_or_expired(Timestamp::now()))
        return role_error(caller.cancelled() ? ErrorCode::Cancelled : ErrorCode::DeadlineExceeded,
                          "sender interrupted before message admission");
    loop_support::Inbox::OriginalReader read;
    const auto bytes = stored_bytes ? stored_bytes : content.size();
    if (stored_bytes || revisit) {
        const auto id = revisit ? revisit : EventId::parse(input_id);
        if (!id || !read_input_)
            return role_error(ErrorCode::InvalidArgument, "invalid external input reference");
        std::optional<std::string> note;
        if (revisit) {
            note = std::move(content);
            read.acknowledge_reminder = [this, input_id] { return record_delivery(input_id, {}); };
        }
        read.load = [this, id = *id,
                     note = std::move(note)]() -> Result<loop_support::Inbox::Original> {
            auto raw = read_input_(id);
            if (!raw)
                return raw.error();
            auto display = outward_inbox::preview(id, raw.value(), note);
            if (!display)
                return display.error();
            return loop_support::Inbox::Original{id, std::move(display).value(),
                                                 digest_string(raw.value())};
        };
    }
    // This is an attempt, not an acceptance: either the queue or Kairo may refuse it.
    if (auto logged =
            append_event("MiraAgentRoleMessageOffered",
                         JsonValue::Object{{"role", agent_role_name(role)},
                                           {"input_id", input_id},
                                           {"content_bytes", static_cast<std::int64_t>(bytes)}},
                         caller, active.spec.task_id);
        !logged)
        return logged.error();
    if (active.loop) {
        if (auto queued = active.loop->enqueue_user_message(std::move(content), std::move(read));
            !queued)
            return queued.error();
        return ++active.sequence;
    }

    auto tools = role_tools(role, tasks);
    if (!tools)
        return tools.error();
    auto config = conversation_;
    config.system_prompt = ConversationSystemPrompt{"Mira: " + agent_role_name(role) + " agent.",
                                                    "mira." + agent_role_name(role) + ".system.v1"};
    config.turn_boundary = [this, role](std::span<const loop_support::Inbox::Injection> batch,
                                        const OperationContext &context) {
        begin_role_context_generation(role, context);
        for (const auto &message : batch)
            refresh_message_context(role, message.part.text, context, message.original_id);
    };
    auto loop = std::make_unique<ConversationLoop>(*gateway_, std::move(config), &active.history);
    loop->set_event_store(events_, runtime_id_, event_session_);
    loop->set_tool_registry(std::move(tools.value()));
    if (auto queued = loop->enqueue_user_message(std::move(content), std::move(read)); !queued)
        return queued.error();

    // stop() joins the worker, but Kairo keeps its name and callback until
    // Executor shutdown. A reopened runtime shares its durable identity but
    // must not restart the previous owner's callback. Register once per role.
    kairo::ExecutorResult start;
    try {
        if (active.worker) {
            active.worker->stop();
            start = executor_.start_blocking_io_worker(active.worker->name());
        } else {
            kairo::BlockingWorkerSpec worker;
            worker.name = "mira-role-" + agent_role_name(role) + "-" +
                          OperationId::generate().to_string();
            worker.config.thread_name = worker.name;
            // Do not wait for readiness under the admission lock.
            worker.config.startup_timeout = std::chrono::milliseconds::zero();
            worker.worker = std::make_unique<subagent_support::Worker>(
                [weak = weak_from_this(), role](kairo::StopToken stop) {
                    if (auto owner = weak.lock())
                        owner->run_turn(*owner->active_role(role), stop);
                },
                [] {});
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
        context.operation = OperationId::generate();
        const auto before = active.history.size();
        lock.unlock();
        Result<ConversationLoopResult> result{role_error(ErrorCode::Internal, "role loop failed")};
        try {
            // Refresh only settled history, outside the admission lock and never
            // between a tool call and its continuation in this run.
            Result<void> refreshed;
            if (spec.role == AgentRole::Outward && originals_may_have_changed_ &&
                originals_may_have_changed_())
                refreshed = outward_inbox::checkpoint_inputs(active.history, read_input_,
                                                             read_publication_);
            if (!refreshed)
                result = refreshed.error();
            else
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
        const auto history_end = active.history_offset + active.history.size();
        lock.unlock();
        Result<AppendReceipt> recorded{role_error(ErrorCode::Internal, "role settlement recording failed")};
        try {
            JsonValue::Object payload{
                {"role", agent_role_name(spec.role)},
                {"run", context.operation.to_string()},
                {"history_end", static_cast<std::int64_t>(history_end)},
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
        if (recorded && spec.role == AgentRole::Outward && outward_settled_) {
            const std::vector<EventId> empty;
            auto saved = outward_settled_(result ? result.value().publication_receipts : empty);
            if (!saved)
                (void)append_event(
                    "MiraAgentRoleMemoryRecordFailed",
                    JsonValue::Object{{"role", "outward"}, {"reason", saved.error().safe_message}},
                    context, spec.task_id);
        }
        Result<void> memory_recorded;
        if (recorded && !stop.stop_requested() && result &&
            result.value().outcome != ConversationOutcome::Cancelled &&
            role_memory_window_ready(spec.role, result.value())) {
            memory_recorded = record_role_memory_if_safe(
                spec.role, recorded.value().session_sequence, result.value(), context);
            if (!memory_recorded)
                (void)append_event(
                    "MiraAgentRoleMemoryRecordFailed",
                    JsonValue::Object{{"role", agent_role_name(spec.role)},
                                      {"reason", memory_recorded.error().safe_message}},
                    context, spec.task_id);
        }
        // The same decision that retained this turn's history commits its checkpoint.
        // A later stop prevents another turn, not completion of this one.
        Result<void> checkpoint;
        if (!cancelled)
            checkpoint = persist_role_checkpoint(spec.role, /*settling_turn=*/true);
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

Result<void> AgentRoleRuntime::close(std::chrono::milliseconds timeout) {
    const std::lock_guard serialize(close_mutex_);
    std::vector<std::shared_future<void>> timer_futures;
    {
        std::lock_guard lock(mutex_);
        closed_ = true;
        // Stop new work before draining timers; workers finish any committed turn below.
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
                                  "role runtime is waiting for scheduled message cleanup", true);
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
        if (!close_cv_.wait_until(lock, timer_deadline,
                                  [&] { return !outward_active_.loop && !decision_active_.loop; }))
            return role_error(ErrorCode::DeadlineExceeded,
                              "role runtime is waiting for cooperative loop cleanup", true);
    }
    if (outward_active_.worker && outward_active_.worker->started())
        outward_active_.worker->stop();
    if (decision_active_.worker && decision_active_.worker->started())
        decision_active_.worker->stop();
    // A completed turn's failure is not a reason to wait for the worker again.
    for (const auto *active : {&outward_active_, &decision_active_}) {
        if (active->failure) {
            auto failure = *active->failure;
            failure.retryable = false;
            return failure;
        }
    }
    return {};
}

} // namespace mira
