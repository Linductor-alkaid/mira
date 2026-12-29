#include <mira/behavior_experience.hpp>

#include <mira/action_journal_internal.hpp>
#include <mira/json.hpp>

#include <iterator>
#include <string_view>

namespace mira {
namespace {

Error experience_error(std::string message) {
    Error error;
    error.code = ErrorCode::DataLoss;
    error.domain = "mira.behavior_experience";
    error.safe_message = std::move(message);
    return error;
}

bool recognized(std::string_view type) {
    return type == "ToolExecuted" || type == "ToolSkipped" ||
           type == "MiraExternalPublicationResolved" || type == "ObservationRecorded" ||
           type == "RecoveryObservationRecorded" || type == "VerificationResult" ||
           type == "RecoveryVerificationResult" || type == "ActionPrepared" ||
           type == "ActionDispatchStarted" || type == "ActionReceipt" ||
           type == "ActionExecutionUncertain" || type == "LoopSettled" ||
           type == "MiraAgentRoleLoopSettled" || type == "MiraTaskAgentSettled";
}

const JsonValue *detail(const JsonValue &body, std::string_view) {
    if (const auto *nested = body.find("detail"); nested != nullptr)
        return nested;
    return &body;
}

const std::string *required_string(const JsonValue &body, std::string_view key) {
    const auto *value = body.find(key);
    return value != nullptr && value->is_string() && !value->as_string()->empty()
               ? value->as_string()
               : nullptr;
}

BehaviorExperienceEntry base(const EventEnvelope &event, BehaviorExperienceKind kind) {
    BehaviorExperienceEntry entry;
    entry.kind = kind;
    entry.source = event.event_id;
    entry.session_sequence = event.session_sequence;
    entry.task = event.task_id;
    entry.recorded_at = event.timestamp;
    entry.event_type = event.payload.type;
    return entry;
}

Result<BehaviorExperienceEntry> project(const EventEnvelope &event) {
    const auto &type = event.payload.type;
    if (type == "ActionPrepared" || type == "ActionDispatchStarted" || type == "ActionReceipt" ||
        type == "ActionExecutionUncertain") {
        const auto parsed = journal_internal::parse(event.payload.data);
        if (!parsed || event.task_id != parsed->task_id)
            return experience_error(type + " payload is not a valid action journal record");
        auto entry = base(event, BehaviorExperienceKind::Action);
        const auto action_id = parsed->action_id.to_string();
        const auto &target_type = parsed->target.type;
        if (type == "ActionPrepared")
            entry.summary = "action prepared: " + target_type + " " + action_id;
        else if (type == "ActionDispatchStarted")
            entry.summary = "action dispatched: " + target_type + " " + action_id;
        else if (type == "ActionReceipt")
            entry.summary = "action receipt: " + target_type + " " + action_id +
                            (parsed->suffix.empty() ? std::string{} : " (" + parsed->suffix + ")");
        else
            entry.summary = "action uncertain: " + target_type + " " + action_id +
                            (parsed->suffix.empty() ? std::string{} : " (" + parsed->suffix + ")");
        return entry;
    }

    const auto parsed = parse_json(event.payload.data);
    if (!parsed)
        return experience_error(type + " payload is not valid JSON");
    const auto *body = detail(parsed.value(), type);
    if (body == nullptr || !body->is_object())
        return experience_error(type + " payload has no object detail");

    if (type == "MiraExternalPublicationResolved") {
        const auto *operation = required_string(*body, "operation_id");
        const auto *state = required_string(*body, "state");
        if (!operation || !OperationId::parse(*operation) || !state ||
            (*state != "delivered" && *state != "not_sent"))
            return experience_error("invalid publication resolution");
        auto entry = base(event, BehaviorExperienceKind::Tool);
        entry.summary = "publish_external confirmed: " + *state;
        return entry;
    }

    if (type == "ToolExecuted" || type == "ToolSkipped") {
        const auto *wire = required_string(*body, "wire_name");
        const auto *failed = body->find("failed");
        if (wire == nullptr || failed == nullptr || !failed->is_boolean())
            return experience_error(type + " payload has invalid tool detail");
        auto entry = base(event, BehaviorExperienceKind::Tool);
        const auto *uncertain = body->find("execution_uncertain");
        if (type == "ToolSkipped")
            entry.summary = "tool skipped: " + *wire;
        else if (uncertain && uncertain->as_boolean() == true)
            entry.summary = "tool execution uncertain: " + *wire;
        else if (failed->as_boolean().value())
            entry.summary = "tool executed (failed): " + *wire;
        else
            entry.summary = "tool executed: " + *wire;
        return entry;
    }

    if (type == "ObservationRecorded" || type == "RecoveryObservationRecorded") {
        const auto *observation = required_string(*body, "observation_id");
        if (observation == nullptr)
            return experience_error(type + " payload has invalid observation identity");
        if (const auto *digest = body->find("digest");
            digest != nullptr && (!digest->is_string() || digest->as_string()->empty()))
            return experience_error(type + " payload has invalid digest");
        auto entry = base(event, BehaviorExperienceKind::Observation);
        entry.summary = (type == "RecoveryObservationRecorded" ? "recovery observation: "
                                                                  : "observation: ") +
                        *observation;
        return entry;
    }

    if (type == "VerificationResult" || type == "RecoveryVerificationResult") {
        const auto *verdict = required_string(*body, "verdict");
        if (verdict == nullptr)
            return experience_error(type + " payload has invalid verdict");
        if (type == "VerificationResult" && required_string(*body, "action_id") == nullptr)
            return experience_error(type + " payload has invalid action identity");
        auto entry = base(event, BehaviorExperienceKind::Verification);
        entry.summary = (type == "RecoveryVerificationResult" ? "recovery verification: "
                                                                  : "verification: ") +
                        *verdict;
        return entry;
    }

    if (type == "LoopSettled" || type == "MiraAgentRoleLoopSettled" ||
        type == "MiraTaskAgentSettled") {
        const auto *outcome = required_string(*body, "outcome");
        if (outcome == nullptr)
            return experience_error(type + " payload has invalid outcome");
        if (type == "MiraTaskAgentSettled") {
            const auto *task_id = required_string(*body, "task_id");
            const auto parsed_task = task_id ? TaskId::parse(*task_id) : std::nullopt;
            if (!parsed_task || !event.task_id || *event.task_id != *parsed_task)
                return experience_error(type + " payload has invalid task identity");
        }
        auto entry = base(event, BehaviorExperienceKind::Settlement);
        if (type == "LoopSettled") {
            entry.summary = "loop settled: " + *outcome;
            if (const auto *pending = body->find("unverified_action")) {
                const auto *id = required_string(*pending, "action_id");
                const auto *reason = required_string(*pending, "reason");
                if (!id || !reason)
                    return experience_error("LoopSettled has incomplete unverified action detail");
                entry.summary += "; unverified action: " + *id + " (" + *reason + ")";
            }
        } else if (type == "MiraAgentRoleLoopSettled")
            entry.summary = "role loop settled: " + *outcome;
        else if (body->find("settlement_error"))
            entry.summary = "task settlement failed; loop outcome: " + *outcome;
        else
            entry.summary = "task settled: " + *outcome;
        return entry;
    }

    return experience_error(type + " is not supported by the experience reducer");
}

} // namespace

Result<std::vector<BehaviorExperienceEntry>>
project_behavior_experience(std::span<const EventEnvelope> events, std::optional<TaskId> task) {
    std::vector<BehaviorExperienceEntry> entries;
    entries.reserve(events.size());
    for (const auto &event : events) {
        if (task && event.task_id != task)
            continue;
        if (!recognized(event.payload.type))
            continue;
        auto projected = project(event);
        if (!projected)
            return projected.error();
        entries.push_back(std::move(projected).value());
    }
    return entries;
}

Result<std::vector<BehaviorExperienceEntry>>
build_behavior_experience(const IEventStore &store, SessionId session, std::optional<TaskId> task) {
    if (session.is_nil())
        return experience_error("behavior experience requires a valid session");
    std::vector<BehaviorExperienceEntry> entries;
    std::optional<SessionSequence> after;
    while (true) {
        const auto page = store.read({session, after, 1024});
        if (!page)
            return page.error();
        auto projected = project_behavior_experience(page.value().events, task);
        if (!projected)
            return projected.error();
        entries.insert(entries.end(), std::make_move_iterator(projected.value().begin()),
                       std::make_move_iterator(projected.value().end()));
        if (!page.value().has_more || page.value().events.empty())
            break;
        after = page.value().events.back().session_sequence;
    }
    return entries;
}

} // namespace mira
