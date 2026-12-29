#include <mira/sqlite_goal_store.hpp>

#include "sqlite_goal_calendar.hpp"
#include "sqlite_goal_store_internal.hpp"
#include "sqlite_store_open.hpp"

#include <mira/content_markers.hpp>
#include <mira/json.hpp>

#include <algorithm>
#include <set>
#include <utility>

namespace mira {
namespace {
using storage::bind_key;
using storage::bind_owner;
using storage::bind_revision;
using storage::bind_text;
using storage::bind_time;
using storage::column_text;
using storage::column_time;
using storage::create_goal_row;
using storage::first_plan_occurrence;
using storage::goal_error;
using storage::kMaxSqlInteger;
using storage::read_goal;
using storage::read_goal_plan;
using storage::require_goal_capacity;
using storage::Statement;
using storage::Transaction;
using storage::valid_key;
using storage::valid_owner;
using storage::valid_time;
using storage::validate_creation;
using Resource = GoalStoreResource;
using Operation = GoalStoreOperation;

constexpr const char *kColumns =
    "id,state,revision,kind,title,source_event,created_at,due_at,"
    "expires_at,resolution_event,resolved_at,(SELECT count(*) FROM goal_reminders r"
    " WHERE r.tenant=goals.tenant AND r.owner=goals.owner AND r.goal_id=goals.id)";
constexpr const char *kGoalTable =
    "CREATE TABLE goals(tenant TEXT NOT NULL,owner TEXT NOT NULL,id TEXT NOT NULL,"
    " state INTEGER NOT NULL CHECK(state BETWEEN 0 AND 4),"
    " revision INTEGER NOT NULL CHECK(revision >= 1),"
    " kind INTEGER,title TEXT,source_event TEXT,created_at INTEGER,due_at INTEGER,expires_at "
    "INTEGER,"
    " resolution_event TEXT,resolved_at INTEGER,PRIMARY KEY(tenant,owner,id));";
constexpr const char *kGoalIndexes =
    "CREATE INDEX goals_due ON goals(tenant,owner,due_at,id) WHERE state=0;"
    "CREATE INDEX goals_by_owner_state ON goals(tenant,owner,state,id);";
constexpr const char *kDueNotificationSchema =
    "CREATE TABLE IF NOT EXISTS goal_due_notifications(tenant TEXT NOT NULL,owner TEXT NOT NULL,goal_id TEXT NOT NULL,"
    " due_at INTEGER NOT NULL,revision INTEGER NOT NULL,evidence TEXT NOT NULL,notified_at INTEGER NOT NULL,"
    " PRIMARY KEY(tenant,owner,goal_id,due_at));"
    "CREATE INDEX IF NOT EXISTS goal_due_notifications_owner ON goal_due_notifications(tenant,owner,notified_at);";
constexpr const char *kGoalHistorySchema =
    "CREATE TABLE goal_corrections(tenant TEXT NOT NULL,owner TEXT NOT NULL,goal_id TEXT NOT NULL,"
    " revision INTEGER NOT NULL,kind INTEGER NOT NULL,title TEXT NOT NULL,source_event TEXT NOT "
    "NULL,"
    " created_at INTEGER NOT NULL,due_at INTEGER,expires_at INTEGER,"
    " PRIMARY KEY(tenant,owner,goal_id,revision), UNIQUE(tenant,owner,goal_id,source_event));"
    "CREATE TABLE goal_reminders(tenant TEXT NOT NULL,owner TEXT NOT NULL,goal_id TEXT NOT NULL,"
    " evidence TEXT NOT NULL,revision INTEGER NOT NULL,delivered_at INTEGER NOT NULL,"
    " PRIMARY KEY(tenant,owner,goal_id,evidence));";
constexpr const char *kRecurringSchema =
    "CREATE TABLE recurring_plans(tenant TEXT NOT NULL,owner TEXT NOT NULL,id TEXT NOT NULL,"
    " state INTEGER NOT NULL CHECK(state BETWEEN 0 AND 2),"
    " revision INTEGER NOT NULL CHECK(revision >= 1),"
    " title TEXT,source_event TEXT,first_at INTEGER,interval_ms INTEGER,next_at INTEGER,"
    " cancellation_event TEXT,cancelled_at INTEGER,PRIMARY KEY(tenant,owner,id));"
    "CREATE INDEX recurring_plans_due ON recurring_plans(tenant,owner,next_at,id) WHERE state=0;"
    "CREATE TABLE recurring_occurrences(tenant TEXT NOT NULL,owner TEXT NOT NULL,plan_id TEXT NOT "
    "NULL,"
    " revision INTEGER NOT NULL,scheduled_at INTEGER NOT NULL,recorded_at INTEGER NOT NULL,"
    " PRIMARY KEY(tenant,owner,plan_id,revision,scheduled_at));";
constexpr const char *kCalendarSchema = "ALTER TABLE recurring_plans ADD COLUMN calendar TEXT;";

constexpr const char *kOriginalAtSchema =
    "ALTER TABLE recurring_plans ADD COLUMN original_at INTEGER;";

bool valid_title(const std::string &title) {
    return title.size() <= 512 && title.find_first_not_of(" \t\r\n") != std::string::npos &&
           title.find('\0') == std::string::npos &&
           parse_json(canonical_json_string(JsonValue{title}));
}

bool valid_definition(const GoalDefinition &value) {
    return (value.kind == GoalKind::Task || (value.kind == GoalKind::Commitment && value.due_at)) &&
           !value.source_event.is_nil() && valid_time(value.created_at) &&
           (!value.due_at || *value.due_at >= value.created_at) &&
           (!value.expires_at || (*value.expires_at > value.created_at &&
                                  (!value.due_at || *value.expires_at > *value.due_at))) &&
           valid_title(value.title);
}

bool valid_resolution(const GoalResolution &resolution) {
    return (resolution.state == GoalState::Fulfilled || resolution.state == GoalState::Cancelled ||
            resolution.state == GoalState::Expired) &&
           !resolution.evidence.is_nil() && valid_time(resolution.at);
}

bool resolution_matches_definition(const GoalResolution &resolution,
                                   const GoalDefinition &definition) {
    if (resolution.at < definition.created_at)
        return false;
    const bool expired = definition.expires_at && resolution.at >= *definition.expires_at;
    if (resolution.state == GoalState::Expired)
        return expired;
    return resolution.state == GoalState::Cancelled || !expired;
}

bool null_column(Statement &s, int index) {
    return sqlite3_column_type(s.get(), index) == SQLITE_NULL;
}

Error corrupt_row() { return goal_error(ErrorCode::DataLoss, "goal store row is invalid"); }

Result<GoalDefinition> decode_definition(Statement &s, int column) {
    const auto kind = sqlite3_column_int64(s.get(), column);
    const auto source = EventId::parse(column_text(s, column + 2));
    const auto created = column_time(s, column + 3);
    const auto due_at = column_time(s, column + 4);
    const auto expires_at = column_time(s, column + 5);
    if (sqlite3_column_type(s.get(), column) != SQLITE_INTEGER || kind < 0 || kind > 1 || !source ||
        !created || (!due_at && !null_column(s, column + 4)) ||
        (!expires_at && !null_column(s, column + 5)))
        return corrupt_row();
    GoalDefinition value{static_cast<GoalKind>(kind),
                         column_text(s, column + 1),
                         *source,
                         *created,
                         due_at,
                         expires_at};
    if (!valid_definition(value))
        return corrupt_row();
    return value;
}

Result<GoalRecord> decode_record(Statement &s, const GoalOwner &owner) {
    const auto id = Id128::parse(column_text(s, 0));
    const int state = sqlite3_column_int(s.get(), 1);
    const auto revision = sqlite3_column_int64(s.get(), 2);
    const auto reminders = sqlite3_column_int64(s.get(), 11);
    if (!id || id->is_nil() || sqlite3_column_type(s.get(), 1) != SQLITE_INTEGER ||
        sqlite3_column_type(s.get(), 2) != SQLITE_INTEGER || state < 0 || state > 4 ||
        revision < 1 || reminders < 0 || reminders > 128)
        return corrupt_row();
    GoalRecord record{
        {owner, *id}, static_cast<GoalState>(state), static_cast<std::uint64_t>(revision), {}, {}};
    record.reminder_count = static_cast<std::size_t>(reminders);
    if (record.state == GoalState::Erased) {
        if (reminders != 0)
            return corrupt_row();
        for (int column = 3; column <= 10; ++column)
            if (!null_column(s, column))
                return corrupt_row();
        return record;
    }
    auto definition = decode_definition(s, 3);
    if (!definition)
        return definition.error();
    record.definition = std::move(definition).value();
    if (record.state == GoalState::Pending) {
        if (!null_column(s, 9) || !null_column(s, 10))
            return corrupt_row();
        return record;
    }
    const auto evidence = EventId::parse(column_text(s, 9));
    const auto resolved_at = column_time(s, 10);
    if (revision < 2 || !evidence || !resolved_at)
        return corrupt_row();
    record.resolution = GoalResolution{record.state, *evidence, *resolved_at};
    if (!valid_resolution(*record.resolution) ||
        !resolution_matches_definition(*record.resolution, *record.definition))
        return corrupt_row();
    return record;
}

} // namespace

Result<std::optional<GoalRecord>> storage::read_goal(sqlite3 *db, const GoalKey &key) {
    const auto sql =
        std::string("SELECT ") + kColumns + " FROM goals WHERE tenant=?1 AND owner=?2 AND id=?3";
    Statement row(db, sql.c_str());
    if (!row.valid() || !bind_key(row, key))
        return goal_error(ErrorCode::Internal, "goal read preparation failed");
    const auto step = sqlite3_step(row.get());
    if (step == SQLITE_DONE)
        return std::optional<GoalRecord>{};
    if (step != SQLITE_ROW)
        return goal_error(ErrorCode::Internal, "goal read failed");
    auto result = decode_record(row, key.owner);
    if (!result)
        return result.error();
    return std::optional{std::move(result).value()};
}

Result<void> storage::validate_creation(const GoalKey &key, const GoalDefinition &definition) {
    if (!valid_key(key) || !valid_definition(definition))
        return goal_error(ErrorCode::InvalidArgument, "invalid goal definition");
    if (matches_content_marker(definition.title, default_forbidden_content_markers()))
        return goal_error(ErrorCode::SafetyRejected, "goal title is not retainable");
    return {};
}

Result<GoalCreationReceipt> storage::create_goal_row(sqlite3 *db,
                                                     const SqliteGoalStoreOptions &options,
                                                     const GoalKey &key,
                                                     GoalDefinition definition) {
    auto prior = read_goal(db, key);
    if (!prior)
        return prior.error();
    if (prior.value()) {
        if (prior.value()->state == GoalState::Pending && prior.value()->revision == 1 &&
            prior.value()->definition == definition)
            return GoalCreationReceipt{std::move(*prior.value()), true};
        return goal_error(ErrorCode::InvalidState, "goal ID is already recorded or erased");
    }
    if (auto room = require_goal_capacity(db, "SELECT count(*) FROM goals", options.max_goals);
        !room)
        return room.error();
    if (auto room = require_goal_capacity(
            db, "SELECT count(*) FROM goals WHERE tenant=?1 AND owner=?2 AND state=0",
            options.max_pending_per_owner, &key.owner);
        !room)
        return room.error();
    Statement insert(db, "INSERT INTO goals(tenant,owner,id,state,revision,kind,title,source_event,"
                         "created_at,due_at,expires_at) VALUES(?1,?2,?3,0,1,?4,?5,?6,?7,?8,?9)");
    if (!insert.valid() || !bind_key(insert, key) ||
        sqlite3_bind_int(insert.get(), 4, static_cast<int>(definition.kind)) != SQLITE_OK ||
        !bind_text(insert, 5, definition.title) ||
        !bind_text(insert, 6, definition.source_event.to_string()) ||
        !bind_time(insert, 7, definition.created_at) || !bind_time(insert, 8, definition.due_at) ||
        !bind_time(insert, 9, definition.expires_at) || sqlite3_step(insert.get()) != SQLITE_DONE ||
        sqlite3_changes(db) != 1)
        return goal_error(ErrorCode::Internal, "goal creation failed");
    return GoalCreationReceipt{{key, GoalState::Pending, 1, std::move(definition), {}}, false};
}

namespace {

Result<GoalCreationReceipt> create_goal(sqlite3 *db, const SqliteGoalStoreOptions &options,
                                        const GoalKey &key, GoalDefinition definition) {
    Transaction transaction(db);
    if (!transaction.valid())
        return goal_error(ErrorCode::Unavailable, "goal creation transaction unavailable");
    auto receipt = create_goal_row(db, options, key, std::move(definition));
    if (!receipt || receipt.value().idempotent_replay)
        return receipt;
    if (auto committed = transaction.commit(); !committed)
        return committed.error();
    return receipt;
}

Result<std::vector<GoalCreationReceipt>>
create_goal_batch(sqlite3 *db, const SqliteGoalStoreOptions &options,
                  std::vector<GoalCreationRequest> requests) {
    Transaction transaction(db);
    if (!transaction.valid())
        return goal_error(ErrorCode::Unavailable, "goal creation transaction unavailable");
    std::vector<GoalCreationReceipt> receipts;
    receipts.reserve(requests.size());
    for (auto &request : requests) {
        auto receipt = create_goal_row(db, options, request.key, std::move(request.definition));
        if (!receipt)
            return receipt.error();
        receipts.push_back(std::move(receipt).value());
    }
    if (auto committed = transaction.commit(); !committed)
        return committed.error();
    return receipts;
}

Result<GoalRecord> settle_goal(sqlite3 *db, const GoalKey &key, std::uint64_t expected,
                               const GoalResolution &resolution) {
    Transaction transaction(db);
    if (!transaction.valid())
        return goal_error(ErrorCode::Unavailable, "goal resolution transaction unavailable");
    auto prior = read_goal(db, key);
    if (!prior)
        return prior.error();
    if (!prior.value())
        return goal_error(ErrorCode::NotFound, "goal is unavailable for resolution");
    auto record = std::move(*prior.value());
    if (record.revision == expected + 1 && record.resolution == resolution)
        return record;
    if (record.state != GoalState::Pending || record.revision != expected || !record.definition)
        return goal_error(ErrorCode::InvalidState, "goal state or revision changed");
    if (!resolution_matches_definition(resolution, *record.definition))
        return goal_error(ErrorCode::InvalidArgument,
                          "goal resolution time conflicts with its definition");
    Statement update(
        db, "UPDATE goals SET state=?4, revision=revision+1, resolution_event=?5,resolved_at=?6"
            " WHERE tenant=?1 AND owner=?2 AND id=?3 AND state=0 AND revision=?7");
    if (!update.valid() || !bind_key(update, key) ||
        sqlite3_bind_int(update.get(), 4, static_cast<int>(resolution.state)) != SQLITE_OK ||
        !bind_text(update, 5, resolution.evidence.to_string()) ||
        !bind_time(update, 6, resolution.at) ||
        sqlite3_bind_int64(update.get(), 7, static_cast<std::int64_t>(expected)) != SQLITE_OK ||
        sqlite3_step(update.get()) != SQLITE_DONE || sqlite3_changes(db) != 1)
        return goal_error(ErrorCode::Internal, "goal resolution failed");
    if (auto committed = transaction.commit(); !committed)
        return committed.error();
    ++record.revision;
    record.state = resolution.state;
    record.resolution = resolution;
    return record;
}

Result<std::vector<GoalRecord>> decode_rows(Statement &rows, const GoalOwner &owner) {
    std::vector<GoalRecord> records;
    int step = SQLITE_OK;
    while ((step = sqlite3_step(rows.get())) == SQLITE_ROW) {
        auto record = decode_record(rows, owner);
        if (!record)
            return record.error();
        records.push_back(std::move(record).value());
    }
    if (step != SQLITE_DONE)
        return goal_error(ErrorCode::Internal, "goal query failed");
    return records;
}

bool valid_due_query(const GoalDueQuery &query) {
    return valid_owner(query.owner) && valid_time(query.cutoff) && query.limit > 0 &&
           query.limit <= 128 && (!query.kind || *query.kind <= GoalKind::Commitment) &&
           (!query.after || (valid_time(query.after->due_at) &&
                             query.after->due_at <= query.cutoff && !query.after->goal.is_nil()));
}

Result<GoalDuePage> read_due(sqlite3 *db, const GoalDueQuery &query, bool for_dispatch = false) {
    auto sql = std::string("SELECT ") + kColumns +
               " FROM goals WHERE tenant=?1 AND owner=?2 AND state=0 AND due_at<=?3"
               " AND (expires_at IS NULL OR expires_at>?3) AND (due_at,id)>(?4,?5)";
    if (query.kind)
        sql += " AND kind=?7";
    if (for_dispatch)
        sql += " AND NOT EXISTS (SELECT 1 FROM goal_dispatches d WHERE d.tenant=goals.tenant"
               " AND d.owner=goals.owner AND d.goal_id=goals.id"
               " AND (d.task IS NOT NULL OR d.revision<>goals.revision))";
    sql += " ORDER BY due_at,id LIMIT ?6";
    Statement rows(db, sql.c_str());
    if (!rows.valid() || !bind_owner(rows, query.owner) || !bind_time(rows, 3, query.cutoff) ||
        !bind_time(rows, 4, query.after ? query.after->due_at : GoalTime{}) ||
        !bind_text(rows, 5, query.after ? query.after->goal.to_string() : std::string{}) ||
        sqlite3_bind_int64(rows.get(), 6, static_cast<std::int64_t>(query.limit + 1)) !=
            SQLITE_OK ||
        (query.kind && sqlite3_bind_int(rows.get(), 7, static_cast<int>(*query.kind)) != SQLITE_OK))
        return goal_error(ErrorCode::Internal, "due query preparation failed");
    auto records = decode_rows(rows, query.owner);
    if (!records)
        return records.error();
    GoalDuePage page{std::move(records).value(), {}};
    if (std::ranges::any_of(page.records, [](const GoalRecord &record) {
            return record.state != GoalState::Pending || !record.definition ||
                   !record.definition->due_at;
        }))
        return corrupt_row();
    if (page.records.size() > query.limit) {
        page.records.pop_back();
        const auto &last = page.records.back();
        page.next = GoalDueCursor{*last.definition->due_at, last.key.id};
    }
    return page;
}

Result<GoalListPage> list_goals(sqlite3 *db, const GoalListQuery &query) {
    auto sql =
        std::string("SELECT ") + kColumns + " FROM goals WHERE tenant=?1 AND owner=?2 AND id>?3";
    if (query.state)
        sql += " AND state=?5";
    if (query.kind)
        sql += " AND kind=?6";
    sql += " ORDER BY id LIMIT ?4";
    Statement rows(db, sql.c_str());
    if (!rows.valid() || !bind_owner(rows, query.owner) ||
        !bind_text(rows, 3, query.after ? query.after->to_string() : std::string{}) ||
        sqlite3_bind_int64(rows.get(), 4, static_cast<std::int64_t>(query.limit + 1)) !=
            SQLITE_OK ||
        (query.kind &&
         sqlite3_bind_int(rows.get(), 6, static_cast<int>(*query.kind)) != SQLITE_OK) ||
        (query.state &&
         sqlite3_bind_int(rows.get(), 5, static_cast<int>(*query.state)) != SQLITE_OK))
        return goal_error(ErrorCode::Internal, "goal list preparation failed");
    auto records = decode_rows(rows, query.owner);
    if (!records)
        return records.error();
    GoalListPage page{std::move(records).value(), {}};
    if (page.records.size() > query.limit) {
        page.records.pop_back();
        page.next = page.records.back().key.id;
    }
    return page;
}

Result<void> erase_goal(sqlite3 *db, std::size_t capacity, const GoalKey &key) {
    Transaction transaction(db);
    if (!transaction.valid())
        return goal_error(ErrorCode::Unavailable, "goal erasure transaction unavailable");
    Statement erase(db, "UPDATE goals SET state=4,revision=revision+1,kind=NULL,title=NULL,"
                        " source_event=NULL,created_at=NULL,due_at=NULL,expires_at=NULL,"
                        " resolution_event=NULL,resolved_at=NULL WHERE tenant=?1 AND owner=?2 AND "
                        "id=?3 AND state<>4");
    if (!erase.valid() || !bind_key(erase, key) || sqlite3_step(erase.get()) != SQLITE_DONE)
        return goal_error(ErrorCode::Internal, "goal erasure failed");
    if (sqlite3_changes(db) != 1) {
        auto prior = read_goal(db, key);
        if (!prior)
            return prior.error();
        if (prior.value()) {
            if (prior.value()->state != GoalState::Erased)
                return goal_error(ErrorCode::Internal, "goal erasure did not apply");
        } else {
            if (auto room = require_goal_capacity(db, "SELECT count(*) FROM goals", capacity);
                !room)
                return room.error();
            Statement fence(
                db, "INSERT INTO goals(tenant,owner,id,state,revision) VALUES(?1,?2,?3,4,1)");
            if (!fence.valid() || !bind_key(fence, key) ||
                sqlite3_step(fence.get()) != SQLITE_DONE || sqlite3_changes(db) != 1)
                return goal_error(ErrorCode::Internal, "goal erasure barrier failed");
        }
    }
    for (const char *sql :
         {"DELETE FROM goal_corrections WHERE tenant=?1 AND owner=?2 AND goal_id=?3",
          "DELETE FROM goal_reminders WHERE tenant=?1 AND owner=?2 AND goal_id=?3",
          "DELETE FROM goal_dispatches WHERE tenant=?1 AND owner=?2 AND goal_id=?3"}) {
        Statement cleanup(db, sql);
        if (!cleanup.valid() || !bind_key(cleanup, key) ||
            sqlite3_step(cleanup.get()) != SQLITE_DONE)
            return goal_error(ErrorCode::Internal, "goal history erasure failed");
    }
    Statement remaining(
        db, "SELECT 1 FROM goal_corrections WHERE tenant=?1 AND owner=?2 AND goal_id=?3"
            " UNION ALL SELECT 1 FROM goal_reminders WHERE tenant=?1 AND owner=?2 AND "
            "goal_id=?3 UNION ALL SELECT 1 FROM goal_dispatches WHERE tenant=?1 AND owner=?2 AND "
            "goal_id=?3 LIMIT 1");
    if (!remaining.valid() || !bind_key(remaining, key) ||
        sqlite3_step(remaining.get()) != SQLITE_DONE)
        return goal_error(ErrorCode::Internal, "goal history erasure did not complete");
    return transaction.commit();
}

Result<std::vector<GoalDefinitionVersion>> read_corrections(sqlite3 *db, const GoalKey &key) {
    Statement rows(db, "SELECT revision,kind,title,source_event,created_at,due_at,expires_at"
                       " FROM goal_corrections WHERE tenant=?1 AND owner=?2 AND goal_id=?3"
                       " ORDER BY revision LIMIT 129");
    if (!rows.valid() || !bind_key(rows, key))
        return goal_error(ErrorCode::Internal, "goal correction history preparation failed");
    std::vector<GoalDefinitionVersion> entries;
    int step = SQLITE_OK;
    while ((step = sqlite3_step(rows.get())) == SQLITE_ROW) {
        auto definition = decode_definition(rows, 1);
        const auto revision = sqlite3_column_int64(rows.get(), 0);
        if (!definition || revision <= 0 || entries.size() >= 128)
            return corrupt_row();
        entries.push_back({static_cast<std::uint64_t>(revision), std::move(definition).value()});
    }
    if (step != SQLITE_DONE)
        return goal_error(ErrorCode::Internal, "goal correction history read failed");
    return entries;
}

Result<GoalRecord> correct_goal(sqlite3 *db, const GoalKey &key, std::uint64_t expected,
                                GoalDefinition replacement, std::size_t capacity) {
    Transaction transaction(db);
    if (!transaction.valid())
        return goal_error(ErrorCode::Unavailable, "goal correction transaction unavailable");
    auto current = read_goal(db, key);
    if (!current)
        return current.error();
    if (!current.value() || current.value()->state != GoalState::Pending)
        return goal_error(ErrorCode::InvalidState, "goal is unavailable for correction");
    auto record = std::move(*current.value());
    const auto &original = *record.definition;
    if ((record.revision == expected || record.revision == expected + 1) && original == replacement)
        return record;
    if (record.revision != expected || original.kind != replacement.kind ||
        original.created_at != replacement.created_at ||
        original.source_event == replacement.source_event)
        return goal_error(ErrorCode::InvalidState,
                          "goal version, identity or correction source changed");
    if (record.revision > capacity)
        return goal_error(ErrorCode::ResourceExhausted, "goal correction quota reached");
    Statement archive(
        db,
        "INSERT INTO goal_corrections(tenant,owner,goal_id,revision,kind,title,source_event,"
        " created_at,due_at,expires_at) SELECT tenant,owner,id,revision,kind,title,source_event,"
        " created_at,due_at,expires_at FROM goals WHERE tenant=?1 AND owner=?2 AND id=?3");
    if (!archive.valid() || !bind_key(archive, key) || sqlite3_step(archive.get()) != SQLITE_DONE ||
        sqlite3_changes(db) != 1)
        return goal_error(ErrorCode::Internal, "goal correction history write failed");
    Statement update(
        db, "UPDATE goals SET revision=revision+1,title=?4,source_event=?5,due_at=?6,expires_at=?7"
            " WHERE tenant=?1 AND owner=?2 AND id=?3 AND state=0 AND revision=?8"
            " AND NOT EXISTS(SELECT 1 FROM goal_corrections WHERE tenant=?1 AND owner=?2"
            " AND goal_id=?3 AND source_event=?5)");
    if (!update.valid() || !bind_key(update, key) || !bind_text(update, 4, replacement.title) ||
        !bind_text(update, 5, replacement.source_event.to_string()) ||
        !bind_time(update, 6, replacement.due_at) ||
        !bind_time(update, 7, replacement.expires_at) ||
        sqlite3_bind_int64(update.get(), 8, static_cast<std::int64_t>(expected)) != SQLITE_OK ||
        sqlite3_step(update.get()) != SQLITE_DONE)
        return goal_error(ErrorCode::Internal, "goal correction failed");
    if (sqlite3_changes(db) != 1)
        return goal_error(ErrorCode::InvalidState, "goal correction source was already used");
    if (auto committed = transaction.commit(); !committed)
        return committed.error();
    ++record.revision;
    record.definition = std::move(replacement);
    return record;
}

Result<GoalReminderReceipt> store_reminder(sqlite3 *db, const GoalKey &key, std::uint64_t expected,
                                           const GoalReminder &reminder, std::size_t capacity) {
    Transaction transaction(db);
    if (!transaction.valid())
        return goal_error(ErrorCode::Unavailable, "goal reminder transaction unavailable");
    const auto evidence = reminder.evidence.to_string();
    Statement prior(db,
                    "SELECT revision,delivered_at FROM goal_reminders WHERE tenant=?1 AND owner=?2"
                    " AND goal_id=?3 AND evidence=?4");
    if (!prior.valid() || !bind_key(prior, key) || !bind_text(prior, 4, evidence))
        return goal_error(ErrorCode::Internal, "goal reminder receipt preparation failed");
    const auto step = sqlite3_step(prior.get());
    if (step == SQLITE_ROW) {
        if (sqlite3_column_int64(prior.get(), 0) == static_cast<std::int64_t>(expected) &&
            column_time(prior, 1) == reminder.delivered_at)
            return GoalReminderReceipt{expected, reminder, true};
        return goal_error(ErrorCode::InvalidState, "goal reminder evidence already recorded");
    }
    if (step != SQLITE_DONE)
        return goal_error(ErrorCode::Internal, "goal reminder receipt read failed");
    auto record = read_goal(db, key);
    if (!record)
        return record.error();
    if (!record.value() || record.value()->state != GoalState::Pending ||
        record.value()->revision != expected)
        return goal_error(ErrorCode::InvalidState, "goal is unavailable for reminders");
    const auto &definition = *record.value()->definition;
    if (reminder.delivered_at < definition.created_at ||
        (definition.expires_at && reminder.delivered_at >= *definition.expires_at))
        return goal_error(ErrorCode::InvalidArgument, "goal reminder time is outside its lifetime");
    if (record.value()->reminder_count >= capacity)
        return goal_error(ErrorCode::ResourceExhausted, "goal reminder quota reached");
    Statement insert(
        db, "INSERT INTO goal_reminders(tenant,owner,goal_id,evidence,revision,delivered_at)"
            " VALUES(?1,?2,?3,?4,?5,?6)");
    if (!insert.valid() || !bind_key(insert, key) || !bind_text(insert, 4, evidence) ||
        sqlite3_bind_int64(insert.get(), 5, static_cast<std::int64_t>(expected)) != SQLITE_OK ||
        !bind_time(insert, 6, reminder.delivered_at) || sqlite3_step(insert.get()) != SQLITE_DONE ||
        sqlite3_changes(db) != 1)
        return goal_error(ErrorCode::Internal, "goal reminder write failed");
    if (auto committed = transaction.commit(); !committed)
        return committed.error();
    return GoalReminderReceipt{expected, reminder, false};
}

Result<GoalDueNotificationReceipt>
store_due_notification(sqlite3 *db, const GoalKey &key, std::uint64_t expected_revision,
                       GoalTime due_at, EventId evidence, GoalTime notified_at) {
    Transaction transaction(db);
    if (!transaction.valid())
        return goal_error(ErrorCode::Unavailable, "goal due notification transaction unavailable");
    if (evidence.is_nil() || !valid_time(due_at) || !valid_time(notified_at) ||
        notified_at < due_at)
        return goal_error(ErrorCode::InvalidArgument, "invalid goal due notification");

    Statement prior(
        db, "SELECT revision,evidence,notified_at FROM goal_due_notifications"
            " WHERE tenant=?1 AND owner=?2 AND goal_id=?3 AND due_at=?4");
    if (!prior.valid() || !bind_key(prior, key) || !bind_time(prior, 4, due_at))
        return goal_error(ErrorCode::Internal, "goal due notification read preparation failed");
    const auto step = sqlite3_step(prior.get());
    if (step == SQLITE_ROW) {
        const auto stored_evidence = EventId::parse(column_text(prior, 1));
        const auto stored_notified_at = column_time(prior, 2);
        if (!stored_evidence || !stored_notified_at)
            return goal_error(ErrorCode::Internal, "goal due notification row is corrupt");
        return GoalDueNotificationReceipt{
            GoalDueNotification{due_at, *stored_evidence, *stored_notified_at,
                                static_cast<std::uint64_t>(sqlite3_column_int64(prior.get(), 0))},
            true};
    }
    if (step != SQLITE_DONE)
        return goal_error(ErrorCode::Internal, "goal due notification read failed");

    auto record = read_goal(db, key);
    if (!record)
        return record.error();
    if (!record.value() || record.value()->state != GoalState::Pending ||
        record.value()->revision != expected_revision || !record.value()->definition ||
        record.value()->definition->kind != GoalKind::Commitment)
        return goal_error(ErrorCode::InvalidState, "goal is unavailable for due notification");
    const auto &definition = *record.value()->definition;
    if (!definition.due_at || *definition.due_at != due_at)
        return goal_error(ErrorCode::InvalidState, "commitment due time changed");
    if (definition.expires_at && notified_at >= *definition.expires_at)
        return goal_error(ErrorCode::InvalidArgument,
                          "commitment notification is outside its lifetime");

    Statement insert(db, "INSERT INTO goal_due_notifications"
                         "(tenant,owner,goal_id,due_at,revision,evidence,notified_at)"
                         " VALUES(?1,?2,?3,?4,?5,?6,?7)");
    if (!insert.valid() || !bind_key(insert, key) || !bind_time(insert, 4, due_at) ||
        !bind_revision(insert, 5, expected_revision) ||
        !bind_text(insert, 6, evidence.to_string()) || !bind_time(insert, 7, notified_at) ||
        sqlite3_step(insert.get()) != SQLITE_DONE)
        return goal_error(ErrorCode::Internal, "goal due notification write failed");
    if (auto committed = transaction.commit(); !committed)
        return committed.error();
    return GoalDueNotificationReceipt{
        GoalDueNotification{due_at, evidence, notified_at, expected_revision}, false};
}

} // namespace

std::optional<GoalTime> storage::first_plan_occurrence(const RecurringPlanDefinition &plan) {
    if (!valid_title(plan.title) || plan.source_event.is_nil() || !valid_time(plan.first_at))
        return std::nullopt;
    if (plan.calendar) {
        if (plan.interval != std::chrono::milliseconds{0})
            return std::nullopt;
        auto next = next_goal_calendar_occurrence(*plan.calendar, plan.first_at);
        return next ? next.value() : std::nullopt;
    }
    if (plan.interval < std::chrono::seconds{1} || plan.interval > std::chrono::days{365} ||
        plan.first_at.time_since_epoch().count() > kMaxSqlInteger - plan.interval.count())
        return std::nullopt;
    return plan.first_at;
}

namespace {
bool bind_plan(Statement &statement, const RecurringPlanDefinition &definition,
               std::optional<GoalTime> next) {
    return bind_text(statement, 4, definition.title) &&
           bind_text(statement, 5, definition.source_event.to_string()) &&
           bind_time(statement, 6, definition.first_at) &&
           sqlite3_bind_int64(statement.get(), 7, definition.interval.count()) == SQLITE_OK &&
           bind_time(statement, 8, next) &&
           (definition.calendar
                ? bind_text(statement, 9, storage::encode_goal_calendar(*definition.calendar))
                : sqlite3_bind_null(statement.get(), 9) == SQLITE_OK);
}

} // namespace

Result<void> storage::validate_plan_creation(const GoalKey &key,
                                             const RecurringPlanDefinition &definition) {
    if (!valid_key(key) || !first_plan_occurrence(definition))
        return goal_error(ErrorCode::InvalidArgument, "invalid recurring plan definition");
    if (matches_content_marker(definition.title, default_forbidden_content_markers()))
        return goal_error(ErrorCode::SafetyRejected, "recurring plan title is not retainable");
    return {};
}

Result<RecurringPlanCreationReceipt> storage::create_plan_row(sqlite3 *db,
                                                              const SqliteGoalStoreOptions &options,
                                                              const GoalKey &key,
                                                              RecurringPlanDefinition definition) {
    auto prior = read_goal_plan(db, key);
    if (!prior)
        return prior.error();
    if (prior.value()) {
        const auto &plan = *prior.value();
        if (plan.state == RecurringPlanState::Active && plan.revision == 1 &&
            plan.definition == definition)
            return RecurringPlanCreationReceipt{std::move(*prior.value()), true};
        return goal_error(ErrorCode::InvalidState, "plan ID is already recorded or erased");
    }
    if (auto room =
            require_goal_capacity(db, "SELECT count(*) FROM recurring_plans", options.max_plans);
        !room)
        return room.error();
    if (auto room = require_goal_capacity(
            db, "SELECT count(*) FROM recurring_plans WHERE tenant=?1 AND owner=?2 AND state=0",
            options.max_active_plans_per_owner, &key.owner);
        !room)
        return room.error();
    const auto first = first_plan_occurrence(definition);
    if (!first)
        return goal_error(ErrorCode::InvalidArgument, "invalid first plan occurrence");
    Statement insert(
        db, "INSERT INTO recurring_plans(tenant,owner,id,state,revision,title,source_event,"
            "first_at,interval_ms,next_at,calendar) VALUES(?1,?2,?3,0,1,?4,?5,?6,?7,?8,?9)");
    if (!insert.valid() || !bind_key(insert, key) || !bind_plan(insert, definition, *first) ||
        sqlite3_step(insert.get()) != SQLITE_DONE || sqlite3_changes(db) != 1)
        return goal_error(ErrorCode::Internal, "plan creation failed");
    return RecurringPlanCreationReceipt{
        {key, RecurringPlanState::Active, 1, std::move(definition), first, {}}, false};
}

namespace {

Result<RecurringPlanCreationReceipt> create_plan_transaction(sqlite3 *db,
                                                             const SqliteGoalStoreOptions &options,
                                                             const GoalKey &key,
                                                             RecurringPlanDefinition definition) {
    Transaction transaction(db);
    if (!transaction.valid())
        return goal_error(ErrorCode::Unavailable, "plan creation transaction unavailable");
    auto receipt = storage::create_plan_row(db, options, key, std::move(definition));
    if (!receipt || receipt.value().idempotent_replay)
        return receipt;
    if (auto committed = transaction.commit(); !committed)
        return committed.error();
    return receipt;
}

Result<RecurringPlanRecord> replace_plan_row(sqlite3 *db, const GoalKey &key,
                                             std::uint64_t expected,
                                             RecurringPlanDefinition definition, bool title_only) {
    Transaction transaction(db);
    if (!transaction.valid())
        return goal_error(ErrorCode::Unavailable, "plan replacement transaction unavailable");
    auto prior = read_goal_plan(db, key);
    if (!prior)
        return prior.error();
    if (!prior.value())
        return goal_error(ErrorCode::NotFound, "plan is unavailable for replacement");
    auto plan = std::move(*prior.value());
    if (plan.state != RecurringPlanState::Active)
        return goal_error(ErrorCode::InvalidState, "plan is inactive");
    if ((plan.revision == expected || plan.revision == expected + 1) &&
        plan.definition == definition)
        return plan;
    if (plan.revision != expected || plan.definition->source_event == definition.source_event)
        return goal_error(ErrorCode::InvalidState, "plan version or source changed");
    const auto first = first_plan_occurrence(definition);
    if (!first)
        return goal_error(ErrorCode::InvalidArgument, "invalid first plan occurrence");
    // A title edit must not restart the series or turn a one-off move into a new cadence.
    if (title_only) {
        definition.first_at = plan.definition->first_at;
        definition.interval = plan.definition->interval;
        definition.calendar = plan.definition->calendar;
    } else {
        plan.next_at = first;
        plan.original_at.reset();
    }
    Statement update(db, "UPDATE recurring_plans SET revision=revision+1,title=?4,source_event=?5,"
                         " first_at=?6,interval_ms=?7,next_at=?8,calendar=?9,original_at=?11"
                         " WHERE tenant=?1 AND owner=?2 AND id=?3 AND revision=?10 AND state=0");
    if (!update.valid() || !bind_key(update, key) || !bind_plan(update, definition, plan.next_at) ||
        !bind_time(update, 11, plan.original_at) || !bind_revision(update, 10, expected) ||
        sqlite3_step(update.get()) != SQLITE_DONE || sqlite3_changes(db) != 1)
        return goal_error(ErrorCode::Internal, "plan replacement failed");
    if (auto committed = transaction.commit(); !committed)
        return committed.error();
    ++plan.revision;
    plan.definition = std::move(definition);
    return plan;
}

Result<RecurringPlanRecord> cancel_plan_row(sqlite3 *db, const GoalKey &key, std::uint64_t expected,
                                            const RecurringPlanCancellation &cancellation) {
    Transaction transaction(db);
    if (!transaction.valid())
        return goal_error(ErrorCode::Unavailable, "plan cancellation transaction unavailable");
    auto prior = read_goal_plan(db, key);
    if (!prior)
        return prior.error();
    if (!prior.value())
        return goal_error(ErrorCode::NotFound, "plan is unavailable for cancellation");
    auto plan = std::move(*prior.value());
    if (plan.state == RecurringPlanState::Cancelled && plan.revision == expected + 1 &&
        plan.cancellation == cancellation)
        return plan;
    if (plan.state != RecurringPlanState::Active || plan.revision != expected)
        return goal_error(ErrorCode::InvalidState, "plan state or version changed");
    Statement update(db, "UPDATE recurring_plans SET state=1,revision=revision+1,next_at=NULL,"
                         " cancellation_event=?4,cancelled_at=?5,original_at=NULL"
                         " WHERE tenant=?1 AND owner=?2 AND id=?3 AND revision=?6 AND state=0");
    if (!update.valid() || !bind_key(update, key) ||
        !bind_text(update, 4, cancellation.evidence.to_string()) ||
        !bind_time(update, 5, cancellation.at) || !bind_revision(update, 6, expected) ||
        sqlite3_step(update.get()) != SQLITE_DONE || sqlite3_changes(db) != 1)
        return goal_error(ErrorCode::Internal, "plan cancellation failed");
    if (auto committed = transaction.commit(); !committed)
        return committed.error();
    plan.state = RecurringPlanState::Cancelled;
    ++plan.revision;
    plan.next_at.reset();
    plan.original_at.reset();
    plan.cancellation = cancellation;
    return plan;
}

Result<void> erase_plan_row(sqlite3 *db, std::size_t capacity, const GoalKey &key) {
    Transaction transaction(db);
    if (!transaction.valid())
        return goal_error(ErrorCode::Unavailable, "plan erasure transaction unavailable");
    Statement wipe(db,
                   "UPDATE recurring_plans SET state=2,title=NULL,source_event=NULL,first_at=NULL,"
                   " interval_ms=NULL,next_at=NULL,original_at=NULL,cancellation_event=NULL,"
                   "cancelled_at=NULL,calendar=NULL"
                   " WHERE tenant=?1 AND owner=?2 AND id=?3 AND state<>2");
    if (!wipe.valid() || !bind_key(wipe, key) || sqlite3_step(wipe.get()) != SQLITE_DONE)
        return goal_error(ErrorCode::Internal, "plan erasure failed");
    if (sqlite3_changes(db) == 0) {
        auto prior = read_goal_plan(db, key);
        if (!prior)
            return prior.error();
        if (prior.value() && prior.value()->state != RecurringPlanState::Erased)
            return goal_error(ErrorCode::Internal, "plan erasure did not apply");
        if (!prior.value()) {
            if (auto room =
                    require_goal_capacity(db, "SELECT count(*) FROM recurring_plans", capacity);
                !room)
                return room.error();
            Statement fence(
                db,
                "INSERT INTO recurring_plans(tenant,owner,id,state,revision) VALUES(?1,?2,?3,2,1)");
            if (!fence.valid() || !bind_key(fence, key) ||
                sqlite3_step(fence.get()) != SQLITE_DONE || sqlite3_changes(db) != 1)
                return goal_error(ErrorCode::Internal, "plan erasure barrier failed");
        }
    }
    Statement receipts(
        db, "DELETE FROM recurring_occurrences WHERE tenant=?1 AND owner=?2 AND plan_id=?3");
    if (!receipts.valid() || !bind_key(receipts, key) ||
        sqlite3_step(receipts.get()) != SQLITE_DONE)
        return goal_error(ErrorCode::Internal, "plan occurrence erasure failed");
    Statement remaining(
        db,
        "SELECT 1 FROM recurring_occurrences WHERE tenant=?1 AND owner=?2 AND plan_id=?3 LIMIT 1");
    if (!remaining.valid() || !bind_key(remaining, key) ||
        sqlite3_step(remaining.get()) != SQLITE_DONE)
        return goal_error(ErrorCode::Internal, "plan occurrence erasure did not complete");
    return transaction.commit();
}
} // namespace

SqliteGoalStore::SqliteGoalStore(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}

SqliteGoalStore::~SqliteGoalStore() { (void)close(); }

Result<std::unique_ptr<SqliteGoalStore>> SqliteGoalStore::open(kairo::Executor &executor,
                                                               SqliteGoalStoreOptions options) {
    return open_impl(executor, std::move(options), {});
}

Result<std::unique_ptr<SqliteGoalStore>>
SqliteGoalStore::open_authorized(kairo::Executor &executor, SqliteGoalStoreOptions options,
                                 GoalStoreAuthorizer authorize) {
    if (!authorize)
        return goal_error(ErrorCode::InvalidArgument, "goal store authorizer is required");
    return open_impl(executor, std::move(options), std::move(authorize));
}

Result<std::unique_ptr<SqliteGoalStore>> SqliteGoalStore::open_impl(kairo::Executor &executor,
                                                                    SqliteGoalStoreOptions options,
                                                                    GoalStoreAuthorizer authorize) {
    if (options.path.empty() || options.max_goals == 0 || options.max_goals > 100'000 ||
        options.max_pending_per_owner == 0 || options.max_pending_per_owner > options.max_goals ||
        options.max_pending_requests == 0 || options.max_pending_requests > 256 ||
        options.operation_timeout.count() <= 0 ||
        options.operation_timeout > std::chrono::minutes{10} || options.max_plans == 0 ||
        options.max_plans > 100'000 || options.max_active_plans_per_owner == 0 ||
        options.max_active_plans_per_owner > options.max_plans || options.max_occurrences == 0 ||
        options.max_occurrences > 1'000'000 || options.max_corrections_per_goal == 0 ||
        options.max_corrections_per_goal > 128 || options.max_reminders_per_goal == 0 ||
        options.max_reminders_per_goal > 128 || options.max_commitment_receipts == 0 ||
        options.max_commitment_receipts > 1'000'000)
        return goal_error(ErrorCode::InvalidArgument, "invalid goal store options");
    storage::DbOpenOptions db;
    db.path = options.path;
    db.exclusive_owner = true;
    db.busy_timeout = std::min(options.operation_timeout, std::chrono::milliseconds{5000});
    const std::string schema =
        std::string("CREATE TABLE store_meta(key TEXT PRIMARY KEY,value TEXT NOT NULL);") +
        kGoalTable + kGoalIndexes + kRecurringSchema + kGoalHistorySchema + kDueNotificationSchema +
        kCalendarSchema + storage::kGoalDispatchSchema + storage::kRecurringDispatchSchema +
        storage::kGoalContinuationSchema + storage::kOccurrenceRecoverySchema +
        storage::kCommitmentReceiptSchema + storage::kOccurrenceContinuationSchema +
        storage::kDelegationSchema + kOriginalAtSchema;
    auto opened = storage::open_reference_store(
        db,
        {"goal-store",
         {1, 14},
         schema.c_str(),
         goal_error,
         [](sqlite3 *database, SchemaVersion previous) {
             if (previous.minor < 1) {
                 if (auto migrated = storage::exec_sql(database, kRecurringSchema); !migrated)
                     return migrated;
             }
             if (previous.minor < 2) {
                 const auto migration =
                     std::string("ALTER TABLE goals RENAME TO goals_before_revision;") +
                     kGoalTable +
                     "INSERT INTO goals SELECT * FROM goals_before_revision;"
                     "DROP TABLE goals_before_revision;" +
                     kGoalIndexes + kGoalHistorySchema;
                 if (auto migrated = storage::exec_sql(database, migration.c_str()); !migrated)
                     return migrated;
             }
             if (previous.minor < 3) {
                 if (auto migrated = storage::exec_sql(database, kCalendarSchema); !migrated)
                     return migrated;
             }
             if (previous.minor < 4) {
                 if (auto migrated = storage::exec_sql(database, storage::kGoalDispatchSchema);
                     !migrated)
                     return migrated;
             }
             if (previous.minor < 5) {
                 if (auto migrated = storage::exec_sql(database, storage::kRecurringDispatchSchema);
                     !migrated)
                     return migrated;
             }
             if (previous.minor < 6) {
                 if (auto migrated = storage::exec_sql(database, storage::kGoalContinuationSchema);
                     !migrated)
                     return migrated;
             }
             if (previous.minor < 7) {
                 if (auto migrated =
                         storage::exec_sql(database, storage::kOccurrenceRecoverySchema);
                     !migrated)
                     return migrated;
             }
             if (previous.minor < 8) {
                 if (auto migrated = storage::exec_sql(database, storage::kCommitmentReceiptSchema);
                     !migrated)
                     return migrated;
             }
             if (previous.minor < 9) {
                 if (auto migrated =
                         storage::exec_sql(database, storage::kOccurrenceContinuationSchema);
                     !migrated)
                     return migrated;
             }
             if (previous.minor < 12) {
                 if (auto migrated = storage::exec_sql(database, storage::kDelegationSchema); !migrated)
                     return migrated;
             }
             if (previous.minor < 13) {
                 if (auto migrated = storage::exec_sql(database, kDueNotificationSchema); !migrated)
                     return migrated;
             }
             if (previous.minor < 14) {
                 if (auto migrated = storage::exec_sql(database, kOriginalAtSchema); !migrated)
                     return migrated;
             }
             if (previous.minor >= 11)
                 return Result<void>{};
             return storage::exec_sql(database,
                                      "UPDATE recurring_occurrences SET recovery_closed=0"
                                      " WHERE dispatched_at IS NOT NULL AND recovery_closed=1;");
         }});
    if (!opened)
        return opened.error();
    if (auto secure = storage::exec_sql(opened.value().database.get(), "PRAGMA secure_delete=ON;");
        !secure)
        return secure.error();
    auto impl = std::make_unique<Impl>(executor, std::move(opened.value().database),
                                       std::move(options), std::move(authorize));
    if (impl->channel.closed())
        return goal_error(ErrorCode::Unavailable, "Executor rejected the goal store worker");
    return std::unique_ptr<SqliteGoalStore>(new SqliteGoalStore(std::move(impl)));
}

Result<GoalRecord> SqliteGoalStore::create(const GoalKey &key, GoalDefinition definition) {
    auto created = create_with_receipt(key, std::move(definition));
    if (!created)
        return created.error();
    return std::move(created).value().record;
}

Result<GoalCreationReceipt> SqliteGoalStore::create_with_receipt(const GoalKey &key,
                                                                 GoalDefinition definition) {
    if (auto valid = validate_creation(key, definition); !valid)
        return valid.error();
    return impl_->run<GoalCreationReceipt>(
        {key.owner, Resource::Goal, Operation::Create, key.id},
        [key, options = &impl_->options, definition = std::move(definition)](sqlite3 *db) mutable {
            return create_goal(db, *options, key, std::move(definition));
        });
}

Result<std::vector<GoalCreationReceipt>>
SqliteGoalStore::create_batch_with_receipts(std::vector<GoalCreationRequest> requests) {
    if (requests.empty() || requests.size() > kMaxGoalCreationBatch)
        return goal_error(ErrorCode::InvalidArgument, "invalid goal batch size");
    std::set<Id128> ids;
    std::vector<GoalStoreAccess> accesses;
    accesses.reserve(requests.size());
    const auto &owner = requests.front().key.owner;
    for (const auto &request : requests) {
        if (request.key.owner != owner || !ids.insert(request.key.id).second)
            return goal_error(ErrorCode::InvalidArgument, "goal batch ownership or keys disagree");
        if (auto valid = validate_creation(request.key, request.definition); !valid)
            return valid.error();
        accesses.push_back({owner, Resource::Goal, Operation::Create, request.key.id});
    }
    return impl_->run_for_accesses<std::vector<GoalCreationReceipt>>(
        std::move(accesses),
        [options = &impl_->options, requests = std::move(requests)](sqlite3 *db) mutable {
            return create_goal_batch(db, *options, std::move(requests));
        });
}

Result<std::optional<GoalRecord>> SqliteGoalStore::read(const GoalKey &key) const {
    if (!valid_key(key))
        return goal_error(ErrorCode::InvalidArgument, "invalid goal key");
    return impl_->run<std::optional<GoalRecord>>(
        {key.owner, Resource::Goal, Operation::Read, key.id},
        [key](sqlite3 *db) { return read_goal(db, key); });
}

Result<GoalRecord> SqliteGoalStore::settle(const GoalKey &key, std::uint64_t expected_revision,
                                           GoalResolution resolution) {
    if (!valid_key(key) || expected_revision == 0 || expected_revision >= kMaxSqlInteger ||
        !valid_resolution(resolution))
        return goal_error(ErrorCode::InvalidArgument, "invalid goal resolution");
    return impl_->run<GoalRecord>({key.owner, Resource::Goal, Operation::Settle, key.id},
                                  [key, expected_revision, resolution](sqlite3 *db) {
                                      return settle_goal(db, key, expected_revision, resolution);
                                  });
}

Result<GoalDuePage> SqliteGoalStore::due(const GoalDueQuery &query) const {
    if (!valid_due_query(query))
        return goal_error(ErrorCode::InvalidArgument, "invalid due goal query");
    return impl_->run<GoalDuePage>({query.owner, Resource::Goal, Operation::ReadDue, {}},
                                   [query](sqlite3 *db) { return read_due(db, query); });
}

Result<GoalDuePage> SqliteGoalStore::due_for_dispatch(const GoalDueQuery &query) const {
    if (!valid_due_query(query))
        return goal_error(ErrorCode::InvalidArgument, "invalid dispatch due query");
    return impl_->run<GoalDuePage>({query.owner, Resource::Goal, Operation::ReadDispatchDue, {}},
                                   [query](sqlite3 *db) { return read_due(db, query, true); });
}

Result<GoalListPage> SqliteGoalStore::list(const GoalListQuery &query) const {
    if (!valid_owner(query.owner) || query.limit == 0 || query.limit > 128 ||
        (query.after && query.after->is_nil()) ||
        (query.state && *query.state > GoalState::Erased) ||
        (query.kind && *query.kind > GoalKind::Commitment))
        return goal_error(ErrorCode::InvalidArgument, "invalid goal list query");
    return impl_->run<GoalListPage>({query.owner, Resource::Goal, Operation::List, {}},
                                    [query](sqlite3 *db) { return list_goals(db, query); });
}

Result<std::vector<GoalRecord>> SqliteGoalStore::recent_fulfillments(GoalOwner owner, GoalKind kind,
                                                                     std::size_t limit) const {
    if (!valid_owner(owner) || kind > GoalKind::Commitment || limit == 0 || limit > 128)
        return goal_error(ErrorCode::InvalidArgument, "invalid recent fulfillment query");
    return impl_->run<std::vector<GoalRecord>>(
        {owner, Resource::Goal, Operation::List, {}},
        [owner, kind, limit](sqlite3 *db) -> Result<std::vector<GoalRecord>> {
            const auto sql = std::string("SELECT ") + kColumns +
                             " FROM goals WHERE tenant=?1 AND owner=?2 AND state=1 AND kind=?3"
                             " ORDER BY resolved_at DESC,id LIMIT ?4";
            Statement rows(db, sql.c_str());
            if (!rows.valid() || !bind_owner(rows, owner) ||
                sqlite3_bind_int(rows.get(), 3, static_cast<int>(kind)) != SQLITE_OK ||
                sqlite3_bind_int64(rows.get(), 4, static_cast<std::int64_t>(limit)) != SQLITE_OK)
                return goal_error(ErrorCode::Internal,
                                  "recent fulfillment query preparation failed");
            return decode_rows(rows, owner);
        });
}

Result<void> SqliteGoalStore::erase(const GoalKey &key) {
    if (!valid_key(key))
        return goal_error(ErrorCode::InvalidArgument, "invalid goal erasure key");
    return impl_->run<void>({key.owner, Resource::Goal, Operation::Erase, key.id},
                            [key, capacity = impl_->options.max_goals](sqlite3 *db) {
                                return erase_goal(db, capacity, key);
                            });
}

Result<GoalRecord> SqliteGoalStore::correct(const GoalKey &key, std::uint64_t expected_revision,
                                            GoalDefinition definition) {
    if (!valid_key(key) || expected_revision == 0 || expected_revision >= kMaxSqlInteger ||
        !valid_definition(definition))
        return goal_error(ErrorCode::InvalidArgument, "invalid goal correction");
    if (matches_content_marker(definition.title, default_forbidden_content_markers()))
        return goal_error(ErrorCode::SafetyRejected, "goal title is not retainable");
    return impl_->run<GoalRecord>(
        {key.owner, Resource::Goal, Operation::Correct, key.id},
        [key, expected_revision, definition = std::move(definition),
         capacity = impl_->options.max_corrections_per_goal](sqlite3 *db) mutable {
            return correct_goal(db, key, expected_revision, std::move(definition), capacity);
        });
}

Result<std::vector<GoalDefinitionVersion>>
SqliteGoalStore::correction_history(const GoalKey &key) const {
    if (!valid_key(key))
        return goal_error(ErrorCode::InvalidArgument, "invalid goal key");
    return impl_->run<std::vector<GoalDefinitionVersion>>(
        {key.owner, Resource::Goal, Operation::ReadHistory, key.id},
        [key](sqlite3 *db) { return read_corrections(db, key); });
}

Result<GoalReminderReceipt> SqliteGoalStore::record_reminder(const GoalKey &key,
                                                             std::uint64_t expected_revision,
                                                             GoalReminder reminder) {
    if (!valid_key(key) || expected_revision == 0 || expected_revision >= kMaxSqlInteger ||
        reminder.evidence.is_nil() || !valid_time(reminder.delivered_at))
        return goal_error(ErrorCode::InvalidArgument, "invalid goal reminder");
    return impl_->run<GoalReminderReceipt>(
        {key.owner, Resource::Goal, Operation::RecordReminder, key.id},
        [key, expected_revision, reminder,
         capacity = impl_->options.max_reminders_per_goal](sqlite3 *db) {
            return store_reminder(db, key, expected_revision, reminder, capacity);
        });
}

Result<GoalDueNotificationReceipt> SqliteGoalStore::record_due_notification(
    const GoalKey &key, std::uint64_t expected_revision, GoalTime due_at, EventId evidence,
    GoalTime notified_at) {
    if (!valid_key(key) || expected_revision == 0 || expected_revision >= kMaxSqlInteger ||
        evidence.is_nil() || !valid_time(due_at) || !valid_time(notified_at) ||
        notified_at < due_at)
        return goal_error(ErrorCode::InvalidArgument, "invalid goal due notification");
    return impl_->run<GoalDueNotificationReceipt>(
        {key.owner, Resource::Goal, Operation::RecordDueNotification, key.id},
        [key, expected_revision, due_at, evidence, notified_at](sqlite3 *db) {
            return store_due_notification(db, key, expected_revision, due_at, evidence, notified_at);
        });
}

Result<RecurringPlanRecord> SqliteGoalStore::create_plan(const GoalKey &key,
                                                         RecurringPlanDefinition definition) {
    auto created = create_plan_with_receipt(key, std::move(definition));
    if (!created)
        return created.error();
    return std::move(created).value().record;
}

Result<RecurringPlanCreationReceipt>
SqliteGoalStore::create_plan_with_receipt(const GoalKey &key, RecurringPlanDefinition definition) {
    if (auto valid = storage::validate_plan_creation(key, definition); !valid)
        return valid.error();
    return impl_->run<RecurringPlanCreationReceipt>(
        {key.owner, Resource::RecurringPlan, Operation::Create, key.id},
        [key, options = &impl_->options, definition = std::move(definition)](sqlite3 *db) mutable {
            return create_plan_transaction(db, *options, key, std::move(definition));
        });
}

Result<RecurringPlanRecord> SqliteGoalStore::replace_plan(const GoalKey &key,
                                                          std::uint64_t expected_revision,
                                                          RecurringPlanDefinition definition,
                                                          bool title_only) {
    if (!valid_key(key) || expected_revision == 0 || expected_revision >= kMaxSqlInteger - 1 ||
        !first_plan_occurrence(definition))
        return goal_error(ErrorCode::InvalidArgument, "invalid recurring plan replacement");
    if (matches_content_marker(definition.title, default_forbidden_content_markers()))
        return goal_error(ErrorCode::SafetyRejected, "recurring plan title is not retainable");
    return impl_->run<RecurringPlanRecord>(
        {key.owner, Resource::RecurringPlan, Operation::Replace, key.id},
        [key, expected_revision, definition = std::move(definition),
         title_only](sqlite3 *db) mutable {
            return replace_plan_row(db, key, expected_revision, std::move(definition), title_only);
        });
}

Result<RecurringPlanRecord> SqliteGoalStore::cancel_plan(const GoalKey &key,
                                                         std::uint64_t expected_revision,
                                                         RecurringPlanCancellation cancellation) {
    if (!valid_key(key) || expected_revision == 0 || expected_revision >= kMaxSqlInteger ||
        cancellation.evidence.is_nil() || !valid_time(cancellation.at))
        return goal_error(ErrorCode::InvalidArgument, "invalid recurring plan cancellation");
    return impl_->run<RecurringPlanRecord>(
        {key.owner, Resource::RecurringPlan, Operation::Cancel, key.id},
        [key, expected_revision, cancellation](sqlite3 *db) {
            return cancel_plan_row(db, key, expected_revision, cancellation);
        });
}

Result<void> SqliteGoalStore::erase_plan(const GoalKey &key) {
    if (!valid_key(key))
        return goal_error(ErrorCode::InvalidArgument, "invalid recurring plan erasure key");
    return impl_->run<void>({key.owner, Resource::RecurringPlan, Operation::Erase, key.id},
                            [key, capacity = impl_->options.max_plans](sqlite3 *db) {
                                return erase_plan_row(db, capacity, key);
                            });
}

Result<void> SqliteGoalStore::close() noexcept { return impl_->channel.close(); }

} // namespace mira
