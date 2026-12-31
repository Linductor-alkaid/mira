#include <mira/sqlite_commitment_service.hpp>
#include <mira/environment.hpp>

#include <charconv>
#include <chrono>
#include <utility>

namespace mira {
namespace {

Error commitment_error(ErrorCode code, std::string message) {
    Error error;
    error.code = code;
    error.domain = "mira.commitment.service";
    error.safe_message = std::move(message);
    return error;
}

Result<void> check_context(const OperationContext &context) {
    const auto now = Timestamp::now();
    if (context.cancelled())
        return commitment_error(ErrorCode::Cancelled, "commitment operation cancelled");
    if (context.expired(now))
        return commitment_error(ErrorCode::DeadlineExceeded, "commitment operation expired");
    return {};
}

std::optional<Id128> parse_id(std::string_view text) {
    return Id128::parse(text);
}

GoalTime to_goal_time(WallTimePoint time) {
    return std::chrono::time_point_cast<std::chrono::milliseconds>(time);
}

WallTimePoint to_wall_time(GoalTime time) {
    return WallTimePoint{std::chrono::duration_cast<std::chrono::nanoseconds>(
        time.time_since_epoch())};
}

CommitmentLifecycleState lifecycle_state(GoalState state) {
    switch (state) {
    case GoalState::Pending:
        return CommitmentLifecycleState::Pending;
    case GoalState::Fulfilled:
        return CommitmentLifecycleState::Fulfilled;
    case GoalState::Cancelled:
        return CommitmentLifecycleState::Cancelled;
    case GoalState::Expired:
        return CommitmentLifecycleState::Expired;
    case GoalState::Erased:
        return CommitmentLifecycleState::Erased;
    }
    return CommitmentLifecycleState::Erased;
}

CommitmentSnapshot snapshot(const GoalRecord &record) {
    CommitmentSnapshot result;
    result.id = record.key.id.to_string();
    result.revision = record.revision;
    result.state = lifecycle_state(record.state);
    if (!record.definition)
        return result;
    result.autonomous = record.definition->kind == GoalKind::Task;
    result.title = record.definition->title;
    if (record.definition->due_at)
        result.due_at = to_wall_time(*record.definition->due_at);
    if (record.definition->expires_at)
        result.expires_at = to_wall_time(*record.definition->expires_at);
    return result;
}

constexpr std::string_view plan_prefix = "plan:";

CommitmentSnapshot snapshot(const RecurringPlanRecord &record) {
    CommitmentSnapshot result;
    result.id = std::string{plan_prefix} + record.key.id.to_string();
    result.revision = record.revision;
    result.recurring = true;
    if (record.state == RecurringPlanState::Cancelled)
        result.state = CommitmentLifecycleState::Cancelled;
    if (record.definition) {
        result.title = record.definition->title;
        result.calendar = record.definition->calendar;
    }
    if (record.next_at)
        result.due_at = to_wall_time(*record.next_at);
    return result;
}

Result<GoalKey> key_for(const GoalOwner &owner, std::string_view id) {
    if (id.starts_with(plan_prefix))
        id.remove_prefix(plan_prefix.size());
    const auto parsed = parse_id(id);
    if (!parsed || parsed->is_nil())
        return commitment_error(ErrorCode::InvalidArgument, "commitment id is invalid");
    return GoalKey{owner, *parsed};
}

Result<GoalRecord> read_commitment(SqliteGoalStore &store, const GoalKey &key) {
    auto read = store.read(key);
    if (!read)
        return read.error();
    if (!read.value())
        return commitment_error(ErrorCode::NotFound, "commitment was not found");
    if (!read.value()->definition)
        return commitment_error(ErrorCode::InvalidState, "goal is not a commitment");
    return std::move(*read.value());
}

Result<void> validate_evidence(EventId evidence) {
    if (evidence.is_nil())
        return commitment_error(ErrorCode::InvalidArgument, "commitment evidence is required");
    return {};
}

} // namespace

Result<std::vector<CommitmentSnapshot>>
SqliteCommitmentService::list(const OperationContext &context) const {
    if (auto checked = check_context(context); !checked)
        return checked.error();

    std::vector<CommitmentSnapshot> result;
    std::optional<Id128> after;
    for (;;) {
        auto page = store_.list({owner_, std::nullopt, 128, after, std::nullopt});
        if (!page)
            return page.error();
        for (const auto &record : page.value().records) {
            if (record.state != GoalState::Erased && record.definition)
                result.push_back(snapshot(record));
        }
        if (!page.value().next)
            break;
        after = page.value().next;
        if (auto checked = check_context(context); !checked)
            return checked.error();
    }
    after.reset();
    for (;;) {
        if (auto checked = check_context(context); !checked)
            return checked.error();
        auto plans = store_.list_active_plans({owner_, 128, after});
        if (!plans)
            return plans.error();
        for (const auto &plan : plans.value().records)
            result.push_back(snapshot(plan));
        if (!plans.value().next)
            break;
        after = plans.value().next;
    }
    return result;
}

Result<JsonValue> SqliteCommitmentService::history(std::string_view id,
                                                   const OperationContext &context,
                                                   std::string_view cursor) const {
    if (auto checked = check_context(context); !checked)
        return checked.error();
    auto key = key_for(owner_, id);
    if (!key)
        return key.error();
    JsonValue::Array entries;
    constexpr std::size_t limit = 8;
    std::string next;
    std::uint64_t revision = 0;
    std::uint64_t boundary = 0;
    const bool recurring = id.starts_with(plan_prefix);
    const auto separator = cursor.find(':');
    const auto positive = [](std::string_view value, auto &number) {
        const auto end = value.data() + value.size();
        const auto parsed = std::from_chars(value.data(), end, number);
        return parsed.ec == std::errc{} && parsed.ptr == end && number > 0;
    };
    if (!cursor.empty() && (recurring != (separator != std::string_view::npos) ||
                            !positive(cursor.substr(0, separator), boundary)))
        return commitment_error(ErrorCode::InvalidArgument, "invalid history cursor");
    if (recurring) {
        GoalOccurrenceHistoryQuery query{key.value(), limit};
        if (!cursor.empty()) {
            std::int64_t millis = 0;
            if (!positive(cursor.substr(separator + 1), millis))
                return commitment_error(ErrorCode::InvalidArgument, "invalid occurrence cursor");
            query.after = GoalOccurrenceKey{key.value(), boundary,
                                            GoalTime{std::chrono::milliseconds{millis}}};
        }
        auto page = store_.list_occurrence_history(query);
        if (!page)
            return page.error();
        auto plan = store_.read_plan(key.value());
        if (!plan)
            return plan.error();
        if (!plan.value() || !plan.value()->definition)
            return commitment_error(ErrorCode::NotFound, "plan history unavailable");
        revision = plan.value()->revision;
        if (const auto &after = page.value().next)
            next = std::to_string(after->plan_revision) + ":" +
                   std::to_string(after->scheduled_at.time_since_epoch().count());
        for (const auto &entry : page.value().records)
            entries.emplace_back(JsonValue::Object{
                {"plan_revision", entry.key.plan_revision},
                {"scheduled_at_unix_nanos", wall_nanos(to_wall_time(entry.key.scheduled_at))},
                {"recorded", entry.recorded.has_value()},
                {"dispatch_prepared", entry.dispatch.has_value()}});
    } else {
        auto past = store_.correction_history(key.value());
        if (!past)
            return past.error();
        auto live = read_commitment(store_, key.value());
        if (!live)
            return live.error();
        revision = live.value().revision;
        std::uint64_t oldest = 0;
        for (auto it = past.value().rbegin(); it != past.value().rend(); ++it) {
            if (boundary && it->revision >= boundary)
                continue;
            if (entries.size() == limit) {
                next = std::to_string(oldest);
                break;
            }
            oldest = it->revision;
            const auto &old = it->definition;
            JsonValue row = JsonValue::Object{{"revision", it->revision},
                                              {"title", old.title},
                                              {"source_event", old.source_event.to_string()}};
            if (old.due_at)
                row.set("due_at_unix_nanos", wall_nanos(to_wall_time(*old.due_at)));
            if (old.expires_at)
                row.set("expires_at_unix_nanos", wall_nanos(to_wall_time(*old.expires_at)));
            entries.push_back(std::move(row));
        }
    }
    if (auto checked = check_context(context); !checked)
        return checked.error();
    JsonValue result = JsonValue::Object{{"historical", true},
                                         {"goal_id", std::string{id}},
                                         {"current_revision", revision},
                                         {"more", !next.empty()},
                                         {"entries", std::move(entries)}};
    if (!next.empty())
        result.set("next_cursor", std::move(next));
    return result;
}

Result<bool> SqliteCommitmentService::current(const GoalVersion &version,
                                              const OperationContext &context) const {
    if (auto checked = check_context(context); !checked)
        return checked.error();
    auto key = key_for(owner_, version.id);
    if (!key)
        return key.error();
    const auto now = to_goal_time(Timestamp::now().wall);
    if (!version.id.starts_with(plan_prefix)) {
        auto record = read_commitment(store_, key.value());
        if (!record)
            return record.error();
        const auto &goal = record.value();
        return !version.occurrence && goal.revision == version.revision &&
               goal.state == GoalState::Pending &&
               (!goal.definition->expires_at || *goal.definition->expires_at > now);
    }
    if (!version.occurrence)
        return false;
    const WallTimePoint at{std::chrono::nanoseconds{*version.occurrence}};
    const auto due = to_goal_time(at);
    if (due > now || to_wall_time(due) != at)
        return false;
    auto occurrence = store_.read_occurrence({key.value(), version.revision, due});
    if (!occurrence)
        return occurrence.error();
    auto plan = store_.read_plan(key.value());
    if (!plan)
        return plan.error();
    // The due message is persisted just before the plan advances.
    return plan.value() && plan.value()->state == RecurringPlanState::Active &&
           plan.value()->revision == version.revision &&
           (occurrence.value().has_value() || plan.value()->next_at == due);
}

Result<std::vector<CommitmentSnapshot>>
SqliteCommitmentService::due(WallTimePoint cutoff, const OperationContext &context) const {
    if (auto checked = check_context(context); !checked)
        return checked.error();

    std::vector<CommitmentSnapshot> result;
    std::optional<GoalDueCursor> after;
    const auto goal_cutoff = to_goal_time(cutoff);
    for (;;) {
        auto page = store_.due({owner_, goal_cutoff, 128, after, GoalKind::Commitment});
        if (!page)
            return page.error();
        for (const auto &record : page.value().records)
            result.push_back(snapshot(record));
        if (!page.value().next)
            break;
        after = page.value().next;
        if (auto checked = check_context(context); !checked)
            return checked.error();
    }
    std::optional<RecurringDueCursor> cursor;
    for (;;) {
        if (auto checked = check_context(context); !checked)
            return checked.error();
        auto plans = store_.due_plans({owner_, goal_cutoff, 128, cursor});
        if (!plans)
            return plans.error();
        for (const auto &plan : plans.value().records)
            result.push_back(snapshot(plan));
        if (!plans.value().next)
            break;
        cursor = plans.value().next;
    }
    return result;
}

Result<CommitmentDueNotificationReceipt>
SqliteCommitmentService::notify_due(std::string id, std::uint64_t expected_revision,
                                   WallTimePoint due_at, EventId evidence,
                                   WallTimePoint notified_at, const OperationContext &context) {
    if (auto checked = check_context(context); !checked)
        return checked.error();
    if (expected_revision == 0)
        return commitment_error(ErrorCode::InvalidArgument, "commitment revision is required");
    if (auto checked = validate_evidence(evidence); !checked)
        return checked.error();

    auto key = key_for(owner_, id);
    if (!key)
        return key.error();
    if (id.starts_with(plan_prefix)) {
        auto plan = store_.read_plan(key.value());
        if (!plan)
            return plan.error();
        if (!plan.value() || plan.value()->revision != expected_revision)
            return commitment_error(ErrorCode::InvalidState, "recurring commitment changed");
        auto occurrence = store_.record_occurrence(
            {key.value(), expected_revision, to_goal_time(due_at)}, to_goal_time(notified_at));
        if (!occurrence)
            return occurrence.error();
        auto notified = snapshot(*plan.value());
        notified.due_at = due_at;
        return CommitmentDueNotificationReceipt{std::move(notified), evidence,
                                                to_wall_time(occurrence.value().recorded_at),
                                                occurrence.value().idempotent_replay};
    }
    auto current = read_commitment(store_, key.value());
    if (!current)
        return current.error();
    if (current.value().state != GoalState::Pending ||
        current.value().revision != expected_revision || !current.value().definition->due_at ||
        to_wall_time(*current.value().definition->due_at) != due_at)
        return commitment_error(ErrorCode::InvalidState, "commitment changed before notification");

    auto recorded = store_.record_due_notification(
        key.value(), expected_revision, to_goal_time(due_at), evidence, to_goal_time(notified_at));
    if (!recorded)
        return recorded.error();
    return CommitmentDueNotificationReceipt{snapshot(current.value()),
                                           recorded.value().notification.evidence,
                                           to_wall_time(recorded.value().notification.notified_at),
                                           recorded.value().idempotent_replay};
}

Result<CommitmentMutationReceipt>
SqliteCommitmentService::create(std::string title, std::optional<WallTimePoint> due_at,
                                std::optional<std::chrono::milliseconds> interval, EventId evidence,
                                const OperationContext &context,
                                std::optional<GoalCalendarRule> calendar, bool autonomous) {
    if (auto checked = check_context(context); !checked)
        return checked.error();
    const auto wall = Timestamp::now().wall;
    const auto now = to_goal_time(wall);
    if (autonomous) {
        if (calendar || due_at || interval)
            return commitment_error(ErrorCode::InvalidArgument,
                                    "autonomous goals have no schedule");
        auto goal =
            store_.create({owner_, Id128::generate()}, {GoalKind::Task, std::move(title), evidence,
                                                        now, std::nullopt, std::nullopt});
        if (!goal)
            return goal.error();
        return CommitmentMutationReceipt{snapshot(goal.value()), evidence};
    }
    if ((!calendar && !due_at) || (calendar && interval))
        return commitment_error(ErrorCode::InvalidArgument, "invalid commitment schedule");
    // An inclusive calendar lower bound must never round back to an earlier occurrence.
    const auto due = calendar ? std::chrono::ceil<std::chrono::milliseconds>(due_at.value_or(wall))
                              : to_goal_time(*due_at);
    if (due < now)
        return commitment_error(ErrorCode::InvalidArgument, "commitment due time is in the past");
    const GoalKey key{owner_, Id128::generate()};
    if (interval || calendar) {
        auto plan = store_.create_plan(key, {std::move(title), evidence, due,
                                             interval.value_or(std::chrono::milliseconds{0}),
                                             std::move(calendar)});
        if (!plan)
            return plan.error();
        return CommitmentMutationReceipt{snapshot(plan.value()), evidence};
    }
    auto goal = store_.create(
        key, {GoalKind::Commitment, std::move(title), evidence, now, due, std::nullopt});
    if (!goal)
        return goal.error();
    return CommitmentMutationReceipt{snapshot(goal.value()), evidence};
}

Result<CommitmentMutationReceipt>
SqliteCommitmentService::adjust(const CommitmentAdjustment &adjustment, EventId evidence,
                               const OperationContext &context) {
    if (auto checked = check_context(context); !checked)
        return checked.error();
    if (auto checked = validate_evidence(evidence); !checked)
        return checked.error();
    if (adjustment.id.empty() || adjustment.expected_revision == 0)
        return commitment_error(ErrorCode::InvalidArgument,
                                "commitment id and expected revision are required");
    if (adjustment.calendar_extension &&
        (!adjustment.id.starts_with(plan_prefix) || adjustment.occurrence_at || adjustment.title ||
         adjustment.due_at || adjustment.expires_at))
        return commitment_error(ErrorCode::InvalidArgument, "invalid calendar extension");
    if (!adjustment.title && !adjustment.due_at && !adjustment.expires_at &&
        !adjustment.calendar_extension)
        return commitment_error(ErrorCode::InvalidArgument, "commitment adjustment is empty");

    auto key = key_for(owner_, adjustment.id);
    if (!key)
        return key.error();
    if (adjustment.occurrence_at) {
        const auto at = to_goal_time(*adjustment.occurrence_at);
        if (!adjustment.id.starts_with(plan_prefix) || adjustment.title || adjustment.expires_at ||
            !adjustment.due_at || to_wall_time(at) != *adjustment.occurrence_at)
            return commitment_error(ErrorCode::InvalidArgument, "invalid occurrence adjustment");
        std::optional<GoalTime> due;
        if (*adjustment.due_at)
            due = to_goal_time(**adjustment.due_at);
        auto changed = store_.adjust_occurrence({key.value(), adjustment.expected_revision, at},
                                                due, evidence);
        if (!changed)
            return changed.error();
        return CommitmentMutationReceipt{snapshot(changed.value()), evidence};
    }
    if (adjustment.id.starts_with(plan_prefix)) {
        auto plan = store_.read_plan(key.value());
        if (!plan)
            return plan.error();
        if (!plan.value() || !plan.value()->definition || adjustment.expires_at ||
            (!plan.value()->next_at && !adjustment.calendar_extension) ||
            (adjustment.due_at && !*adjustment.due_at))
            return commitment_error(ErrorCode::InvalidArgument, "invalid recurring adjustment");
        auto replacement = *plan.value()->definition;
        if (adjustment.calendar_extension) {
            if (plan.value()->next_at || !replacement.calendar)
                return commitment_error(ErrorCode::InvalidState, "calendar is not exhausted");
            replacement.first_at = replacement.calendar->valid_until;
            replacement.calendar = adjustment.calendar_extension;
        }
        replacement.title = adjustment.title.value_or(replacement.title);
        if (adjustment.due_at)
            replacement.first_at = to_goal_time(**adjustment.due_at);
        replacement.source_event = evidence;
        auto changed = store_.replace_plan(
            key.value(), adjustment.expected_revision, std::move(replacement),
            /*title_only=*/!adjustment.due_at && !adjustment.calendar_extension);
        if (!changed)
            return changed.error();
        return CommitmentMutationReceipt{snapshot(changed.value()), evidence};
    }
    auto current = read_commitment(store_, key.value());
    if (!current)
        return current.error();
    if (current.value().state != GoalState::Pending)
        return commitment_error(ErrorCode::InvalidState, "only pending commitments can be adjusted");

    GoalDefinition replacement = *current.value().definition;
    if (replacement.kind == GoalKind::Task && adjustment.due_at)
        return commitment_error(ErrorCode::InvalidArgument, "autonomous goals have no schedule");
    replacement.title = adjustment.title.value_or(replacement.title);
    if (adjustment.due_at)
        replacement.due_at = adjustment.due_at->has_value()
                                 ? std::optional<GoalTime>{to_goal_time(**adjustment.due_at)}
                                 : std::nullopt;
    if (adjustment.expires_at)
        replacement.expires_at = adjustment.expires_at->has_value()
                                     ? std::optional<GoalTime>{to_goal_time(**adjustment.expires_at)}
                                     : std::nullopt;
    replacement.source_event = evidence;

    auto changed = store_.correct(key.value(), adjustment.expected_revision, std::move(replacement));
    if (!changed)
        return changed.error();
    return CommitmentMutationReceipt{snapshot(changed.value()), evidence};
}

Result<CommitmentMutationReceipt>
SqliteCommitmentService::settle(std::string id, std::uint64_t expected_revision,
                               CommitmentLifecycleState state, EventId evidence,
                               const OperationContext &context) {
    if (auto checked = check_context(context); !checked)
        return checked.error();
    if (auto checked = validate_evidence(evidence); !checked)
        return checked.error();
    if (expected_revision == 0)
        return commitment_error(ErrorCode::InvalidArgument, "commitment revision is required");
    if (state != CommitmentLifecycleState::Fulfilled && state != CommitmentLifecycleState::Cancelled &&
        state != CommitmentLifecycleState::Expired)
        return commitment_error(ErrorCode::InvalidArgument, "invalid commitment settlement state");

    auto key = key_for(owner_, id);
    if (!key)
        return key.error();
    if (id.starts_with(plan_prefix)) {
        if (state != CommitmentLifecycleState::Cancelled)
            return commitment_error(ErrorCode::InvalidArgument,
                                    "a notification does not fulfill an entire recurring plan");
        auto cancelled = store_.cancel_plan(key.value(), expected_revision,
                                            {evidence, to_goal_time(Timestamp::now().wall)});
        if (!cancelled)
            return cancelled.error();
        return CommitmentMutationReceipt{snapshot(cancelled.value()), evidence};
    }
    auto current = read_commitment(store_, key.value());
    if (!current)
        return current.error();
    if (current.value().state != GoalState::Pending)
        return commitment_error(ErrorCode::InvalidState, "commitment is already settled");

    GoalState goal_state = GoalState::Fulfilled;
    if (state == CommitmentLifecycleState::Cancelled)
        goal_state = GoalState::Cancelled;
    else if (state == CommitmentLifecycleState::Expired)
        goal_state = GoalState::Expired;

    const auto now = std::chrono::time_point_cast<std::chrono::milliseconds>(
        std::chrono::system_clock::now());
    auto settled = store_.settle(key.value(), expected_revision,
                                 GoalResolution{goal_state, evidence, now});
    if (!settled)
        return settled.error();
    return CommitmentMutationReceipt{snapshot(settled.value()), evidence};
}

} // namespace mira
