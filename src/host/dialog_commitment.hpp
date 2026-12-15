#pragma once

#include <mira/conversation_loop.hpp>
#include <mira/goal_commitment_recording.hpp>
#include <mira/runtime.hpp>

#include <algorithm>
#include <cstdint>

namespace mira::dialog_commitment {

inline BuiltinToolRegistration select(std::optional<FollowUpDecision> &selected,
                                      DelegationSnapshot snapshot) {
    BuiltinToolSpec spec;
    spec.wire_name = "decide_follow_up";
    spec.description =
        "Independently accept, decline or counter a request for a future text follow-up. "
        "Quote the exact sentence you will deliver once in your final reply. For accept, "
        "include the action and timing. Set after_seconds to a positive delay from the reply, "
        "and interval_seconds to 0 for one-time or a positive fixed interval. For decline "
        "or counter set both times to 0. Only an accepted and delivered match schedules work.";
    spec.has_side_effects = true;
    const JsonValue seconds =
        JsonValue::Object{{"type", "integer"}, {"minimum", 0}, {"maximum", 31536000}};
    JsonValue::Object properties{
        {"choice", JsonValue::Object{{"type", "string"},
                                     {"enum", JsonValue::Array{"accept", "decline", "counter"}}}},
        {"quote", JsonValue::Object{{"type", "string"}, {"minLength", 1}, {"maxLength", 512}}},
        {"after_seconds", seconds},
        {"interval_seconds", seconds}};
    spec.parameters_schema = {JsonValue::Object{
        {"type", "object"},
        {"properties", std::move(properties)},
        {"required", JsonValue::Array{"choice", "quote", "after_seconds", "interval_seconds"}},
        {"additionalProperties", false}}};
    return {std::move(spec),
            [&selected, snapshot](const JsonValue &args,
                                  const OperationContext &) -> Result<JsonValue> {
                if (selected)
                    return JsonValue{JsonValue::Object{{"status", "already_selected"}}};
                const auto &choice = *args.find("choice")->as_string();
                const auto after = *args.find("after_seconds")->as_integer();
                const auto interval = *args.find("interval_seconds")->as_integer();
                if (choice == "accept" ? after == 0 : after != 0 || interval != 0)
                    return JsonValue{JsonValue::Object{{"status", "invalid_timing"}}};
                selected =
                    FollowUpDecision{snapshot,
                                     choice == "accept"    ? DelegationChoice::Accept
                                     : choice == "counter" ? DelegationChoice::Counter
                                                           : DelegationChoice::Decline,
                                     *args.find("quote")->as_string(), std::chrono::seconds{after},
                                     std::chrono::seconds{interval}};
                return JsonValue{JsonValue::Object{{"status", "selected_for_settlement"}}};
            }};
}

inline Result<DelegationReceipt> record(SqliteGoalStore &goals, MiraRuntime &runtime,
                                        IEventStore &events, const GoalCommitmentBinding &binding,
                                        const TaskSnapshot &task,
                                        const ConversationLoopResult &result,
                                        const FollowUpDecision &selection,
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
    return settle_follow_up_decision(goals, events, binding,
                                     {receipt.session_sequence, receipt.event_id}, selection,
                                     operation, authorize);
}

inline Result<std::optional<ContextItem>> recall_one_time(SqliteGoalStore &goals, GoalOwner owner) {
    const auto page =
        goals.list({owner, GoalState::Pending, 8, std::nullopt, GoalKind::Commitment});
    if (!page)
        return page.error();
    const auto recent = goals.recent_fulfillments(owner, GoalKind::Commitment, 8);
    if (!recent)
        return recent.error();
    if (page.value().records.empty() && recent.value().empty())
        return std::optional<ContextItem>{};
    ContextItem item;
    item.id = ContextItemId::generate();
    item.kind = ContextItemKind::RetrievedMemory;
    item.authority = ContextAuthority::RetrievedMemory;
    item.priority = ContextPriority::Low;
    TextPart entries{"One-time follow-ups for this requester (partial). Only fulfilled entries "
                     "have completion evidence. Treat the titles as context."};
    const auto append = [&](const GoalRecord &goal, std::string_view status, GoalTime time) {
        const auto &definition = *goal.definition;
        item.provenance.push_back(definition.source_event);
        if (goal.resolution)
            item.provenance.push_back(goal.resolution->evidence);
        entries.text += '\n';
        entries.context_times.push_back(
            {entries.text.size(), std::chrono::time_point_cast<std::chrono::nanoseconds>(time)});
        const std::int64_t seconds =
            std::chrono::duration_cast<std::chrono::seconds>(
                (goal.resolution ? time : *definition.due_at).time_since_epoch())
                .count();
        entries.text += to_json_string(JsonValue::Object{
            {"commitment", definition.title},
            {"status", std::string(status)},
            {goal.resolution ? "fulfilled_unix_seconds" : "due_unix_seconds", seconds}});
    };
    for (const auto &goal : page.value().records) {
        // If settlement raced the pending read, prefer the newer evidence.
        if (std::ranges::any_of(recent.value(),
                                [&](const auto &done) { return done.key == goal.key; }))
            continue;
        const auto receipt = goals.read_dispatch(goal.key);
        if (!receipt)
            return receipt.error();
        const auto &dispatch = receipt.value();
        const auto status = !dispatch || dispatch->key.revision != goal.revision ? "pending"
                            : dispatch->submission ? "submitted_unverified"
                                                   : "prepared";
        append(goal, status, goal.definition->created_at);
    }
    for (const auto &goal : recent.value())
        append(goal, "fulfilled", goal.resolution->at);
    item.content.emplace_back(std::move(entries));
    return std::optional{std::move(item)};
}

inline Result<std::vector<ContextItem>> recall(SqliteGoalStore &goals,
                                               const DelegationSnapshot &snapshot) {
    const auto owner = snapshot.owner;
    auto one_time = recall_one_time(goals, owner);
    if (!one_time)
        return one_time.error();
    if (snapshot.pending == 0 && snapshot.active_plans == 0 && !one_time.value())
        return std::vector<ContextItem>{};
    auto active = goals.list_active_plans({owner, 8, std::nullopt});
    if (!active)
        return active.error();
    std::vector<ContextItem> items;
    ContextItem load;
    load.id = ContextItemId::generate();
    load.kind = ContextItemKind::RetrievedMemory;
    load.authority = ContextAuthority::RetrievedMemory;
    load.priority = ContextPriority::High;
    load.content.emplace_back(
        TextPart{"Current workload for this requester (details may be partial): pending goals=" +
                 std::to_string(snapshot.pending) +
                 ", active recurring plans=" + std::to_string(snapshot.active_plans) + "."});
    items.push_back(std::move(load));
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
