#include "sqlite_goal_store_internal.hpp"

namespace mira {
namespace {
using storage::bind_key;
using storage::bind_owner;
using storage::bind_revision;
using storage::bind_text;
using storage::bind_time;
using storage::column_text;
using storage::column_time;
using storage::goal_error;
using storage::kMaxSqlInteger;
using storage::read_goal_plan;
using storage::require_goal_capacity;
using storage::Statement;
using storage::Transaction;
using storage::valid_key;
using storage::valid_owner;
using storage::valid_time;

bool valid_occurrence(const GoalOccurrenceKey &key) {
    return valid_key(key.plan) && key.plan_revision > 0 && key.plan_revision < kMaxSqlInteger &&
           valid_time(key.scheduled_at);
}

bool bind_occurrence(Statement &statement, const GoalOccurrenceKey &key) {
    return bind_key(statement, key.plan) && bind_revision(statement, 4, key.plan_revision) &&
           bind_time(statement, 5, key.scheduled_at);
}

struct OccurrenceRow final {
    // Legacy receipts store the record time here; dispatched rows store preparation time.
    GoalTime recorded_at;
    std::optional<GoalOccurrenceDispatchReceipt> dispatch;
    std::optional<GoalTime> dispatched_at;
    bool recovery_closed = false;
};

Result<OccurrenceRow> decode_occurrence(Statement &row, const GoalOccurrenceKey &key) {
    const auto invalid_receipt = [] {
        return goal_error(ErrorCode::DataLoss, "occurrence receipt is invalid");
    };
    const auto recorded_at = column_time(row, 0);
    if (!recorded_at || *recorded_at < key.scheduled_at)
        return invalid_receipt();
    OccurrenceRow value{*recorded_at, {}, {}, sqlite3_column_int(row.get(), 6) != 0};
    const bool has_operation = sqlite3_column_type(row.get(), 1) != SQLITE_NULL;
    const bool has_submission = sqlite3_column_type(row.get(), 2) != SQLITE_NULL;
    if (has_submission != (sqlite3_column_type(row.get(), 3) != SQLITE_NULL) ||
        has_submission != (sqlite3_column_type(row.get(), 4) != SQLITE_NULL) ||
        (has_submission && !has_operation))
        return invalid_receipt();
    if (has_operation) {
        const auto operation = OperationId::parse(column_text(row, 1));
        if (!operation || operation->is_nil())
            return invalid_receipt();
        value.dispatch = GoalOccurrenceDispatchReceipt{{key, *operation}, *recorded_at, {}};
    }
    if (has_submission) {
        const auto session = SessionId::parse(column_text(row, 2));
        const auto task = TaskId::parse(column_text(row, 3));
        const auto at = column_time(row, 4);
        if (!session || session->is_nil() || !task || task->is_nil() || !at || *at < *recorded_at)
            return invalid_receipt();
        value.dispatched_at = at;
        const auto rebound = column_time(row, 5);
        if (sqlite3_column_type(row.get(), 5) != SQLITE_NULL && (!rebound || *rebound < *at))
            return invalid_receipt();
        value.dispatch->submission = GoalDispatchSubmission{*session, *task, rebound.value_or(*at)};
    }
    const bool has_source = sqlite3_column_type(row.get(), 7) != SQLITE_NULL;
    if (has_source != (sqlite3_column_type(row.get(), 8) != SQLITE_NULL) ||
        has_source != (sqlite3_column_type(row.get(), 9) != SQLITE_NULL))
        return invalid_receipt();
    if (has_source) {
        const auto session = SessionId::parse(column_text(row, 7));
        const auto task = TaskId::parse(column_text(row, 8));
        const auto witness = sqlite3_column_int64(row.get(), 9);
        if (!has_submission || !session || session->is_nil() || !task || task->is_nil() ||
            *task == value.dispatch->submission->task ||
            sqlite3_column_type(row.get(), 9) != SQLITE_INTEGER || witness <= 0)
            return invalid_receipt();
        value.dispatch->continuation_source =
            GoalContinuationSource{*session, *task, static_cast<SessionSequence>(witness)};
    }
    return value;
}

Result<std::optional<OccurrenceRow>> read_occurrence_row(sqlite3 *db,
                                                         const GoalOccurrenceKey &key) {
    Statement row(db, "SELECT recorded_at,dispatch_operation,dispatch_session,dispatch_task,"
                      " dispatched_at,rebound_at,recovery_closed,source_session,source_task,"
                      " verification_sequence FROM recurring_occurrences WHERE "
                      "tenant=?1 AND owner=?2"
                      " AND plan_id=?3 AND revision=?4 AND scheduled_at=?5");
    if (!row.valid() || !bind_occurrence(row, key))
        return goal_error(ErrorCode::Internal, "occurrence read preparation failed");
    const auto step = sqlite3_step(row.get());
    if (step == SQLITE_DONE)
        return std::optional<OccurrenceRow>{};
    if (step != SQLITE_ROW)
        return goal_error(ErrorCode::Internal, "occurrence read failed");
    auto decoded = decode_occurrence(row, key);
    if (!decoded)
        return decoded.error();
    return std::optional{std::move(decoded).value()};
}

std::optional<GoalOccurrenceReceipt> completed(const OccurrenceRow &row,
                                               const GoalOccurrenceKey &key, bool replay) {
    if (!row.dispatch)
        return GoalOccurrenceReceipt{key, row.recorded_at, replay};
    if (!row.dispatch->submission)
        return {};
    return GoalOccurrenceReceipt{key, *row.dispatched_at, replay};
}

Result<GoalOccurrenceHistoryPage> read_occurrence_history(sqlite3 *db,
                                                          const GoalOccurrenceHistoryQuery &query) {
    Statement rows(db,
                   "SELECT recorded_at,dispatch_operation,dispatch_session,dispatch_task,"
                   " dispatched_at,rebound_at,recovery_closed,source_session,source_task,"
                   " verification_sequence,revision,scheduled_at"
                   " FROM recurring_occurrences WHERE tenant=?1 AND owner=?2 AND plan_id=?3"
                   " AND (revision,scheduled_at)>(?4,?5) ORDER BY revision,scheduled_at LIMIT ?6");
    if (!rows.valid() || !bind_key(rows, query.plan) ||
        !bind_revision(rows, 4, query.after ? query.after->plan_revision : 0) ||
        !bind_time(rows, 5, query.after ? query.after->scheduled_at : GoalTime{}) ||
        sqlite3_bind_int64(rows.get(), 6, static_cast<std::int64_t>(query.limit + 1)) != SQLITE_OK)
        return goal_error(ErrorCode::Internal, "occurrence history query preparation failed");
    GoalOccurrenceHistoryPage page;
    int step = SQLITE_OK;
    while ((step = sqlite3_step(rows.get())) == SQLITE_ROW) {
        if (page.records.size() == query.limit) {
            page.next = page.records.back().key;
            return page;
        }
        const auto revision = sqlite3_column_int64(rows.get(), 10);
        const auto time = column_time(rows, 11);
        if (sqlite3_column_type(rows.get(), 10) != SQLITE_INTEGER || revision <= 0 ||
            revision >= kMaxSqlInteger || !time || !valid_time(*time))
            return goal_error(ErrorCode::DataLoss, "occurrence history identity is invalid");
        const GoalOccurrenceKey key{query.plan, static_cast<std::uint64_t>(revision), *time};
        auto row = decode_occurrence(rows, key);
        if (!row)
            return row.error();
        const auto recorded = completed(row.value(), key, false);
        page.records.push_back({key, recorded, row.value().dispatch});
    }
    if (step != SQLITE_DONE)
        return goal_error(ErrorCode::Internal, "occurrence history query failed");
    return page;
}

bool is_current(const std::optional<RecurringPlanRecord> &plan, const GoalOccurrenceKey &key) {
    return plan && plan->state == RecurringPlanState::Active &&
           plan->revision == key.plan_revision && plan->next_at == key.scheduled_at;
}

Result<std::optional<GoalTime>> next_occurrence(const RecurringPlanRecord &plan) {
    const auto &definition = *plan.definition;
    const auto scheduled = plan.original_at.value_or(*plan.next_at);
    if (definition.calendar) {
        if (scheduled.time_since_epoch().count() == kMaxSqlInteger)
            return goal_error(ErrorCode::ResourceExhausted, "recurring plan time range reached");
        return next_goal_calendar_occurrence(*definition.calendar,
                                             scheduled + std::chrono::milliseconds{1});
    }
    if (scheduled.time_since_epoch().count() > kMaxSqlInteger - definition.interval.count())
        return goal_error(ErrorCode::ResourceExhausted, "recurring plan time range reached");
    return std::optional{scheduled + definition.interval};
}

Result<void> advance_occurrence(sqlite3 *db, const GoalOccurrenceKey &key,
                                const RecurringPlanRecord &plan) {
    const auto next = next_occurrence(plan);
    if (!next)
        return next.error();
    Statement advance(
        db, "UPDATE recurring_plans SET next_at=?6,original_at=NULL WHERE tenant=?1 AND owner=?2"
            " AND id=?3 AND revision=?4 AND next_at=?5 AND state=0");
    if (!advance.valid() || !bind_occurrence(advance, key) ||
        !bind_time(advance, 6, next.value()) || sqlite3_step(advance.get()) != SQLITE_DONE ||
        sqlite3_changes(db) != 1)
        return goal_error(ErrorCode::Internal, "recurring plan advance failed");
    return {};
}

Result<void> insert_occurrence(sqlite3 *db, std::size_t capacity, const GoalOccurrenceKey &key,
                               GoalTime recorded_at, std::optional<OperationId> operation = {}) {
    if (auto room =
            require_goal_capacity(db, "SELECT count(*) FROM recurring_occurrences", capacity);
        !room)
        return room.error();
    Statement insert(db,
                     "INSERT INTO recurring_occurrences(tenant,owner,plan_id,revision,"
                     " scheduled_at,recorded_at,dispatch_operation) VALUES(?1,?2,?3,?4,?5,?6,?7)");
    if (!insert.valid() || !bind_occurrence(insert, key) || !bind_time(insert, 6, recorded_at) ||
        !(operation ? bind_text(insert, 7, operation->to_string())
                    : sqlite3_bind_null(insert.get(), 7) == SQLITE_OK) ||
        sqlite3_step(insert.get()) != SQLITE_DONE || sqlite3_changes(db) != 1)
        return goal_error(ErrorCode::Internal, "occurrence write failed");
    return {};
}

Result<GoalOccurrenceReceipt> record_occurrence_row(sqlite3 *db, std::size_t capacity,
                                                    const GoalOccurrenceKey &key,
                                                    GoalTime recorded_at) {
    Transaction transaction(db);
    if (!transaction.valid())
        return goal_error(ErrorCode::Unavailable, "occurrence transaction unavailable");
    const auto stored = read_occurrence_row(db, key);
    if (!stored)
        return stored.error();
    if (stored.value()) {
        if (auto receipt = completed(*stored.value(), key, true))
            return *receipt;
        return goal_error(ErrorCode::InvalidState, "occurrence dispatch is already prepared");
    }
    const auto plan = read_goal_plan(db, key.plan);
    if (!plan)
        return plan.error();
    if (!is_current(plan.value(), key))
        return goal_error(ErrorCode::InvalidState,
                          "occurrence does not match the current due plan");
    if (auto inserted = insert_occurrence(db, capacity, key, recorded_at); !inserted)
        return inserted.error();
    if (auto advanced = advance_occurrence(db, key, *plan.value()); !advanced)
        return advanced.error();
    if (auto saved = transaction.commit(); !saved)
        return saved.error();
    return GoalOccurrenceReceipt{key, recorded_at, false};
}

Result<GoalOccurrenceDispatchPreparation> prepare_occurrence(sqlite3 *db, std::size_t capacity,
                                                             const GoalOccurrenceKey &key,
                                                             GoalTime cutoff) {
    Transaction transaction(db);
    if (!transaction.valid())
        return goal_error(ErrorCode::Unavailable, "occurrence dispatch transaction unavailable");
    const auto plan = read_goal_plan(db, key.plan);
    if (!plan)
        return plan.error();
    if (!is_current(plan.value(), key))
        return goal_error(ErrorCode::InvalidState, "occurrence no longer matches the due plan");
    const auto stored = read_occurrence_row(db, key);
    if (!stored)
        return stored.error();
    if (stored.value()) {
        if (stored.value()->dispatch && !stored.value()->dispatch->submission)
            return GoalOccurrenceDispatchPreparation{*stored.value()->dispatch, false};
        return goal_error(ErrorCode::InvalidState, "occurrence is already recorded");
    }
    if (auto next = next_occurrence(*plan.value()); !next)
        return next.error();
    const auto operation = OperationId::generate();
    if (auto inserted = insert_occurrence(db, capacity, key, cutoff, operation); !inserted)
        return inserted.error();
    if (auto saved = transaction.commit(); !saved)
        return saved.error();
    return GoalOccurrenceDispatchPreparation{{{key, operation}, cutoff, {}}, true};
}

Result<GoalOccurrenceDispatchReceipt> record_submission(sqlite3 *db,
                                                        const GoalOccurrenceDispatchKey &key,
                                                        const GoalDispatchSubmission &submission) {
    Transaction transaction(db);
    if (!transaction.valid())
        return goal_error(ErrorCode::Unavailable, "occurrence submission transaction unavailable");
    const auto stored = read_occurrence_row(db, key.occurrence);
    if (!stored)
        return stored.error();
    if (!stored.value() || !stored.value()->dispatch || stored.value()->dispatch->key != key)
        return goal_error(ErrorCode::NotFound, "occurrence dispatch identity is unavailable");
    auto receipt = *stored.value()->dispatch;
    if (receipt.submission) {
        if (*receipt.submission != submission)
            return goal_error(ErrorCode::AlreadyExists, "occurrence submission conflicts");
        return receipt;
    }
    if (submission.submitted_at < receipt.prepared_at)
        return goal_error(ErrorCode::InvalidArgument, "occurrence submission predates preparation");
    const auto plan = read_goal_plan(db, key.occurrence.plan);
    if (!plan)
        return plan.error();
    if (is_current(plan.value(), key.occurrence)) {
        if (auto advanced = advance_occurrence(db, key.occurrence, *plan.value()); !advanced)
            return advanced.error();
    }
    Statement update(db, "UPDATE recurring_occurrences SET dispatch_session=?6,dispatch_task=?7,"
                         " dispatched_at=?8 WHERE tenant=?1 AND owner=?2 AND plan_id=?3"
                         " AND revision=?4 AND scheduled_at=?5 AND dispatched_at IS NULL");
    if (!update.valid() || !bind_occurrence(update, key.occurrence) ||
        !bind_text(update, 6, submission.session.to_string()) ||
        !bind_text(update, 7, submission.task.to_string()) ||
        !bind_time(update, 8, submission.submitted_at) ||
        sqlite3_step(update.get()) != SQLITE_DONE || sqlite3_changes(db) != 1)
        return goal_error(ErrorCode::Internal, "occurrence submission write failed");
    if (auto saved = transaction.commit(); !saved)
        return saved.error();
    receipt.submission = submission;
    return receipt;
}
Result<GoalOccurrenceRecoveryPage>
read_recovery_page(sqlite3 *db, const GoalOwner &owner, std::size_t limit,
                   const std::optional<GoalOccurrenceKey> &after) {
    constexpr const char *sql =
        "SELECT o.plan_id,o.revision,o.scheduled_at FROM recurring_occurrences o"
        " JOIN recurring_plans p ON (p.tenant,p.owner,p.id,p.revision)="
        " (o.tenant,o.owner,o.plan_id,o.revision) AND p.state=0"
        " WHERE o.tenant=?1 AND o.owner=?2 AND o.dispatched_at IS NOT NULL"
        " AND o.recovery_closed=0 AND (o.plan_id,o.revision,o.scheduled_at)>(?3,?4,?5)"
        " ORDER BY o.plan_id,o.revision,o.scheduled_at LIMIT ?6";
    Statement query(db, sql);
    if (!query.valid() || !bind_owner(query, owner) ||
        !bind_text(query, 3, after ? after->plan.id.to_string() : std::string{}) ||
        !bind_revision(query, 4, after ? after->plan_revision : 0) ||
        !bind_time(query, 5, after ? after->scheduled_at : GoalTime{}) ||
        sqlite3_bind_int64(query.get(), 6, static_cast<std::int64_t>(limit + 1)) != SQLITE_OK)
        return goal_error(ErrorCode::Internal, "occurrence recovery query preparation failed");
    GoalOccurrenceRecoveryPage page;
    int step = SQLITE_OK;
    while ((step = sqlite3_step(query.get())) == SQLITE_ROW) {
        if (page.records.size() == limit) {
            page.next = page.records.back().key.occurrence;
            return page;
        }
        const auto plan = Id128::parse(column_text(query, 0));
        const auto revision = sqlite3_column_int64(query.get(), 1);
        const auto at = column_time(query, 2);
        if (!plan || plan->is_nil() || revision <= 0 || !at)
            return goal_error(ErrorCode::DataLoss, "occurrence recovery key is invalid");
        const GoalOccurrenceKey key{{owner, *plan}, static_cast<std::uint64_t>(revision), *at};
        const auto row = read_occurrence_row(db, key);
        if (!row)
            return row.error();
        if (!row.value() || !row.value()->dispatch || !row.value()->dispatch->submission)
            return goal_error(ErrorCode::DataLoss, "occurrence recovery receipt is unavailable");
        page.records.push_back(*row.value()->dispatch);
    }
    if (step != SQLITE_DONE)
        return goal_error(ErrorCode::Internal, "occurrence recovery query failed");
    return page;
}

Result<bool> update_recovery(sqlite3 *db, const GoalOccurrenceDispatchReceipt &expected,
                             const std::optional<GoalOccurrenceDispatchReceipt> &replacement) {
    const auto &key = expected.key.occurrence;
    Transaction transaction(db);
    if (!transaction.valid())
        return goal_error(ErrorCode::Unavailable, "occurrence recovery transaction unavailable");
    const auto row = read_occurrence_row(db, key);
    if (!row)
        return row.error();
    const auto source = replacement ? replacement->continuation_source : std::nullopt;
    if (!row.value() || row.value()->dispatch != expected ||
        (row.value()->recovery_closed && (!source || source == expected.continuation_source)) ||
        (replacement && expected.continuation_source && !source))
        return false;
    const auto plan = read_goal_plan(db, key.plan);
    if (!plan)
        return plan.error();
    if (!plan.value() || plan.value()->state != RecurringPlanState::Active ||
        plan.value()->revision != key.plan_revision)
        return false;

    Statement update(
        db, replacement
                ? "UPDATE recurring_occurrences SET dispatch_operation=?6,dispatch_session=?7,"
                  " dispatch_task=?8,rebound_at=?9,source_session=?10,source_task=?11,"
                  " verification_sequence=?12,recovery_closed=0"
                  " WHERE tenant=?1 AND owner=?2 AND plan_id=?3"
                  " AND revision=?4 AND scheduled_at=?5"
                : "UPDATE recurring_occurrences SET recovery_closed=1 WHERE tenant=?1 AND owner=?2"
                  " AND plan_id=?3 AND revision=?4 AND scheduled_at=?5");
    if (!update.valid() || !bind_occurrence(update, key))
        return goal_error(ErrorCode::Internal, "occurrence recovery write preparation failed");
    if (replacement) {
        const auto &task = *replacement->submission;
        if (!bind_text(update, 6, replacement->key.operation.to_string()) ||
            !bind_text(update, 7, task.session.to_string()) ||
            !bind_text(update, 8, task.task.to_string()) ||
            !bind_time(update, 9, task.submitted_at))
            return goal_error(ErrorCode::Internal, "occurrence recovery binding failed");
    }
    if (source && (!bind_text(update, 10, source->session.to_string()) ||
                   !bind_text(update, 11, source->task.to_string()) ||
                   !bind_revision(update, 12, source->verification_sequence)))
        return goal_error(ErrorCode::Internal, "occurrence continuation binding failed");
    if (sqlite3_step(update.get()) != SQLITE_DONE || sqlite3_changes(db) != 1)
        return goal_error(ErrorCode::Internal, "occurrence recovery write failed");
    if (auto saved = transaction.commit(); !saved)
        return saved.error();
    return true;
}
} // namespace

Result<std::optional<GoalTime>> storage::adjusted_occurrence(const RecurringPlanRecord &plan,
                                                             std::optional<GoalTime> due_at) {
    const auto following = next_occurrence(plan);
    if (!following || !due_at)
        return following;
    const auto &calendar = plan.definition->calendar;
    if (calendar && (*due_at < calendar->valid_from || *due_at >= calendar->valid_until))
        return goal_error(ErrorCode::InvalidArgument, "new time outside calendar coverage");
    if (following.value() && *due_at >= *following.value())
        return goal_error(ErrorCode::InvalidArgument, "new time must precede the next occurrence");
    return due_at;
}

Result<RecurringPlanRecord> SqliteGoalStore::adjust_occurrence(const GoalOccurrenceKey &key,
                                                               std::optional<GoalTime> due_at,
                                                               EventId evidence) {
    if (!valid_occurrence(key) || key.plan_revision >= kMaxSqlInteger - 1 || evidence.is_nil())
        return goal_error(ErrorCode::InvalidArgument, "invalid occurrence adjustment");
    return impl_->run<RecurringPlanRecord>(
        {key.plan.owner, GoalStoreResource::RecurringPlan, GoalStoreOperation::Replace,
         key.plan.id},
        [key, due_at, evidence](sqlite3 *db) -> Result<RecurringPlanRecord> {
            Transaction transaction(db);
            if (!transaction.valid())
                return goal_error(ErrorCode::Unavailable, "occurrence adjustment unavailable");
            auto current = read_goal_plan(db, key.plan);
            if (!current)
                return current.error();
            // A due notification may already be queued before its occurrence is recorded.
            const auto now = std::chrono::floor<std::chrono::milliseconds>(Timestamp::now().wall);
            if (!is_current(current.value(), key) || key.scheduled_at <= now)
                return goal_error(ErrorCode::InvalidState, "occurrence changed or already due");
            auto plan = std::move(*current.value());
            if (due_at && *due_at <= now)
                return goal_error(ErrorCode::InvalidArgument, "new time must be in the future");
            const auto adjusted = storage::adjusted_occurrence(plan, due_at);
            if (!adjusted)
                return adjusted.error();
            const auto original = plan.original_at.value_or(key.scheduled_at);
            plan.original_at =
                due_at && *due_at != original ? std::optional{original} : std::nullopt;
            plan.next_at = adjusted.value();
            Statement update(db, "UPDATE recurring_plans SET revision=revision+1,next_at=?6,"
                                 " original_at=?7,source_event=?8 WHERE tenant=?1 AND owner=?2"
                                 " AND id=?3 AND revision=?4 AND next_at=?5 AND state=0");
            if (!update.valid() || !bind_occurrence(update, key) ||
                !bind_time(update, 6, plan.next_at) || !bind_time(update, 7, plan.original_at) ||
                !bind_text(update, 8, evidence.to_string()) ||
                sqlite3_step(update.get()) != SQLITE_DONE || sqlite3_changes(db) != 1)
                return goal_error(ErrorCode::Internal, "occurrence adjustment failed");
            if (auto saved = transaction.commit(); !saved)
                return saved.error();
            ++plan.revision;
            plan.definition->source_event = evidence;
            return plan;
        });
}

Result<GoalOccurrenceReceipt> SqliteGoalStore::record_occurrence(const GoalOccurrenceKey &key,
                                                                 GoalTime recorded_at) {
    if (!valid_occurrence(key) || recorded_at < key.scheduled_at)
        return goal_error(ErrorCode::InvalidArgument, "invalid occurrence recording");
    return impl_->run<GoalOccurrenceReceipt>(
        {key.plan.owner, GoalStoreResource::RecurringPlan, GoalStoreOperation::RecordOccurrence,
         key.plan.id},
        [key, recorded_at, capacity = impl_->options.max_occurrences](sqlite3 *db) {
            return record_occurrence_row(db, capacity, key, recorded_at);
        });
}

Result<std::optional<GoalOccurrenceReceipt>>
SqliteGoalStore::read_occurrence(const GoalOccurrenceKey &key) const {
    if (!valid_occurrence(key))
        return goal_error(ErrorCode::InvalidArgument, "invalid occurrence key");
    return impl_->run<std::optional<GoalOccurrenceReceipt>>(
        {key.plan.owner, GoalStoreResource::RecurringPlan, GoalStoreOperation::ReadOccurrence,
         key.plan.id},
        [key](sqlite3 *db) -> Result<std::optional<GoalOccurrenceReceipt>> {
            const auto stored = read_occurrence_row(db, key);
            if (!stored)
                return stored.error();
            return stored.value() ? completed(*stored.value(), key, false) : std::nullopt;
        });
}

Result<GoalOccurrenceHistoryPage>
SqliteGoalStore::list_occurrence_history(const GoalOccurrenceHistoryQuery &query) const {
    if (!valid_key(query.plan) || query.limit == 0 || query.limit > 128 ||
        (query.after && (!valid_occurrence(*query.after) || query.after->plan != query.plan)))
        return goal_error(ErrorCode::InvalidArgument, "invalid occurrence history query");
    return impl_->run<GoalOccurrenceHistoryPage>(
        {query.plan.owner, GoalStoreResource::RecurringPlan,
         GoalStoreOperation::ReadOccurrenceHistory, query.plan.id},
        [query](sqlite3 *db) { return read_occurrence_history(db, query); });
}

Result<GoalOccurrenceDispatchReceipt>
SqliteGoalStore::prepare_occurrence_dispatch(const GoalOccurrenceKey &key, GoalTime cutoff) {
    auto prepared = prepare_occurrence_dispatch_attempt(key, cutoff);
    if (!prepared)
        return prepared.error();
    return std::move(prepared).value().receipt;
}

Result<GoalOccurrenceDispatchPreparation>
SqliteGoalStore::prepare_occurrence_dispatch_attempt(const GoalOccurrenceKey &key,
                                                     GoalTime cutoff) {
    if (!valid_occurrence(key) || cutoff < key.scheduled_at)
        return goal_error(ErrorCode::InvalidArgument, "invalid occurrence dispatch preparation");
    return impl_->run<GoalOccurrenceDispatchPreparation>(
        {key.plan.owner, GoalStoreResource::RecurringPlan, GoalStoreOperation::PrepareDispatch,
         key.plan.id},
        [key, cutoff, capacity = impl_->options.max_occurrences](sqlite3 *db) {
            return prepare_occurrence(db, capacity, key, cutoff);
        });
}

Result<std::optional<GoalOccurrenceDispatchReceipt>>
SqliteGoalStore::read_occurrence_dispatch(const GoalOccurrenceKey &key) const {
    return read_occurrence_dispatch_for(key, GoalStoreOperation::ReadDispatch);
}

Result<std::optional<GoalOccurrenceDispatchReceipt>>
SqliteGoalStore::read_occurrence_dispatch_for(const GoalOccurrenceKey &key,
                                              GoalStoreOperation operation) const {
    if (!valid_occurrence(key))
        return goal_error(ErrorCode::InvalidArgument, "invalid occurrence dispatch key");
    return impl_->run<std::optional<GoalOccurrenceDispatchReceipt>>(
        {key.plan.owner, GoalStoreResource::RecurringPlan, operation, key.plan.id},
        [key, operation](sqlite3 *db) -> Result<std::optional<GoalOccurrenceDispatchReceipt>> {
            if (operation == GoalStoreOperation::RecordDispatchCompletion) {
                const auto plan = read_goal_plan(db, key.plan);
                if (!plan)
                    return plan.error();
                if (!plan.value() || plan.value()->state != RecurringPlanState::Active ||
                    plan.value()->revision != key.plan_revision)
                    return std::optional<GoalOccurrenceDispatchReceipt>{};
            }
            const auto stored = read_occurrence_row(db, key);
            if (!stored)
                return stored.error();
            return stored.value() ? stored.value()->dispatch : std::nullopt;
        });
}

Result<GoalOccurrenceDispatchReceipt>
SqliteGoalStore::record_occurrence_submission(const GoalOccurrenceDispatchKey &key,
                                              GoalDispatchSubmission submission) {
    if (!valid_occurrence(key.occurrence) || key.operation.is_nil() ||
        submission.session.is_nil() || submission.task.is_nil() ||
        !valid_time(submission.submitted_at))
        return goal_error(ErrorCode::InvalidArgument, "invalid occurrence submission");
    return impl_->run<GoalOccurrenceDispatchReceipt>(
        {key.occurrence.plan.owner, GoalStoreResource::RecurringPlan,
         GoalStoreOperation::RecordDispatchSubmission, key.occurrence.plan.id},
        [key, submission](sqlite3 *db) { return record_submission(db, key, submission); });
}
Result<GoalOccurrenceRecoveryPage>
SqliteGoalStore::pending_occurrence_recoveries(const GoalOwner &owner, std::size_t limit,
                                               std::optional<GoalOccurrenceKey> after) const {
    if (!valid_owner(owner) || limit == 0 || limit > 128 ||
        (after && (!valid_occurrence(*after) || after->plan.owner != owner)))
        return goal_error(ErrorCode::InvalidArgument, "invalid occurrence recovery query");
    return impl_->run<GoalOccurrenceRecoveryPage>(
        {owner, GoalStoreResource::RecurringPlan, GoalStoreOperation::ReadOccurrenceRecovery, {}},
        [owner, limit, after](sqlite3 *db) { return read_recovery_page(db, owner, limit, after); });
}

Result<bool> SqliteGoalStore::update_occurrence_recovery(
    const GoalOccurrenceDispatchReceipt &expected,
    std::optional<GoalOccurrenceDispatchReceipt> replacement) {
    const auto &key = expected.key.occurrence;
    if (!valid_occurrence(key) || expected.key.operation.is_nil() || !expected.submission ||
        (replacement &&
         (replacement->continuation_source || replacement->key.occurrence != key ||
          replacement->key.operation.is_nil() ||
          replacement->key.operation == expected.key.operation ||
          replacement->prepared_at != expected.prepared_at || !replacement->submission ||
          replacement->submission->session.is_nil() || replacement->submission->task.is_nil() ||
          replacement->submission->task == expected.submission->task ||
          replacement->submission->submitted_at < expected.submission->submitted_at)))
        return goal_error(ErrorCode::InvalidArgument, "invalid occurrence recovery update");
    return impl_->run<bool>({key.plan.owner, GoalStoreResource::RecurringPlan,
                             GoalStoreOperation::UpdateOccurrenceRecovery, key.plan.id},
                            [expected, replacement](sqlite3 *db) {
                                return update_recovery(db, expected, replacement);
                            });
}

Result<GoalOccurrenceDispatchReceipt> SqliteGoalStore::record_occurrence_continuation(
    const GoalOccurrenceDispatchReceipt &expected, OperationId successor,
    GoalDispatchSubmission submission, SessionSequence verification_sequence) {
    if (!expected.submission)
        return goal_error(ErrorCode::InvalidArgument, "missing occurrence continuation source");
    return write_occurrence_continuation(
        expected, successor, submission,
        {expected.submission->session, expected.submission->task, verification_sequence});
}

Result<GoalOccurrenceDispatchReceipt>
SqliteGoalStore::redeliver_occurrence_continuation(const GoalOccurrenceDispatchReceipt &expected,
                                                   OperationId successor,
                                                   GoalDispatchSubmission submission) {
    if (!expected.continuation_source)
        return goal_error(ErrorCode::InvalidArgument, "missing occurrence continuation source");
    return write_occurrence_continuation(expected, successor, submission,
                                         *expected.continuation_source);
}

Result<GoalOccurrenceDispatchReceipt> SqliteGoalStore::write_occurrence_continuation(
    const GoalOccurrenceDispatchReceipt &expected, OperationId successor,
    GoalDispatchSubmission submission, GoalContinuationSource source) {
    const auto &key = expected.key.occurrence;
    if (!valid_occurrence(key) || expected.key.operation.is_nil() || !expected.submission ||
        successor.is_nil() || successor == expected.key.operation || submission.session.is_nil() ||
        submission.task.is_nil() || submission.task == expected.submission->task ||
        submission.submitted_at < expected.submission->submitted_at ||
        source.task == submission.task || source.verification_sequence == 0 ||
        source.verification_sequence >= kMaxSqlInteger)
        return goal_error(ErrorCode::InvalidArgument, "invalid occurrence continuation");
    const GoalOccurrenceDispatchReceipt replacement{
        {key, successor}, expected.prepared_at, submission, source};
    return impl_->run<GoalOccurrenceDispatchReceipt>(
        {key.plan.owner, GoalStoreResource::RecurringPlan,
         GoalStoreOperation::RecordOccurrenceContinuation, key.plan.id},
        [expected, replacement](sqlite3 *db) -> Result<GoalOccurrenceDispatchReceipt> {
            const auto saved = update_recovery(db, expected, replacement);
            if (!saved)
                return saved.error();
            if (!saved.value())
                return goal_error(ErrorCode::InvalidState,
                                  "occurrence changed before continuation");
            return replacement;
        });
}

} // namespace mira
