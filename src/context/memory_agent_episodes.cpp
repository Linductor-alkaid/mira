#include "memory_agent_enrichment.hpp"

#include "context_support.hpp"
#include <mira/action_journal_internal.hpp>

#include <algorithm>

namespace mira::memory_agent_detail {
namespace {
std::string field(const JsonValue &body, const char *key) {
    const auto *value = body.find(key);
    return value && value->is_string() ? *value->as_string() : std::string{};
}

std::string action_summary(const EventEnvelope &event, const AgentLoopSpec &work) {
    const auto action = journal_internal::parse(event.payload.data);
    if (!action || action->task_id != work.task_id || action->task_epoch != work.task_epoch ||
        action->target.type != "input")
        return {};
    std::string phase;
    const auto &type = event.payload.type;
    if (type == "ActionPrepared")
        phase = "prepared";
    else if (type == "ActionDispatchStarted")
        phase = "dispatch started";
    else if (type == "ActionExecutionUncertain")
        phase = "uncertain";
    else if (type == "ActionReceipt" &&
             (action->suffix == "completed" || action->suffix == "rejected"))
        phase = "platform receipt " + action->suffix;
    else
        return {};
    return "input action " + phase + " " + action->action_id.to_string();
}

// Render only native facts. In particular neither a tool's arguments nor its
// output, the action journal's reason, or an internal message body is copied.
std::string summary(const EventEnvelope &event, const AgentLoopSpec &work) {
    const auto &type = event.payload.type;
    const auto role = agent_role_name(work.role);
    if (work.role == AgentRole::Task && type.starts_with("Action"))
        return action_summary(event, work);
    if (type != "ToolExecuted" && type != "ToolSkipped" && type != "TaskDecision" &&
        type != "VerificationResult" && type != "LoopSettled" && type != "MiraTaskAgentSettled" &&
        type != "MiraAgentRoleLoopSettled" && type != "RoleMessageInjected")
        return {};
    const auto parsed = parse_json(event.payload.data);
    if (!parsed)
        return {};
    const auto &body = parsed.value();
    if (type == "MiraAgentRoleLoopSettled" && work.role == AgentRole::Decision &&
        field(body, "role") == role) {
        const auto run = OperationId::parse(field(body, "run"));
        const auto outcome = field(body, "outcome");
        if (!run || run->is_nil() ||
            (outcome != "Answered" && outcome != "Failed" && outcome != "Cancelled" &&
             outcome != "error"))
            return {};
        return "internal decision turn " + outcome + " run " + run->to_string();
    }
    if (field(body, "task_id") != work.task_id.to_string())
        return {};
    if (type == "MiraTaskAgentSettled" && work.role == AgentRole::Task) {
        if (body.find("settlement_error"))
            return "task settlement failed";
        const auto outcome = field(body, "outcome");
        if (outcome != "Completed" && outcome != "Failed" && outcome != "Cancelled" &&
            outcome != "error")
            return {};
        return "task loop outcome " + outcome;
    }
    const auto *epoch = body.find("task_epoch");
    const auto *detail = body.find("detail");
    if (!detail || !epoch || epoch->as_integer() != static_cast<std::int64_t>(work.task_epoch) ||
        field(body, "agent_role") != role)
        return {};
    if (type == "RoleMessageInjected" && !detail->find("original_digest")) {
        const auto envelope = parse_json(field(*detail, "text"));
        if (!envelope)
            return {};
        const auto sender = field(envelope.value(), "sender");
        if (sender != "outward" && sender != "decision" && sender != "task")
            return {};
        return "internal message injected from " + sender + " to " + role;
    }
    if (type == "ToolExecuted" || type == "ToolSkipped") {
        const auto name = field(*detail, "wire_name");
        const auto op = OperationId::parse(field(*detail, "operation_id"));
        const auto *failed = detail->find("failed");
        if (!op || op->is_nil() || !failed || !failed->is_boolean() || name.empty() ||
            name.size() > 128 || name == "publish_external" ||
            name.find_first_not_of(
                "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_.-") !=
                std::string::npos)
            return {};
        const auto *uncertain = detail->find("execution_uncertain");
        const auto state = type == "ToolSkipped"                                  ? "skipped"
                           : uncertain && uncertain->as_boolean().value_or(false) ? "uncertain"
                           : *failed->as_boolean()                                ? "failed"
                                                                                  : "succeeded";
        auto text = role + " tool " + name + " " + state + " operation " + op->to_string();
        if (name == "create_task" && !*failed->as_boolean())
            if (const auto task = TaskId::parse(field(*detail, "created_task_id")))
                text += " created task " + task->to_string();
        return text;
    }
    if (work.role != AgentRole::Task)
        return {};
    if (type == "TaskDecision") {
        const auto action = field(*detail, "action");
        constexpr std::string_view actions[] = {"tap",  "long_press", "swipe", "type",
                                                "back", "home",       "done",  "fail"};
        if (std::ranges::find(actions, action) != std::end(actions))
            return "task decision " + action;
    }
    if (type == "VerificationResult") {
        const auto id = ActionId::parse(field(*detail, "action_id"));
        const auto *confirmed = detail->find("effect_confirmed");
        if (id && !id->is_nil() && confirmed && confirmed->as_boolean().value_or(false))
            return "input action verification model confirmed " + id->to_string();
    }
    if (type == "LoopSettled")
        if (const auto *pending = detail->find("unverified_action"))
            if (const auto id = ActionId::parse(field(*pending, "action_id")); id && !id->is_nil())
                return "input action effect unconfirmed " + id->to_string();
    return {};
}
} // namespace

void bind_episodes(const MemoryWorkBinding &binding, RuntimeId runtime, const MemoryScope &scope,
                   const MemoryAgentInput &input, std::vector<MemoryCandidate> &items) {
    const auto &work = binding.work;
    const MemoryScope agent{MemoryScopeKind::Agent, "mira",
                            binding.principal.tenant_id.to_string()};
    const MemoryScope task{MemoryScopeKind::Task, work.task_id.to_string(), agent.tenant_id};
    if (std::ranges::find(binding.scopes, agent) == binding.scopes.end() ||
        (work.role == AgentRole::Task ? scope != task : scope != agent))
        return;
    for (const auto &event : input.events) {
        // A role handoff can contain other tasks' events. Only the original
        // owner records them, even if their evidence spans multiple pages.
        if (event.runtime_id != runtime || event.session_id != work.session_id ||
            event.task_id != work.task_id || event.event_id.is_nil() ||
            event.timestamp_origin == EventTimestampOrigin::UnavailableLegacy ||
            (event.payload.classification != EventClass::State &&
             event.payload.classification != EventClass::Critical))
            continue;
        const auto text = summary(event, work);
        if (text.empty())
            continue;
        MemoryCandidate item;
        auto &record = item.proposed;
        record.scope = agent;
        record.kind = MemoryKind::Episode;
        record.id = MemoryId{
            context_asset_id_from_seed("mira.native.episode.v1|" + event.event_id.to_string())
                .value};
        record.statement = "episode " + event.event_id.to_string() + "=" + text + " work " +
                           work.task_id.to_string();
        record.provenance = item.evidence = {event.event_id};
        record.verification = MemoryVerification::Observed;
        record.confidence = 1.0F;
        record.recorded_at = record.validity.valid_from =
            std::chrono::time_point_cast<std::chrono::system_clock::duration>(event.timestamp.wall);
        item.selection_id = MutationId{record.id.value};
        items.push_back(std::move(item));
    }
}
} // namespace mira::memory_agent_detail
