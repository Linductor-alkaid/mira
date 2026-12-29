#include "sqlite_goal_calendar.hpp"
#include "sqlite_goal_store_internal.hpp"

#include <algorithm>

namespace mira {
namespace {
using storage::bind_key;
using storage::bind_owner;
using storage::bind_text;
using storage::bind_time;
using storage::column_text;
using storage::column_time;
using storage::first_plan_occurrence;
using storage::goal_error;
using storage::read_goal_plan;
using storage::Statement;
using storage::valid_key;
using storage::valid_owner;
using storage::valid_time;
using Resource = GoalStoreResource;
using Operation = GoalStoreOperation;

constexpr const char *kPlanColumns =
    "id,state,revision,title,source_event,first_at,interval_ms,next_at,"
    "cancellation_event,cancelled_at,calendar,original_at";

bool null_column(Statement &row, int index) {
    return sqlite3_column_type(row.get(), index) == SQLITE_NULL;
}

bool valid_next(const RecurringPlanDefinition &plan, std::optional<GoalTime> next) {
    if (!next)
        return plan.calendar.has_value();
    if (*next < plan.first_at)
        return false;
    if (plan.calendar) {
        const auto calculated = next_goal_calendar_occurrence(*plan.calendar, *next);
        return calculated && calculated.value() == next;
    }
    return (*next - plan.first_at).count() % plan.interval.count() == 0;
}

Error invalid_plan_row() {
    return goal_error(ErrorCode::DataLoss, "recurring plan row is invalid");
}

Result<RecurringPlanRecord> decode_plan(Statement &row, const GoalOwner &owner) {
    const auto id = Id128::parse(column_text(row, 0));
    const auto state = sqlite3_column_int64(row.get(), 1);
    const auto revision = sqlite3_column_int64(row.get(), 2);
    if (!id || id->is_nil() || sqlite3_column_type(row.get(), 1) != SQLITE_INTEGER ||
        sqlite3_column_type(row.get(), 2) != SQLITE_INTEGER || state < 0 || state > 2 ||
        revision < 1)
        return invalid_plan_row();
    RecurringPlanRecord plan{{owner, *id},
                             static_cast<RecurringPlanState>(state),
                             static_cast<std::uint64_t>(revision),
                             {},
                             {},
                             {}};
    if (plan.state == RecurringPlanState::Erased) {
        for (int index = 3; index <= 11; ++index)
            if (!null_column(row, index))
                return invalid_plan_row();
        return plan;
    }
    const auto source = EventId::parse(column_text(row, 4));
    const auto first_at = column_time(row, 5);
    if (!source || !first_at || sqlite3_column_type(row.get(), 6) != SQLITE_INTEGER)
        return invalid_plan_row();
    plan.definition =
        RecurringPlanDefinition{column_text(row, 3), *source, *first_at,
                                std::chrono::milliseconds{sqlite3_column_int64(row.get(), 6)}};
    if (!null_column(row, 10)) {
        auto calendar = storage::decode_goal_calendar(column_text(row, 10));
        if (!calendar)
            return calendar.error();
        plan.definition->calendar = std::move(calendar).value();
    }
    if (!first_plan_occurrence(*plan.definition))
        return invalid_plan_row();
    if (plan.state == RecurringPlanState::Active) {
        plan.next_at = column_time(row, 7);
        if (!null_column(row, 11)) {
            plan.original_at = column_time(row, 11);
            if (!plan.original_at || !plan.next_at || !valid_time(*plan.next_at) ||
                plan.definition->calendar || !valid_next(*plan.definition, plan.original_at) ||
                *plan.next_at - *plan.original_at >= plan.definition->interval)
                return invalid_plan_row();
        } else if ((!plan.next_at && !null_column(row, 7)) ||
                   !valid_next(*plan.definition, plan.next_at)) {
            return invalid_plan_row();
        }
        if (!null_column(row, 8) || !null_column(row, 9))
            return invalid_plan_row();
        return plan;
    }
    const auto event = EventId::parse(column_text(row, 8));
    const auto cancelled_at = column_time(row, 9);
    if (!null_column(row, 7) || !null_column(row, 11) || !event || event->is_nil() ||
        !cancelled_at || !valid_time(*cancelled_at))
        return invalid_plan_row();
    plan.cancellation = RecurringPlanCancellation{*event, *cancelled_at};
    return plan;
}

Result<std::vector<RecurringPlanRecord>> decode_plan_rows(Statement &rows, const GoalOwner &owner) {
    std::vector<RecurringPlanRecord> records;
    int step = SQLITE_OK;
    while ((step = sqlite3_step(rows.get())) == SQLITE_ROW) {
        auto plan = decode_plan(rows, owner);
        if (!plan)
            return plan.error();
        records.push_back(std::move(plan).value());
    }
    if (step != SQLITE_DONE)
        return goal_error(ErrorCode::Internal, "recurring plan query failed");
    return records;
}

Result<ActiveRecurringPlanPage> list_active_plan_rows(sqlite3 *db,
                                                      const ActiveRecurringPlanQuery &query) {
    const auto sql = std::string("SELECT ") + kPlanColumns +
                     " FROM recurring_plans WHERE tenant=?1 AND owner=?2 AND state=0 AND id>?3"
                     " ORDER BY id LIMIT ?4";
    Statement rows(db, sql.c_str());
    if (!rows.valid() || !bind_owner(rows, query.owner) ||
        !bind_text(rows, 3, query.after ? query.after->to_string() : std::string{}) ||
        sqlite3_bind_int64(rows.get(), 4, static_cast<std::int64_t>(query.limit + 1)) != SQLITE_OK)
        return goal_error(ErrorCode::Internal, "active plan list preparation failed");
    auto records = decode_plan_rows(rows, query.owner);
    if (!records)
        return records.error();
    ActiveRecurringPlanPage page{std::move(records).value(), {}};
    if (page.records.size() > query.limit) {
        page.records.pop_back();
        page.next = page.records.back().key.id;
    }
    return page;
}

Result<RecurringDuePage> read_due_plans(sqlite3 *db, const RecurringDueQuery &query) {
    const auto sql =
        std::string("SELECT ") + kPlanColumns +
        " FROM recurring_plans WHERE tenant=?1 AND owner=?2 AND state=0 AND next_at<=?3"
        " AND (next_at,id)>(?4,?5) ORDER BY next_at,id LIMIT ?6";
    Statement rows(db, sql.c_str());
    if (!rows.valid() || !bind_owner(rows, query.owner) || !bind_time(rows, 3, query.cutoff) ||
        !bind_time(rows, 4, query.after ? query.after->scheduled_at : GoalTime{}) ||
        !bind_text(rows, 5, query.after ? query.after->plan.to_string() : std::string{}) ||
        sqlite3_bind_int64(rows.get(), 6, static_cast<std::int64_t>(query.limit + 1)) != SQLITE_OK)
        return goal_error(ErrorCode::Internal, "due plan query preparation failed");
    auto records = decode_plan_rows(rows, query.owner);
    if (!records)
        return records.error();
    RecurringDuePage page{std::move(records).value(), {}};
    if (std::ranges::any_of(page.records, [](const auto &plan) { return !plan.next_at; }))
        return invalid_plan_row();
    if (page.records.size() > query.limit) {
        page.records.pop_back();
        const auto &last = page.records.back();
        page.next = RecurringDueCursor{*last.next_at, last.key.id};
    }
    return page;
}

} // namespace

Result<std::optional<RecurringPlanRecord>> storage::read_goal_plan(sqlite3 *db,
                                                                   const GoalKey &key) {
    const auto sql = std::string("SELECT ") + kPlanColumns +
                     " FROM recurring_plans WHERE tenant=?1 AND owner=?2 AND id=?3";
    Statement row(db, sql.c_str());
    if (!row.valid() || !bind_key(row, key))
        return goal_error(ErrorCode::Internal, "plan read preparation failed");
    const auto step = sqlite3_step(row.get());
    if (step == SQLITE_DONE)
        return std::optional<RecurringPlanRecord>{};
    if (step != SQLITE_ROW)
        return goal_error(ErrorCode::Internal, "plan read failed");
    auto plan = decode_plan(row, key.owner);
    if (!plan)
        return plan.error();
    return std::optional{std::move(plan).value()};
}

Result<std::optional<RecurringPlanRecord>> SqliteGoalStore::read_plan(const GoalKey &key) const {
    if (!valid_key(key))
        return goal_error(ErrorCode::InvalidArgument, "invalid recurring plan key");
    return impl_->run<std::optional<RecurringPlanRecord>>(
        {key.owner, Resource::RecurringPlan, Operation::Read, key.id},
        [key](sqlite3 *db) { return read_goal_plan(db, key); });
}

Result<ActiveRecurringPlanPage>
SqliteGoalStore::list_active_plans(const ActiveRecurringPlanQuery &query) const {
    if (!valid_owner(query.owner) || query.limit == 0 || query.limit > 128 ||
        (query.after && query.after->is_nil()))
        return goal_error(ErrorCode::InvalidArgument, "invalid active plan list query");
    return impl_->run<ActiveRecurringPlanPage>(
        {query.owner, Resource::RecurringPlan, Operation::List, {}},
        [query](sqlite3 *db) { return list_active_plan_rows(db, query); });
}

Result<RecurringDuePage> SqliteGoalStore::due_plans(const RecurringDueQuery &query) const {
    if (!valid_owner(query.owner) || !valid_time(query.cutoff) || query.limit == 0 ||
        query.limit > 128 ||
        (query.after && (!valid_time(query.after->scheduled_at) ||
                         query.after->scheduled_at > query.cutoff || query.after->plan.is_nil())))
        return goal_error(ErrorCode::InvalidArgument, "invalid due plan query");
    return impl_->run<RecurringDuePage>(
        {query.owner, Resource::RecurringPlan, Operation::ReadDue, {}},
        [query](sqlite3 *db) { return read_due_plans(db, query); });
}

} // namespace mira
