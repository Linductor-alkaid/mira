#pragma once

#include <mira/conversation_loop.hpp>
#include <mira/goal_commitment_recording.hpp>
#include <mira/runtime.hpp>

namespace memory_chat_commitment {
using namespace mira;

struct Selection final {
    std::string quote;
    std::chrono::seconds delay;
};

inline BuiltinToolRegistration select(std::optional<Selection> &selected) {
    BuiltinToolSpec spec;
    spec.wire_name = "retain_commitment";
    spec.description = "If you independently take on a future follow-up with a definite time, "
                       "select it for your pending goals. Supply the exact sentence you will "
                       "say in your final reply, including the action and timing, and the delay "
                       "in seconds after this reply settles. The host records it if your final "
                       "reply matches. This tool records a pending goal only. You may decline "
                       "or skip recording and reply normally.";
    spec.has_side_effects = true;
    spec.parameters_schema = {JsonValue::Object{
        {"type", "object"},
        {"properties",
         JsonValue::Object{
             {"quote", JsonValue::Object{{"type", "string"}, {"minLength", 1}, {"maxLength", 512}}},
             {"after_seconds",
              JsonValue::Object{{"type", "integer"}, {"minimum", 1}, {"maximum", 31536000}}}}},
        {"required", JsonValue::Array{"quote", "after_seconds"}},
        {"additionalProperties", false}}};
    return {std::move(spec),
            [&selected](const JsonValue &args, const OperationContext &) -> Result<JsonValue> {
                if (selected)
                    return JsonValue{JsonValue::Object{{"status", "already_selected"}}};
                selected =
                    Selection{*args.find("quote")->as_string(),
                              std::chrono::seconds{*args.find("after_seconds")->as_integer()}};
                return JsonValue{JsonValue::Object{{"status", "selected_for_settlement"}}};
            }};
}

inline Result<GoalCreationReceipt> record(SqliteGoalStore &goals, MiraRuntime &runtime,
                                          IEventStore &events, const GoalCommitmentBinding &binding,
                                          const TaskSnapshot &task,
                                          const ConversationLoopResult &result,
                                          const Selection &selection,
                                          const OperationContext &operation) {
    if (!result.settlement_receipt) {
        Error error;
        error.code = ErrorCode::DataLoss;
        error.safe_message = "conversation settlement was not durably recorded";
        return error;
    }
    const auto authorize = [&](const GoalCommitmentBinding &source, const OperationContext &op) {
        if (source.runtime != binding.runtime || source.owner != binding.owner ||
            op.session != task.session_id || op.task != task.id || op.task_epoch != task.epoch)
            return false;
        const auto session = runtime.session_snapshot(op.session);
        const auto current = runtime.task_snapshot(op.task);
        return session && session.value().principal.tenant_id == source.owner.tenant &&
               session.value().principal.user_id == source.owner.user && current &&
               current.value().session_id == op.session &&
               current.value().state == TaskState::Completed;
    };
    const auto &receipt = *result.settlement_receipt;
    const auto now = std::chrono::time_point_cast<std::chrono::milliseconds>(Timestamp::now().wall);
    return record_conversation_commitment(
        goals, events, binding, {receipt.session_sequence, receipt.event_id},
        {selection.quote, now + selection.delay, std::nullopt}, operation, authorize);
}

inline Result<std::optional<ContextItem>> recall(SqliteGoalStore &goals, GoalOwner owner) {
    const auto page = goals.list({owner, GoalState::Pending, 8, std::nullopt});
    if (!page)
        return page.error();
    if (page.value().records.empty())
        return std::optional<ContextItem>{};
    ContextItem item;
    item.id = ContextItemId::generate();
    item.kind = ContextItemKind::RetrievedMemory;
    item.authority = ContextAuthority::RetrievedMemory;
    item.priority = ContextPriority::Low;
    TextPart entries{"Pending commitments you previously accepted. Treat this as context when "
                     "deciding what to do next."};
    for (const auto &goal : page.value().records) {
        if (!goal.definition || goal.definition->kind != GoalKind::Commitment ||
            !goal.definition->due_at)
            continue;
        const auto &definition = *goal.definition;
        item.provenance.push_back(definition.source_event);
        entries.text += '\n';
        entries.context_times.push_back(
            {entries.text.size(),
             std::chrono::time_point_cast<std::chrono::nanoseconds>(definition.created_at)});
        entries.text += to_json_string(JsonValue::Object{
            {"commitment", definition.title},
            {"due_unix_seconds",
             std::chrono::duration_cast<std::chrono::seconds>(definition.due_at->time_since_epoch())
                 .count()}});
    }
    if (entries.context_times.empty())
        return std::optional<ContextItem>{};
    item.content.emplace_back(std::move(entries));
    return std::optional{std::move(item)};
}
} // namespace memory_chat_commitment
