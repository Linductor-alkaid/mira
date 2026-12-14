#pragma once

#include <mira/conversation_loop.hpp>
#include <mira/goal_commitment_recording.hpp>
#include <mira/runtime.hpp>

#include <cstdint>

namespace mira::dialog_commitment {

struct Selection final {
    std::string quote;
    std::chrono::seconds delay;
    std::optional<std::chrono::seconds> interval;
};

inline BuiltinToolRegistration select(std::optional<Selection> &selected, bool recurring) {
    BuiltinToolSpec spec;
    spec.wire_name = recurring ? "retain_recurring_commitment" : "retain_commitment";
    spec.description = recurring
                           ? "Select a follow-up you independently accept at fixed intervals. "
                             "Set interval_seconds to the time between follow-ups. "
                           : "Select a one-time follow-up you independently accept. ";
    spec.description += "Supply the exact sentence you will say in your final reply, including "
                        "the action and timing. Set after_seconds to the delay from settlement "
                        "to the first follow-up. Mira records your selection if your delivered "
                        "reply matches. You may decline or skip recording.";
    spec.has_side_effects = true;
    const JsonValue seconds =
        JsonValue::Object{{"type", "integer"}, {"minimum", 1}, {"maximum", 31536000}};
    JsonValue::Object properties{
        {"quote", JsonValue::Object{{"type", "string"}, {"minLength", 1}, {"maxLength", 512}}},
        {"after_seconds", seconds}};
    JsonValue::Array required{"quote", "after_seconds"};
    if (recurring) {
        properties.emplace_back("interval_seconds", seconds);
        required.emplace_back("interval_seconds");
    }
    spec.parameters_schema = {JsonValue::Object{{"type", "object"},
                                                {"properties", std::move(properties)},
                                                {"required", std::move(required)},
                                                {"additionalProperties", false}}};
    return {std::move(spec),
            [&selected](const JsonValue &args, const OperationContext &) -> Result<JsonValue> {
                if (selected)
                    return JsonValue{JsonValue::Object{{"status", "already_selected"}}};
                selected = Selection{
                    *args.find("quote")->as_string(),
                    std::chrono::seconds{*args.find("after_seconds")->as_integer()}, std::nullopt};
                if (const auto *interval = args.find("interval_seconds"))
                    selected->interval = std::chrono::seconds{*interval->as_integer()};
                return JsonValue{JsonValue::Object{{"status", "selected_for_settlement"}}};
            }};
}

struct Recorded final {
    Id128 id;
    EventId source;
};

inline Result<Recorded> record(SqliteGoalStore &goals, MiraRuntime &runtime, IEventStore &events,
                               const GoalCommitmentBinding &binding, const TaskSnapshot &task,
                               const ConversationLoopResult &result, const Selection &selection,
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
    const GoalCommitmentSource source{receipt.session_sequence, receipt.event_id};
    const auto first_at = now + selection.delay;
    if (selection.interval) {
        const auto plan = record_conversation_recurring_plan(
            goals, events, binding, source, {selection.quote, first_at, *selection.interval},
            operation, authorize);
        if (!plan)
            return plan.error();
        return Recorded{plan.value().record.key.id, plan.value().record.definition->source_event};
    }
    const auto goal = record_conversation_commitment(goals, events, binding, source,
                                                     {selection.quote, first_at, std::nullopt},
                                                     operation, authorize);
    if (!goal)
        return goal.error();
    return Recorded{goal.value().record.key.id, goal.value().record.definition->source_event};
}

inline Result<std::optional<ContextItem>> recall_one_time(SqliteGoalStore &goals, GoalOwner owner) {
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
        const std::int64_t due_seconds =
            std::chrono::duration_cast<std::chrono::seconds>(definition.due_at->time_since_epoch())
                .count();
        entries.text += to_json_string(
            JsonValue::Object{{"commitment", definition.title}, {"due_unix_seconds", due_seconds}});
    }
    if (entries.context_times.empty())
        return std::optional<ContextItem>{};
    item.content.emplace_back(std::move(entries));
    return std::optional{std::move(item)};
}

inline Result<std::vector<ContextItem>> recall(SqliteGoalStore &goals, GoalOwner owner) {
    auto one_time = recall_one_time(goals, owner);
    if (!one_time)
        return one_time.error();
    auto active = goals.list_active_plans({owner, 8, std::nullopt});
    if (!active)
        return active.error();
    std::vector<ContextItem> items;
    if (one_time.value())
        items.push_back(std::move(*one_time.value()));
    if (active.value().records.empty())
        return items;

    ContextItem item;
    item.id = ContextItemId::generate();
    item.kind = ContextItemKind::RetrievedMemory;
    item.authority = ContextAuthority::RetrievedMemory;
    item.priority = ContextPriority::Low;
    TextPart entries{"Active recurring commitments you previously accepted. Treat this as context "
                     "when deciding what to do next."};
    if (active.value().next)
        entries.text += " Only the first eight plans are shown.";
    for (const auto &plan : active.value().records) {
        const auto &definition = *plan.definition;
        item.provenance.push_back(definition.source_event);
        JsonValue::Object fields{
            {"recurring_commitment", definition.title},
            {"next_unix_ms", plan.next_at ? JsonValue{static_cast<std::int64_t>(
                                                plan.next_at->time_since_epoch().count())}
                                          : JsonValue{}}};
        if (definition.calendar) {
            const auto &rule = *definition.calendar;
            fields.emplace_back("time_zone", rule.time_zone);
            fields.emplace_back("local_minute_of_day",
                                static_cast<std::int64_t>(rule.local_time_of_day.count()));
            JsonValue::Array days;
            constexpr std::string_view names[]{"Monday", "Tuesday",  "Wednesday", "Thursday",
                                               "Friday", "Saturday", "Sunday"};
            for (std::size_t day = 0; day < std::size(names); ++day)
                if ((rule.weekdays & (1u << day)) != 0)
                    days.emplace_back(std::string(names[day]));
            fields.emplace_back("weekdays", std::move(days));
        } else {
            fields.emplace_back("interval_ms",
                                static_cast<std::int64_t>(definition.interval.count()));
        }
        entries.text += '\n';
        entries.text += to_json_string(JsonValue{std::move(fields)});
    }
    item.content.emplace_back(std::move(entries));
    items.push_back(std::move(item));
    return items;
}
} // namespace mira::dialog_commitment
