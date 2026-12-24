#include <mira/agent_role_runtime.hpp>
#include <mira/json.hpp>
#include <mira/runtime.hpp>

#include <kairo/executor.hpp>

#include <utility>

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

} // namespace

AgentRoleRuntime::AgentRoleRuntime(MiraRuntime &runtime, kairo::Executor &executor,
                                   RuntimeId runtime_id, AgentRoleRuntimeConfig config)
    : runtime_(runtime), executor_(executor), runtime_id_(runtime_id),
      event_session_(SessionId::generate()), events_(std::move(config.events)) {}

AgentRoleRuntime::~AgentRoleRuntime() {
    (void)close(std::chrono::milliseconds::zero());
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

Result<ExternalAgentReceipt>
AgentRoleRuntime::accept_external(ExternalAgentMessage message, const OperationContext &context) {
    if (message.input_id.empty() || message.content.empty())
        return role_error(ErrorCode::InvalidArgument, "external message id and content are required");
    std::lock_guard lock(mutex_);
    if (closed_)
        return role_error(ErrorCode::InvalidState, "agent role runtime is closed");

    const auto sequence = ++outward_sequence_;
    const auto id = message.input_id;
    const auto summary = bounded_summary(message.content);
    if (auto appended = append_entry(AgentRole::Outward, Entry{id, AgentRole::Outward, summary,
                                                                sequence});
        !appended)
        return appended.error();
    if (auto event = append_event(
            "MiraAgentRoleExternalAccepted",
            JsonValue::Object{{"role", "outward"}, {"input_id", id},
                              {"sequence", static_cast<std::int64_t>(sequence)},
                              {"content_bytes", static_cast<std::int64_t>(message.content.size())}},
            context);
        !event)
        return event.error();

    // Admission does not wake the decision role. The outward role must make a
    // separate explicit offer when the accepted fact is relevant to Mira's
    // decision. This prevents an external message from implicitly creating a
    // task or forcing every role to run.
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
    if (auto appended = append_entry(AgentRole::Decision,
                                     Entry{signal.input_id, AgentRole::Outward,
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
    task_context_.push_back(Entry{activated.value().task.to_string(), AgentRole::Decision,
                                  "decision-dispatched", 0});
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
    if (auto appended = append_entry(AgentRole::Memory,
                                     Entry{std::move(record_id), source, summary, 0});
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

Result<void> AgentRoleRuntime::close(std::chrono::milliseconds) {
    std::lock_guard lock(mutex_);
    closed_ = true;
    return {};
}

} // namespace mira
