#include "m30/m30_goal_store_fixture.hpp"
#include "support/test.hpp"

#include <mira/sqlite_commitment_service.hpp>
#include <mira/environment.hpp>

#include <chrono>
#include <string>

namespace {
using namespace mira;
using namespace std::chrono_literals;
using mira::testing::GoalFixture;

GoalDefinition commitment(const GoalFixture &fixture, std::string title, GoalTime due,
                          GoalTime expires) {
    return {GoalKind::Commitment, std::move(title), EventId::generate(), fixture.now - 1h, due,
            expires};
}

OperationContext context() {
    OperationContext result;
    result.session = SessionId::generate();
    result.task = TaskId::generate();
    result.operation = OperationId::generate();
    result.started_at = Timestamp::now();
    return result;
}

int adapter_reads_and_mutates_only_bound_commitments() {
    GoalFixture fixture(8, 8);
    MIRA_CHECK(fixture.reopen());
    const auto first_key = GoalKey{fixture.owner, Id128::generate()};
    const auto second_key = GoalKey{fixture.owner, Id128::generate()};
    const auto foreign_owner = GoalOwner{TenantId::generate(), UserId::generate()};
    const auto foreign_key = GoalKey{foreign_owner, Id128::generate()};
    const auto first_due = fixture.now + 1h;
    const auto first_expiry = fixture.now + 6h;
    const auto second_due = fixture.now + 3h;

    MIRA_CHECK(fixture.store->create(first_key,
                                     commitment(fixture, "send the report", first_due, first_expiry)));
    MIRA_CHECK(fixture.store->create(second_key,
                                     commitment(fixture, "review the draft", second_due, fixture.now + 4h)));
    MIRA_CHECK(fixture.store->create(
        foreign_key, commitment(fixture, "foreign commitment", first_due, first_expiry)));

    SqliteCommitmentService service(*fixture.store, fixture.owner);
    const auto operation = context();
    auto listed = service.list(operation);
    MIRA_CHECK(listed && listed.value().size() == 2);
    for (const auto &record : listed.value())
        MIRA_CHECK(record.state == CommitmentLifecycleState::Pending);

    const auto evidence = EventId::generate();
    CommitmentAdjustment adjustment;
    adjustment.id = first_key.id.to_string();
    adjustment.expected_revision = 1;
    adjustment.title = "send the final report";
    adjustment.due_at = WallTimePoint{std::chrono::duration_cast<std::chrono::nanoseconds>(
        (fixture.now + 4h).time_since_epoch())};
    auto changed = service.adjust(adjustment, evidence, operation);
    MIRA_CHECK(changed);
    MIRA_CHECK(changed.value().commitment.revision == 2);
    MIRA_CHECK(changed.value().commitment.title == "send the final report");
    MIRA_CHECK(changed.value().evidence == evidence);
    MIRA_CHECK(changed.value().commitment.due_at.has_value());
    MIRA_CHECK(changed.value().commitment.due_at->time_since_epoch() ==
               std::chrono::duration_cast<std::chrono::nanoseconds>((fixture.now + 4h).time_since_epoch()));

    auto stale = service.adjust(adjustment, EventId::generate(), operation);
    MIRA_CHECK(!stale && stale.error().code == ErrorCode::InvalidState);

    auto settled = service.settle(first_key.id.to_string(), 2,
                                  CommitmentLifecycleState::Fulfilled, EventId::generate(), operation);
    MIRA_CHECK(settled);
    MIRA_CHECK(settled.value().commitment.state == CommitmentLifecycleState::Fulfilled);
    MIRA_CHECK(settled.value().commitment.revision == 3);

    auto foreign = service.settle(foreign_key.id.to_string(), 1,
                                  CommitmentLifecycleState::Cancelled, EventId::generate(), operation);
    MIRA_CHECK(!foreign && foreign.error().code == ErrorCode::NotFound);
    return 0;
}

int adapter_discovers_only_due_pending_commitments() {
    GoalFixture fixture(8, 8);
    MIRA_CHECK(fixture.reopen());
    const auto due_key = GoalKey{fixture.owner, Id128::generate()};
    const auto future_key = GoalKey{fixture.owner, Id128::generate()};
    const auto expired_key = GoalKey{fixture.owner, Id128::generate()};
    const auto cutoff = fixture.now;
    MIRA_CHECK(fixture.store->create(
        due_key, commitment(fixture, "due commitment", cutoff - 1h, cutoff + 2h)));
    MIRA_CHECK(fixture.store->create(
        future_key, commitment(fixture, "future commitment", cutoff + 1h, cutoff + 2h)));
    GoalDefinition expired{GoalKind::Commitment, "expired commitment", EventId::generate(),
                          cutoff - 4h, cutoff - 2h, cutoff - 1h};
    MIRA_CHECK(fixture.store->create(expired_key, std::move(expired)));

    WallTimePoint due_at{};
    {
        SqliteCommitmentService service(*fixture.store, fixture.owner);
        const auto listed = service.due(
            WallTimePoint{std::chrono::duration_cast<std::chrono::nanoseconds>(cutoff.time_since_epoch())},
            context());
        MIRA_CHECK(listed && listed.value().size() == 1);
        MIRA_CHECK(listed.value().front().id == due_key.id.to_string());
        MIRA_CHECK(listed.value().front().state == CommitmentLifecycleState::Pending);
        due_at = listed.value().front().due_at.value();
    }

    const auto first_evidence = EventId::generate();
    {
        SqliteCommitmentService service(*fixture.store, fixture.owner);
        auto notified = service.notify_due(due_key.id.to_string(), 1, due_at, first_evidence,
                                           due_at + 1min, context());
        MIRA_CHECK(notified && !notified.value().idempotent_replay &&
                   notified.value().evidence == first_evidence);
        auto replay = service.notify_due(due_key.id.to_string(), 1, due_at, EventId::generate(),
                                         due_at + 1min, context());
        MIRA_CHECK(replay && replay.value().idempotent_replay &&
                   replay.value().evidence == first_evidence);
    }

    // The durable receipt must survive a store/runtime restart; a new adapter
    // must replay the original evidence rather than emit a second notification.
    MIRA_CHECK(fixture.reopen());
    SqliteCommitmentService restarted(*fixture.store, fixture.owner);
    auto after_restart = restarted.notify_due(due_key.id.to_string(), 1, due_at,
                                              EventId::generate(), due_at + 1min, context());
    MIRA_CHECK(after_restart && after_restart.value().idempotent_replay &&
               after_restart.value().evidence == first_evidence);
    return 0;
}

int due_notification_schema_migrates_from_previous_version() {
    GoalFixture fixture(4, 4);
    MIRA_CHECK(fixture.reopen());
    const auto key = GoalKey{fixture.owner, Id128::generate()};
    const auto due = fixture.now - 1h;
    MIRA_CHECK(fixture.store->create(key, commitment(fixture, "migrate due notification", due,
                                                   fixture.now + 2h)));

    // Simulate a 1.12 database that predates the durable due-notification table.
    MIRA_CHECK(
        fixture.update_database("ALTER TABLE recurring_plans DROP COLUMN original_at;"
                                "DROP TABLE goal_due_notifications;"
                                "UPDATE store_meta SET value='1.12' WHERE key='schema_version';"));
    MIRA_CHECK(fixture.reopen());

    SqliteCommitmentService service(*fixture.store, fixture.owner);
    const auto due_at = WallTimePoint{
        std::chrono::duration_cast<std::chrono::nanoseconds>(due.time_since_epoch())};
    auto notified = service.notify_due(key.id.to_string(), 1, due_at, EventId::generate(),
                                       WallTimePoint{std::chrono::system_clock::now().time_since_epoch()},
                                       context());
    MIRA_CHECK(notified && !notified.value().idempotent_replay);
    return 0;
}

int recurring_plan_adjustment_preserves_interval_and_cancellation_stops_it() {
    GoalFixture fixture(4, 4);
    MIRA_CHECK(fixture.reopen());
    SqliteCommitmentService service(*fixture.store, fixture.owner);
    const auto evidence = EventId::generate();
    const auto first = Timestamp::now().wall + 5min;
    MIRA_CHECK(!service.create("invalid", first, 0ms, evidence, context()));
    MIRA_CHECK(!service.create("past", first - 1h, 1h, evidence, context()));
    const auto created = service.create("daily", first, 24h, evidence, context());
    MIRA_CHECK(created && created.value().commitment.id.starts_with("plan:"));
    const auto id = Id128::parse(created.value().commitment.id.substr(5));
    MIRA_CHECK(id);
    const GoalKey key{fixture.owner, *id};
    const auto initial = fixture.store->read_plan(key);
    MIRA_CHECK(initial && initial.value() && initial.value()->definition->source_event == evidence);
    const auto plans = service.list(context());
    MIRA_CHECK(plans && plans.value().size() == 1 && plans.value().front().recurring);
    CommitmentAdjustment change;
    change.id = plans.value().front().id;
    change.expected_revision = 1;
    change.title = "later";
    change.due_at = WallTimePoint{fixture.now + 1h};
    const auto changed = service.adjust(change, EventId::generate(), context());
    MIRA_CHECK(changed && changed.value().commitment.revision == 2);
    MIRA_CHECK(!service.adjust(change, EventId::generate(), context()));
    const auto plan = fixture.store->read_plan(key);
    MIRA_CHECK(plan && plan.value() && plan.value()->next_at == fixture.now + 1h);
    MIRA_CHECK(plan.value()->definition->interval == 24h);
    MIRA_CHECK(!service.settle(change.id, 2, CommitmentLifecycleState::Fulfilled,
                               EventId::generate(), context()));
    MIRA_CHECK(service.settle(change.id, 2, CommitmentLifecycleState::Cancelled,
                              EventId::generate(), context()));
    MIRA_CHECK(service.list(context()).value().empty());
    MIRA_CHECK(service.due(WallTimePoint{fixture.now + 2h}, context()).value().empty());
    return 0;
}

int occurrence_changes_keep_the_original_schedule() {
    GoalFixture fixture(4, 4);
    MIRA_CHECK(fixture.reopen());
    SqliteCommitmentService service(*fixture.store, fixture.owner);
    const auto first = std::chrono::floor<std::chrono::milliseconds>(Timestamp::now().wall + 2h);
    const auto created = service.create("daily", first, 24h, EventId::generate(), context());
    MIRA_CHECK(created);
    CommitmentAdjustment change;
    change.id = created.value().commitment.id;
    change.expected_revision = 1;
    change.occurrence_at = first;
    change.due_at = WallTimePoint{first + 24h};
    MIRA_CHECK(!service.adjust(change, EventId::generate(), context()));
    change.due_at = WallTimePoint{first - 1h};
    const auto early = service.adjust(change, EventId::generate(), context());
    MIRA_CHECK(early && early.value().commitment.due_at == first - 1h);
    change.occurrence_at = early.value().commitment.due_at;
    change.due_at = WallTimePoint{first + 1h};
    MIRA_CHECK(!service.adjust(change, EventId::generate(), context())); // stale revision
    change.expected_revision = 2;
    const auto late = service.adjust(change, EventId::generate(), context());
    MIRA_CHECK(late && late.value().commitment.due_at == first + 1h);
    CommitmentAdjustment rename;
    rename.id = change.id;
    rename.expected_revision = 3;
    rename.title = "daily report";
    const auto renamed = service.adjust(rename, EventId::generate(), context());
    MIRA_CHECK(renamed && renamed.value().commitment.due_at == first + 1h);
    MIRA_CHECK(service.due(first, context()).value().empty());
    MIRA_CHECK(
        service.notify_due(change.id, 4, first + 1h, EventId::generate(), first + 1h, context()));
    // Notification advances the time but not the revision. A stale skip must not cancel tomorrow.
    change.expected_revision = 4;
    change.occurrence_at = first + 1h;
    change.due_at.emplace(std::nullopt);
    MIRA_CHECK(!service.adjust(change, EventId::generate(), context()));
    change.occurrence_at = first + 24h;
    change.due_at = WallTimePoint{first + 25h};
    const auto moved = service.adjust(change, EventId::generate(), context());
    MIRA_CHECK(moved && moved.value().commitment.revision == 5);
    change.occurrence_at = moved.value().commitment.due_at;
    change.expected_revision = 5;
    change.due_at.emplace(std::nullopt);
    const auto skipped = service.adjust(change, EventId::generate(), context());
    MIRA_CHECK(skipped && skipped.value().commitment.due_at == first + 48h);
    const auto plans = fixture.store->list_active_plans({fixture.owner, 2, {}});
    MIRA_CHECK(plans && plans.value().records.size() == 1);
    const auto &plan = plans.value().records.front();
    MIRA_CHECK(!plan.original_at && plan.definition->first_at == first &&
               plan.definition->source_event == skipped.value().evidence &&
               fixture.store->list_occurrence_history({plan.key}).value().records.size() == 1);
    // An explicit whole-series change, unlike renaming, can reset to the original start.
    change.expected_revision = plan.revision;
    change.occurrence_at.reset();
    change.due_at = WallTimePoint{first};
    const auto reset = service.adjust(change, EventId::generate(), context());
    MIRA_CHECK(reset && reset.value().commitment.due_at == first);
    return 0;
}

int calendar_starts_at_the_first_covered_weekday() {
    using namespace std::chrono;
    GoalFixture fixture(4, 4);
    MIRA_CHECK(fixture.reopen());
    SqliteCommitmentService service(*fixture.store, fixture.owner);
    const auto today = floor<days>(Timestamp::now().wall);
    const auto tomorrow = today + days{1};
    const auto day = weekday{tomorrow}.iso_encoding();
    const GoalCalendarRule rule{"Test/East",
                                "v1",
                                today - days{3},
                                today + days{10},
                                8h,
                                {},
                                9h,
                                static_cast<std::uint8_t>(1U << (day - 1))};
    const auto create = [&](std::optional<WallTimePoint> bound) {
        return service.create("review", bound, std::nullopt, EventId::generate(), context(), rule);
    };
    const auto first = tomorrow + 1h;
    const auto immediate = create(std::nullopt);
    MIRA_CHECK(immediate && immediate.value().commitment.due_at == first);
    const auto after = create(first + 1ns);
    MIRA_CHECK(after && after.value().commitment.due_at == first + days{7});
    MIRA_CHECK(!create(first + days{8}) && service.list(context()).value().size() == 2);
    return 0;
}

int weekly_changes_follow_the_original_local_date() {
    using namespace std::chrono;
    GoalFixture fixture(4, 4);
    MIRA_CHECK(fixture.reopen());
    SqliteCommitmentService service(*fixture.store, fixture.owner);
    const auto today = floor<days>(Timestamp::now().wall);
    const auto monday = today + (Monday - weekday{today}) + days{7};
    const GoalCalendarRule rule{"Test/Eastern",
                                "v1",
                                monday - days{3},
                                monday + days{9},
                                -5h,
                                {{monday + days{6}, -4h}},
                                9h,
                                1};
    const auto first = monday + 14h;
    const auto second = first + 167h;
    const auto created =
        service.create("review", monday, std::nullopt, EventId::generate(), context(), rule);
    MIRA_CHECK(created && created.value().commitment.due_at == first);
    CommitmentAdjustment change;
    change.id = created.value().commitment.id;
    change.expected_revision = 1;
    change.occurrence_at = first;
    const auto move = [&](WallTimePoint at) {
        change.due_at = at;
        return service.adjust(change, EventId::generate(), context());
    };
    MIRA_CHECK(!move(rule.valid_from - 1ms) && !move(second));
    // Moving Monday to Sunday must not schedule the same Monday a second time.
    const auto early = move(first - 24h);
    MIRA_CHECK(early && early.value().commitment.due_at == first - 24h);
    MIRA_CHECK(
        service.notify_due(change.id, 2, first - 24h, EventId::generate(), first - 24h, context()));
    MIRA_CHECK(service.due(first, context()).value().empty());
    change.expected_revision = 2;
    change.occurrence_at = second;
    MIRA_CHECK(!move(rule.valid_until));
    const auto last = move(rule.valid_until - 1ms);
    MIRA_CHECK(last && last.value().commitment.due_at == rule.valid_until - 1ms);
    change.expected_revision = 3;
    change.occurrence_at = last.value().commitment.due_at;
    change.due_at.emplace(std::nullopt);
    const auto skipped = service.adjust(change, EventId::generate(), context());
    MIRA_CHECK(skipped && !skipped.value().commitment.due_at);
    const auto plans = fixture.store->list_active_plans({fixture.owner, 2, {}});
    MIRA_CHECK(plans && plans.value().records.size() == 1);
    const auto &plan = plans.value().records.front();
    MIRA_CHECK(!plan.original_at && !plan.next_at && plan.revision == 4 &&
               fixture.store->list_occurrence_history({plan.key}).value().records.size() == 1);
    return 0;
}

int calendar_extension_across_a_fold() {
    using namespace std::chrono;
    const auto monday = sys_days{year{2026} / 12 / 21};
    const auto boundary = monday + 13h + 30min;
    const GoalCalendarRule old{"Test/Eastern", "v1", monday - days{3}, boundary, -4h, {}, 9h, 1};
    // 09:00 has already occurred at 13:00 UTC; the repeated 09:00 at 14:00 is not a new week.
    GoalCalendarRule zone{"Test/Eastern",   "v1", boundary - days{2},
                          monday + days{9}, -4h,  {{boundary, -5h}}};
    auto extended = continue_goal_calendar(old, zone);
    MIRA_CHECK(extended && next_goal_calendar_occurrence(*extended, boundary).value() ==
                               monday + days{7} + 14h);
    zone.valid_from += 1ms;
    MIRA_CHECK(!continue_goal_calendar(old, zone));
    zone.valid_from -= 1ms;
    zone.initial_offset = -5h;
    MIRA_CHECK(!continue_goal_calendar(old, zone));
    zone.initial_offset = -4h;
    zone.valid_until = monday + days{1};
    MIRA_CHECK(!continue_goal_calendar(old, zone));
    return 0;
}

int adapter_rejects_cancelled_operation() {
    GoalFixture fixture(4, 4);
    MIRA_CHECK(fixture.reopen());
    SqliteCommitmentService service(*fixture.store, fixture.owner);
    auto operation = context();
    operation.cancellation_requested = [] { return true; };
    const auto created = service.create("cancelled", Timestamp::now().wall + 1h, std::nullopt,
                                        EventId::generate(), operation);
    MIRA_CHECK(!created && created.error().code == ErrorCode::Cancelled);
    MIRA_CHECK(service.list(context()).value().empty());
    const auto listed = service.list(operation);
    MIRA_CHECK(!listed && listed.error().code == ErrorCode::Cancelled);
    return 0;
}

} // namespace

int main() {
    return adapter_reads_and_mutates_only_bound_commitments() +
           adapter_discovers_only_due_pending_commitments() +
           due_notification_schema_migrates_from_previous_version() +
           recurring_plan_adjustment_preserves_interval_and_cancellation_stops_it() +
           occurrence_changes_keep_the_original_schedule() +
           calendar_starts_at_the_first_covered_weekday() +
           weekly_changes_follow_the_original_local_date() + calendar_extension_across_a_fold() +
           adapter_rejects_cancelled_operation();
}
