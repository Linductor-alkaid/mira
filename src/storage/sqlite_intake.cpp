#include "memory_capacity_vfs.hpp"
#include "sqlite_store_open.hpp"
#include <mira/digest.hpp>
#include <mira/sqlite_intake.hpp>

#include <algorithm>
#include <limits>
#include <map>
#include <mutex>
#include <utility>

namespace mira {
namespace {
using namespace storage;
constexpr auto schema = R"sql(
CREATE TABLE store_meta(key TEXT PRIMARY KEY, value TEXT NOT NULL);
CREATE TABLE intake(
    sequence INTEGER PRIMARY KEY,
    identity TEXT NOT NULL UNIQUE,
    scope TEXT NOT NULL,
    destination TEXT NOT NULL,
    original TEXT NOT NULL,
    acceptance TEXT NOT NULL UNIQUE,
    checksum TEXT NOT NULL,
    work TEXT NOT NULL UNIQUE,
    phase TEXT NOT NULL,
    operation TEXT NOT NULL,
    outbound TEXT NOT NULL,
    usage TEXT NOT NULL,
    prior TEXT NOT NULL DEFAULT '',
    relations TEXT NOT NULL DEFAULT '{}' CHECK(json_type(relations)='object'),
    sent_sequence INTEGER CHECK(sent_sequence > sequence),
    work_checksum TEXT NOT NULL
);
CREATE TABLE reply_experience(
    operation TEXT PRIMARY KEY NOT NULL,
    work TEXT NOT NULL UNIQUE REFERENCES intake(work),
    binding TEXT NOT NULL,
    recorded_ms INTEGER NOT NULL CHECK(typeof(recorded_ms)='integer' AND recorded_ms>0)
) WITHOUT ROWID;
CREATE UNIQUE INDEX intake_sent ON intake(sent_sequence) WHERE phase IN ('Remembering','Delivered');
CREATE INDEX intake_scope ON intake(scope, sequence);
CREATE INDEX intake_waiting ON intake(sequence) WHERE phase='Waiting';
)sql";
Error failure(ErrorCode code, std::string message) {
    return store_error(code, "mira.intake", 0, std::move(message));
}
bool bind_text(sqlite3_stmt *stmt, int index, const std::string &value) {
    return sqlite3_bind_text64(stmt, index, value.data(), value.size(), transient_copy(),
                               SQLITE_UTF8) == SQLITE_OK;
}
std::string column(sqlite3_stmt *stmt, int index) {
    const auto *value = sqlite3_column_text(stmt, index);
    if (!value)
        return {};
    return {reinterpret_cast<const char *>(value),
            static_cast<std::size_t>(sqlite3_column_bytes(stmt, index))};
}
std::string checksum(const std::string &key, const std::string &destination,
                     const std::string &original, const std::string &id, const std::string &work,
                     const std::string &scope, std::int64_t sequence) {
    // The fixed-width digests and order bind the newer-input predicate too.
    return digest_string(key + destination + scope + id + work + std::to_string(sequence) + ":" +
                         original)
        .to_string();
}
std::optional<Id128> checked_id(sqlite3_stmt *row, const std::string &key,
                                const std::string &destination, const std::string &original) {
    const auto id = column(row, 2);
    const auto parsed = Id128::parse(id);
    const auto scope = column(row, 12);
    const auto sequence = sqlite3_column_int64(row, 11);
    if (scope.size() != 64 || sequence < 1 || key.size() != 64 || destination.size() != 64 ||
        original.empty() || !parsed || parsed->is_nil() ||
        checksum(key, destination, original, id, column(row, 5), scope, sequence) != column(row, 3))
        return {};
    return parsed;
}
std::string work_digest(const std::string &work, const std::string &phase,
                        const std::string &operation, const std::string &outbound,
                        const std::string &usage, const std::string &prior = {},
                        const std::string &relations = "{}", std::int64_t recorded_ms = 0,
                        std::int64_t sent_sequence = 0) {
    return digest_string(work + phase + ":" + operation + ":" +
                         digest_string(outbound).to_string() + digest_string(prior).to_string() +
                         digest_string(relations).to_string() + usage + ":" +
                         std::to_string(recorded_ms) + ":" + std::to_string(sent_sequence))
        .to_string();
}
constexpr auto select_work =
    "SELECT destination,original,acceptance,checksum,identity,work,"
    "phase,operation,outbound,usage,work_checksum,sequence,scope,"
    "EXISTS(SELECT 1 FROM intake AS n WHERE n.scope=intake.scope "
    "AND n.sequence>intake.sequence AND "
    "json_extract(n.relations,'$.'||intake.work||'.effect') IS NOT 'release') "
    "AS held,prior,relations,"
    "(SELECT recorded_ms FROM reply_experience AS e WHERE e.operation=intake.operation "
    "AND e.work=intake.work AND e.binding=intake.usage),sent_sequence FROM intake ";
Result<IntakeWork> decode(sqlite3_stmt *row) {
    auto original = column(row, 1);
    auto acceptance = checked_id(row, column(row, 4), column(row, 0), original);
    auto work = Id128::parse(column(row, 5));
    const auto phase = column(row, 6);
    const bool confirmed = phase == "Remembering" || phase == "Delivered";
    const bool delivery = phase == "Sending" || confirmed || phase == "NotSent";
    const auto recorded_ms = sqlite3_column_int64(row, 16);
    const auto sent = sqlite3_column_int64(row, 17);
    const auto state = task_state_from_name(phase == "Waiting"   ? "Paused"
                                            : phase == "Sending" ? "Acting"
                                            : confirmed          ? "Completed"
                                            : phase == "NotSent" ? "Failed"
                                                                 : phase);
    const auto op = column(row, 7);
    auto outbound = column(row, 8);
    const auto operation = OperationId::parse(op);
    const bool unstarted =
        state == TaskState::Idle || state == TaskState::Paused || state == TaskState::Cancelled;
    if (!acceptance || !work || work->is_nil() || *work == *acceptance ||
        (unstarted && !column(row, 14).empty()) ||
        (column(row, 15) != "{}" && column(row, 14).empty()) || (confirmed && !sent) ||
        (sent && (!delivery || sent <= sqlite3_column_int64(row, 11))) ||
        ((phase == "Delivered") != (recorded_ms > 0)) ||
        (delivery && (column(row, 14).empty() || !digest_from_hex(column(row, 9)))) ||
        (!unstarted && !delivery && state != TaskState::Observing && state != TaskState::Acting &&
         state != TaskState::Reasoning && state != TaskState::Recovering &&
         state != TaskState::Completed && state != TaskState::Failed) ||
        (unstarted ? !op.empty() : (!operation || operation->is_nil())) ||
        unstarted != column(row, 9).empty() || delivery != !outbound.empty() ||
        work_digest(column(row, 5), phase, op, outbound, column(row, 9), column(row, 14),
                    column(row, 15), recorded_ms, sent) != column(row, 10))
        return failure(ErrorCode::DataLoss, "intake original or binding is damaged");
    return IntakeWork{sqlite3_column_int64(row, 11),
                      *acceptance,
                      *work,
                      std::move(original),
                      *state,
                      operation.value_or(OperationId{}),
                      column(row, 9),
                      column(row, 12),
                      sqlite3_column_int(row, 13) != 0,
                      column(row, 14),
                      phase == "Waiting",
                      delivery,
                      column(row, 15),
                      delivery ? std::move(outbound) : std::string{},
                      phase == "Remembering",
                      sent};
}
} // namespace

class SqliteIntake::Impl final {
  public:
    // Destruction order: writer, connection, then its capacity VFS.
    std::unique_ptr<MemoryCapacityVfs> budget;
    DatabaseHandle database;
    std::size_t capacity = 0;
    std::size_t pending = 0;
    bool uncertain = false;
    std::function<void()> wake;
    std::vector<OperationId> unresolved;
    // Per-open diagnostics only, bounded by pending work. Never used for discovery.
    std::map<std::int64_t, ErrorCode> memory_errors;
    OperationId active;
    std::int64_t last_sequence = 0;
    // Only the single work reader prepares an attempt. Availability is volatile:
    // a crash leaves the persisted preparation unresolved, never a fresh grant.
    std::string active_scope;
    std::mutex handoff;
    OperationId available;
    bool stopped = false;
    bool take(OperationId op) {
        std::lock_guard lock(handoff);
        if (stopped || op.is_nil() || available != op)
            return false;
        available = {};
        return true;
    }
    std::unique_ptr<StoreChannel> writer;

    Result<void> recover(const std::filesystem::path &path, Id128 agent, std::uint64_t bytes) {
        SqliteMemoryStoreOptions options;
        options.path = path;
        options.max_storage_bytes = bytes;
        auto vfs = MemoryCapacityVfs::create(options);
        if (!vfs)
            return vfs.error();
        budget = std::move(vfs.value());
        DbOpenOptions db;
        db.path = path;
        db.exclusive_owner = true;
        db.busy_timeout = std::chrono::milliseconds(0);
        db.vfs_name = budget->name();
        const auto kind = "mira.intake." + agent.to_string();
        auto reject_migration = [](sqlite3 *, SchemaVersion) -> Result<void> {
            return failure(ErrorCode::UnsupportedVersion,
                           "intake requires a new private directory");
        };
        auto opened =
            open_reference_store(db, {kind.c_str(), {11, 0}, schema, failure, reject_migration});
        if (!opened)
            return opened.error();
        database = std::move(opened.value().database);
        auto *connection = database.get();
        if (opened.value().diagnostics.journal_mode != "wal" ||
            !exec_sql(connection, "PRAGMA synchronous=FULL"))
            return failure(ErrorCode::Unavailable, "durable intake requires a writable WAL");
        {
            // Retained evidence is not a pending slot. Check both directions of
            // the experience binding, including after a reduced admission limit.
            sqlite3_int64 recorded = 0;
            const auto sql = std::string(select_work) + "ORDER BY sequence";
            Statement scan(connection, sql.c_str());
            if (!scan.valid())
                return failure(ErrorCode::DataLoss, "cannot recover pending intake");
            int step = SQLITE_OK;
            while ((step = sqlite3_step(scan.get())) == SQLITE_ROW) {
                auto item = decode(scan.get());
                if (!item)
                    return item.error();
                if (item.value().state == TaskState::Acting ||
                    item.value().state == TaskState::Reasoning ||
                    item.value().state == TaskState::Recovering)
                    unresolved.push_back(item.value().operation);
                last_sequence =
                    std::max({last_sequence, item.value().sequence, item.value().sent_sequence});
                const auto state = item.value().state;
                if (state == TaskState::Completed && !item.value().reply_pending)
                    recorded += item.value().delivery;
                else if (state != TaskState::Cancelled && state != TaskState::Failed &&
                         state != TaskState::Observing) // abandoned read-only snapshot
                    ++pending;
            }
            if (step != SQLITE_DONE)
                return failure(ErrorCode::DataLoss, "pending intake scan incomplete");
            Statement count(connection, "SELECT count(*) FROM reply_experience");
            if (!count.valid() || sqlite3_step(count.get()) != SQLITE_ROW ||
                sqlite3_column_int64(count.get(), 0) != recorded)
                return failure(ErrorCode::DataLoss, "unmatched reply experience");
        }
        return {};
    }

    Result<Id128> resolve(const std::string &key, const std::string &destination,
                          const std::string &scope, const std::optional<std::string> &original) {
        auto *db = database.get();
        if (uncertain || !sqlite3_get_autocommit(db))
            return failure(ErrorCode::ExecutionUncertain, "reopen to check the intake transaction");
        const auto sql = std::string(select_work) + "WHERE identity=?1";
        Statement read(db, sql.c_str());
        if (!read.valid() || !bind_text(read.get(), 1, key))
            return failure(ErrorCode::Unavailable, "cannot read intake");
        const int step = sqlite3_step(read.get());
        if (step == SQLITE_ROW) {
            auto stored_destination = column(read.get(), 0);
            auto stored = column(read.get(), 1);
            const auto parsed = checked_id(read.get(), key, stored_destination, stored);
            if (!parsed)
                return failure(ErrorCode::DataLoss, "intake original or binding is damaged");
            if (!original && destination != stored_destination)
                return failure(ErrorCode::NotFound, "input not found");
            if (destination != stored_destination || (original && *original != stored))
                return failure(ErrorCode::AlreadyExists, "input conflicts with its original");
            return *parsed;
        }
        if (step != SQLITE_DONE)
            return failure(ErrorCode::Unavailable, "cannot check intake");
        if (!original)
            return failure(ErrorCode::NotFound, "input not found");
        if (pending >= capacity || last_sequence == std::numeric_limits<std::int64_t>::max())
            return failure(ErrorCode::ResourceExhausted, "pending intake is full");

        const auto sequence = last_sequence + 1;
        const auto acceptance = Id128::generate();
        const auto id = acceptance.to_string();
        const auto work = Id128::generate().to_string();
        Transaction tx(db);
        if (!tx.valid())
            return failure(ErrorCode::Unavailable, "cannot begin intake");
        Statement insert(db, "INSERT INTO "
                             "intake(identity,destination,original,acceptance,checksum,work,phase,"
                             "operation,outbound,usage,work_checksum,scope,sequence) "
                             "VALUES(?1,?2,?3,?4,?5,?6,'Idle','','','',?7,?8,?9)");
        auto *stmt = insert.get();
        if (!stmt || !bind_text(stmt, 1, key) || !bind_text(stmt, 2, destination) ||
            !bind_text(stmt, 3, *original) || !bind_text(stmt, 4, id) ||
            !bind_text(stmt, 5, checksum(key, destination, *original, id, work, scope, sequence)) ||
            !bind_text(stmt, 6, work) ||
            !bind_text(stmt, 7, work_digest(work, "Idle", "", "", "")) ||
            !bind_text(stmt, 8, scope) || sqlite3_bind_int64(stmt, 9, sequence) != SQLITE_OK)
            return failure(ErrorCode::Unavailable, "cannot prepare intake original");
        // Linearize against the adapter, not its later network response. Never
        // hold this mutex across SQLite, authorization or any provider code.
        OperationId withheld;
        if (scope == active_scope) {
            std::lock_guard lock(handoff);
            withheld = std::exchange(available, OperationId{});
        }
        if (sqlite3_step(stmt) != SQLITE_DONE) {
            if (!withheld.is_nil()) {
                std::lock_guard lock(handoff);
                available = withheld;
            }
            return failure(budget->rejected() ? ErrorCode::ResourceExhausted
                                              : ErrorCode::Unavailable,
                           "cannot store intake original");
        }
        // A failed commit cannot justify a second write, even if rollback appears to work.
        uncertain = true;
        try {
            if (!tx.commit())
                return failure(ErrorCode::ExecutionUncertain, "intake commit needs reconciliation");
        } catch (...) {
            return failure(ErrorCode::ExecutionUncertain, "intake commit status unavailable");
        }
        ++pending;
        last_sequence = sequence;
        uncertain = false;
        wake(); // The caller may already have abandoned its receipt.
        return acceptance;
    }

    Result<bool> take_delivery(Id128 acceptance, OperationId op) {
        auto current = read(acceptance, 0);
        if (!current)
            return current.error();
        if (!current.value() || current.value()->operation != op || !current.value()->delivery ||
            current.value()->state != TaskState::Acting || current.value()->sent_sequence)
            return failure(ErrorCode::InvalidState, "missing delivery preparation");
        if (last_sequence == std::numeric_limits<std::int64_t>::max())
            return failure(ErrorCode::ResourceExhausted, "delivery sequence full");
        // The serial writer orders this take against intake commits. The short
        // handoff lock only decides whether close already withdrew the offer.
        if (!take(op))
            return false;
        const auto &row = *current.value();
        const auto sent = last_sequence + 1;
        const auto digest = work_digest(row.work.to_string(), "Sending", op.to_string(),
                                        row.outbound, row.usage, row.prior, row.relations, 0, sent);
        auto *db = database.get();
        budget->reset_rejection();
        Transaction tx(db);
        Statement update(db,
                         "UPDATE intake SET sent_sequence=?1,work_checksum=?2 WHERE sequence=?3");
        auto *stmt = update.get();
        if (!tx.valid() || !stmt || sqlite3_bind_int64(stmt, 1, sent) != SQLITE_OK ||
            !bind_text(stmt, 2, digest) || sqlite3_bind_int64(stmt, 3, row.sequence) != SQLITE_OK ||
            sqlite3_step(stmt) != SQLITE_DONE || sqlite3_changes(db) != 1)
            return failure(budget->rejected() ? ErrorCode::ResourceExhausted
                                              : ErrorCode::Unavailable,
                           "cannot record delivery order");
        uncertain = true;
        if (!tx.commit())
            return failure(ErrorCode::ExecutionUncertain, "reopen to check delivery order");
        uncertain = false;
        last_sequence = sent;
        return true;
    }

    Result<std::vector<ExternalMessage>> timeline(std::int64_t current, std::size_t count,
                                                  std::size_t bytes) {
        if (uncertain)
            return failure(ErrorCode::ExecutionUncertain, "reopen to check intake");
        Statement query(database.get(),
                        "SELECT sequence,acceptance,0,original FROM intake WHERE sequence<>?1 "
                        "UNION ALL SELECT sent_sequence,operation,1,outbound FROM intake "
                        "WHERE phase IN ('Remembering','Delivered') ORDER BY 1 DESC LIMIT ?2");
        auto *stmt = query.get();
        if (!stmt || sqlite3_bind_int64(stmt, 1, current) != SQLITE_OK ||
            sqlite3_bind_int64(stmt, 2, static_cast<sqlite3_int64>(count)) != SQLITE_OK)
            return failure(ErrorCode::Unavailable, "cannot prepare external timeline");
        std::vector<ExternalMessage> result;
        int step;
        while ((step = sqlite3_step(stmt)) == SQLITE_ROW) {
            const auto size = static_cast<std::size_t>(sqlite3_column_bytes(stmt, 3));
            if (size > bytes)
                return result;
            const auto id = Id128::parse(column(stmt, 1));
            if (!id)
                return failure(ErrorCode::DataLoss, "invalid external message identity");
            result.push_back({sqlite3_column_int64(stmt, 0), *id, sqlite3_column_int(stmt, 2) != 0,
                              column(stmt, 3)});
            bytes -= size;
        }
        if (step != SQLITE_DONE)
            return failure(ErrorCode::Unavailable, "cannot read external timeline");
        return result;
    }

    Result<std::vector<IntakeWork>> candidates(const IntakeWork &item) {
        if (uncertain)
            return failure(ErrorCode::ExecutionUncertain, "reopen to check intake");
        const auto sql =
            std::string(select_work) +
            "WHERE scope=?1 AND sequence<?2 AND destination=(SELECT destination FROM intake "
            "WHERE acceptance=?3) ORDER BY sequence DESC LIMIT 8";
        Statement query(database.get(), sql.c_str());
        auto *stmt = query.get();
        if (!stmt || !bind_text(stmt, 1, item.scope) ||
            sqlite3_bind_int64(stmt, 2, item.sequence) != SQLITE_OK ||
            !bind_text(stmt, 3, item.acceptance.to_string()))
            return failure(ErrorCode::Unavailable, "cannot prepare input comparison");
        std::vector<IntakeWork> result;
        int step;
        while ((step = sqlite3_step(stmt)) == SQLITE_ROW) {
            auto candidate = decode(stmt);
            if (!candidate)
                return candidate.error();
            result.push_back(std::move(candidate.value()));
        }
        if (step != SQLITE_DONE)
            return failure(ErrorCode::Unavailable, "cannot read input comparison");
        return result;
    }

    Result<std::optional<IntakeWork>> read(Id128 acceptance, std::int64_t after) {
        if (uncertain)
            return failure(ErrorCode::ExecutionUncertain, "reopen to check intake");
        // Keep the forward seek separate from the sparse waiting index. An OR
        // between these predicates scans all old work on every advance.
        std::string sql(select_work);
        if (acceptance.is_nil()) {
            sql += "WHERE sequence>?1 AND phase IN "
                   "('Idle','Paused','Reasoning','Recovering','Sending','Remembering') "
                   "UNION ALL ";
            sql += select_work;
            sql += "WHERE phase='Waiting' AND NOT held ORDER BY sequence LIMIT 1";
        } else {
            sql += "WHERE acceptance=?1";
        }
        Statement query(database.get(), sql.c_str());
        auto *stmt = query.get();
        if (!stmt || !(acceptance.is_nil() ? sqlite3_bind_int64(stmt, 1, after) == SQLITE_OK
                                           : bind_text(stmt, 1, acceptance.to_string())))
            return failure(ErrorCode::Unavailable, "cannot prepare work lookup");
        const int step = sqlite3_step(stmt);
        if (step == SQLITE_DONE)
            return std::optional<IntakeWork>{};
        if (step != SQLITE_ROW)
            return failure(ErrorCode::Unavailable, "cannot read work");
        auto item = decode(stmt);
        if (!item)
            return item.error();
        return std::optional<IntakeWork>{std::move(item.value())};
    }

    // Within the publishing transaction, apply only explicit cancellations of
    // older, never handed off originals. The writer does not interpret intent.
    Result<std::size_t> cancel_originals(const IntakeWork &row) {
        std::size_t cancelled = 0;
        auto *db = database.get();
        Statement targets(
            db, "SELECT key FROM json_each(?1) WHERE json_extract(value,'$.effect')='cancel'");
        if (!targets.valid() || !bind_text(targets.get(), 1, row.relations))
            return failure(ErrorCode::Unavailable, "cannot read work cancellations");
        int step;
        while ((step = sqlite3_step(targets.get())) == SQLITE_ROW) {
            const auto work = column(targets.get(), 0);
            Statement cancel(
                db,
                "UPDATE intake SET phase='Cancelled',work_checksum=?1 "
                "WHERE work=?2 AND scope=?3 AND sequence<?4 AND destination="
                "(SELECT destination FROM intake WHERE work=?5) AND phase IN "
                "('Idle','Paused','Waiting') "
                "AND operation='' AND usage='' AND outbound='' AND prior='' AND relations='{}'");
            auto *stmt = cancel.get();
            if (!stmt || !bind_text(stmt, 1, work_digest(work, "Cancelled", {}, {}, {})) ||
                !bind_text(stmt, 2, work) || !bind_text(stmt, 3, row.scope) ||
                sqlite3_bind_int64(stmt, 4, row.sequence) != SQLITE_OK ||
                !bind_text(stmt, 5, row.work.to_string()) || sqlite3_step(stmt) != SQLITE_DONE ||
                sqlite3_changes(db) != 1)
                return failure(ErrorCode::Unavailable, "cannot cancel original work");
            ++cancelled;
        }
        if (step != SQLITE_DONE)
            return failure(ErrorCode::Unavailable, "cannot enumerate work cancellations");
        return cancelled;
    }

    Result<void> advance(const IntakeWork &item, TaskState state, OperationId op,
                         std::string outbound, const std::string &usage,
                         const SealedOperation &seal) {
        if (uncertain)
            return failure(ErrorCode::ExecutionUncertain, "reopen to check work");
        auto current = read(item.acceptance, 0);
        if (!current)
            return current.error();
        if (!current.value() || current.value()->work != item.work)
            return failure(ErrorCode::DataLoss, "work binding lost");
        auto &row = *current.value();
        const bool recovery = item.state == TaskState::Reasoning ||
                              item.state == TaskState::Recovering || item.delivery;
        const auto from = row.state;
        const bool fresh = from == TaskState::Idle || from == TaskState::Paused;
        const bool begin = state == TaskState::Reasoning || state == TaskState::Observing ||
                           state == TaskState::Acting;
        const bool rotate = begin && !fresh;
        const bool pause = state == TaskState::Paused;
        const bool sending = state == TaskState::Acting && !outbound.empty();
        if (sending && (fresh || !digest_from_hex(usage)))
            return failure(ErrorCode::InvalidState, "invalid delivery preparation");
        if (row.delivery) {
            if ((state == TaskState::Completed && !row.sent_sequence) ||
                from != TaskState::Acting || op != row.operation || usage != row.usage ||
                (state != TaskState::Completed && state != TaskState::Failed &&
                 (recovery || state != TaskState::Recovering)))
                return failure(ErrorCode::InvalidState, "invalid channel settlement");
        }
        if (pause != usage.empty() || (sending != !outbound.empty()) ||
            (op.is_nil() && !(pause && fresh)) || rotate != !seal.operation.is_nil() ||
            rotate != !seal.evidence.empty())
            return failure(ErrorCode::InvalidState, "invalid work evidence");
        if (recovery) {
            if (from != item.state || !active.is_nil() || item.operation != op ||
                row.operation != op || row.usage != item.usage || row.delivery != item.delivery ||
                (!row.delivery && state != TaskState::Failed) ||
                std::ranges::find(unresolved, op) == unresolved.end())
                return failure(ErrorCode::InvalidState, "invalid recovered operation");
        } else if (active != row.operation || (fresh && from != item.state)) {
            return failure(ErrorCode::InvalidState, "work does not own the active operation");
        } else if (begin) {
            // Only the first operation must be a model request. Subsequent
            // calls can include a batch of tools or local discovery feedback.
            if ((fresh && state != TaskState::Reasoning) || op == active ||
                seal.operation != active)
                return failure(ErrorCode::InvalidState, "invalid operation handoff");
        } else {
            const bool paused =
                pause && row.prior.empty() && (fresh || from == TaskState::Reasoning);
            const bool internal = state == TaskState::Completed && from == TaskState::Reasoning;
            if (op != active || (!row.delivery && !paused && !internal &&
                                 state != TaskState::Recovering && state != TaskState::Failed))
                return failure(ErrorCode::InvalidState, "invalid work settlement");
        }
        if (begin && row.held)
            return failure(ErrorCode::Cancelled, "newer input holds work");
        if (!seal.relations.empty()) {
            if (!rotate || from != TaskState::Reasoning || state != TaskState::Reasoning ||
                std::ranges::count(row.prior, '\n') > 1 || row.relations != "{}")
                return failure(ErrorCode::InvalidState, "invalid input review sequence");
            row.relations = seal.relations;
        }
        if (rotate) {
            row.prior += "{\"operation\":\"" + active.to_string() +
                         "\",\"evidence\":" + seal.evidence + "}\n";
        }
        auto *db = database.get();
        if (row.delivery)
            outbound = std::move(row.outbound);
        const auto work = item.work.to_string();
        // Keep uncertain platform effects out of the provider lookup scan. Progress
        // projects the abandoned Acting row as Recovering, including on reopen.
        const bool lost_effect = from == TaskState::Acting && state == TaskState::Recovering;
        const std::string phase(
            sending || (row.delivery && lost_effect) ? "Sending"
            : row.delivery      ? (state == TaskState::Completed ? "Remembering" : "NotSent")
            : pause && row.held ? "Waiting"
                                : task_state_name(lost_effect ? TaskState::Acting : state));
        const auto operation = pause ? std::string{} : op.to_string();
        const auto previous = fresh ? std::string{} : row.operation.to_string();
        Transaction tx(db);
        if (!tx.valid())
            return failure(ErrorCode::Unavailable, "cannot begin work update");
        std::size_t released =
            state == TaskState::Failed || (state == TaskState::Completed && !row.delivery) ? 1 : 0;
        if (!seal.relations.empty()) {
            auto cancelled = cancel_originals(row);
            if (!cancelled)
                return cancelled.error();
            released += cancelled.value();
        }
        Statement update(
            db,
            "UPDATE intake SET "
            "phase=?1,operation=?2,outbound=?3,usage=?4,work_checksum=?5,prior=?10,relations=?11 "
            "WHERE work=?6 AND operation=?7 AND phase=?8 AND (?9 IS NULL OR usage=?9)");
        auto *stmt = update.get();
        if (!stmt || !bind_text(stmt, 1, phase) || !bind_text(stmt, 2, operation) ||
            !bind_text(stmt, 3, outbound) || !bind_text(stmt, 4, usage) ||
            !bind_text(stmt, 5,
                       work_digest(work, phase, operation, outbound, usage, row.prior,
                                   row.relations, 0, row.sent_sequence)) ||
            !bind_text(stmt, 6, work) || !bind_text(stmt, 7, previous) ||
            !bind_text(stmt, 8,
                       row.delivery  ? "Sending"
                       : row.waiting ? "Waiting"
                                     : std::string(task_state_name(from))) ||
            (recovery && !bind_text(stmt, 9, item.usage)) || !bind_text(stmt, 10, row.prior) ||
            !bind_text(stmt, 11, row.relations) || sqlite3_step(stmt) != SQLITE_DONE ||
            sqlite3_changes(db) != 1)
            return failure(ErrorCode::Unavailable, "cannot advance work");
        if (begin && state != TaskState::Observing)
            unresolved.push_back(op);
        uncertain = true;
        if (!tx.commit())
            return failure(ErrorCode::ExecutionUncertain, "work commit needs reconciliation");
        uncertain = false;
        pending -= released;
        if (begin) {
            if (rotate)
                std::erase(unresolved, active);
            active_scope = std::move(row.scope);
            active = op;
            std::lock_guard lock(handoff);
            available = op;
        }
        if (!begin && !op.is_nil()) {
            active = {};
            active_scope.clear();
            {
                std::lock_guard lock(handoff);
                available = {};
            }
            if (state != TaskState::Recovering)
                std::erase(unresolved, op);
        }
        if (state == TaskState::Completed && row.delivery)
            return remember(item.acceptance, op);
        return {};
    }

    // The channel fact has already committed. Publish one typed experience by
    // reference to its immutable source; no second copy of the conversation.
    Result<void> publish(const IntakeWork &row) {
        auto *db = database.get();
        budget->reset_rejection();
        Transaction tx(db);
        const auto work = row.work.to_string();
        const auto op = row.operation.to_string();
        const auto now = std::chrono::duration_cast<std::chrono::milliseconds>(
                             std::chrono::system_clock::now().time_since_epoch())
                             .count();
        Statement insert(db, "INSERT INTO reply_experience(operation,work,binding,recorded_ms) "
                             "VALUES(?1,?2,?3,?4)");
        Statement finish(db, "UPDATE intake SET phase='Delivered',work_checksum=?1 "
                             "WHERE work=?2 AND operation=?3 AND phase='Remembering'");
        auto *stmt = insert.get();
        if (!tx.valid() || !stmt || !finish.valid() || !bind_text(stmt, 1, op) ||
            !bind_text(stmt, 2, work) || !bind_text(stmt, 3, row.usage) ||
            sqlite3_bind_int64(stmt, 4, now) != SQLITE_OK || sqlite3_step(stmt) != SQLITE_DONE ||
            sqlite3_changes(db) != 1 ||
            !bind_text(finish.get(), 1,
                       work_digest(work, "Delivered", op, row.outbound, row.usage, row.prior,
                                   row.relations, now, row.sent_sequence)) ||
            !bind_text(finish.get(), 2, work) || !bind_text(finish.get(), 3, op) ||
            sqlite3_step(finish.get()) != SQLITE_DONE || sqlite3_changes(db) != 1)
            return failure(budget->rejected() ? ErrorCode::ResourceExhausted
                                              : ErrorCode::Unavailable,
                           "reply experience pending");
        uncertain = true;
        if (!tx.commit())
            return failure(ErrorCode::ExecutionUncertain, "reopen to check reply experience");
        uncertain = false;
        --pending;
        return {};
    }

    Result<void> remember(Id128 acceptance, OperationId op) {
        auto item = read(acceptance, 0);
        if (!item)
            return item.error();
        if (!item.value() || !item.value()->reply_pending || item.value()->operation != op)
            return failure(ErrorCode::DataLoss, "missing confirmed reply");
        auto result = publish(*item.value());
        // A known rollback is visible as Delivered + Pending. Do not spin or
        // stop unrelated work. An uncertain commit requires owner recovery.
        if (!result && !uncertain && sqlite3_get_autocommit(database.get())) {
            memory_errors.emplace(item.value()->sequence, result.error().code);
            return {};
        }
        return result;
    }
};

SqliteIntake::SqliteIntake(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}
SqliteIntake::~SqliteIntake() {
    // An abandoned wait cannot release the connection under its writer.
    if (impl_->writer)
        (void)impl_->writer->close_until(std::chrono::steady_clock::time_point::max());
}

Result<std::unique_ptr<SqliteIntake>>
SqliteIntake::open(kairo::Executor &executor, const std::filesystem::path &path, Id128 agent,
                   std::uint64_t bytes, std::size_t capacity, std::function<void()> wake) {
    auto impl = std::make_unique<Impl>();
    impl->capacity = capacity;
    impl->wake = std::move(wake);
    // Start the worker before touching the directory. The connection is opened
    // by that worker and subsequently accessed only through its serial queue.
    impl->writer =
        std::make_unique<StoreChannel>(executor, nullptr, StoreChannel::Config{"mira-intake"});
    if (impl->writer->closed())
        return failure(ErrorCode::Unavailable, "intake worker rejected");
    auto ready =
        impl->writer->run<void>([owner = impl.get(), path, agent,
                                 bytes](sqlite3 *) { return owner->recover(path, agent, bytes); },
                                StoreChannel::Timeout::HoldStarted);
    if (!ready)
        return ready.error();
    return std::unique_ptr<SqliteIntake>(new SqliteIntake(std::move(impl)));
}

Result<std::future<Result<Id128>>> SqliteIntake::submit(std::string key, std::string destination,
                                                        std::string scope,
                                                        std::optional<std::string> original) {
    return impl_->writer->enqueue<Id128>(
        [owner = impl_.get(), key = std::move(key), destination = std::move(destination),
         scope = std::move(scope), original = std::move(original)](sqlite3 *) {
            owner->budget->reset_rejection();
            return owner->resolve(key, destination, scope, original);
        });
}

Result<std::future<Result<IntakeWork>>> SqliteIntake::progress(Id128 acceptance) {
    return impl_->writer->enqueue<IntakeWork>(
        [owner = impl_.get(), acceptance](sqlite3 *) -> Result<IntakeWork> {
            auto item = owner->read(acceptance, 0);
            if (!item)
                return item.error();
            if (!item.value())
                return failure(ErrorCode::NotFound, "work not found");
            // Only the public view projects abandoned preparations as unresolved.
            auto &row = *item.value();
            if (row.reply_pending) {
                const auto problem = owner->memory_errors.find(row.sequence);
                if (problem != owner->memory_errors.end())
                    row.reply_memory_error = problem->second;
            }
            // No platform effect or model attempt is outstanding for a lost
            // read-only snapshot. The old loop cannot resume it on reopen.
            if (row.state == TaskState::Observing && row.operation != owner->active)
                row.state = TaskState::Failed;
            if ((row.state == TaskState::Acting || row.state == TaskState::Reasoning) &&
                row.operation != owner->active)
                row.state = TaskState::Recovering;
            return std::move(*item.value());
        });
}
Result<std::optional<IntakeWork>> SqliteIntake::next(std::int64_t after) {
    return impl_->writer->run<std::optional<IntakeWork>>(
        [owner = impl_.get(), after](sqlite3 *) { return owner->read({}, after); });
}
Result<std::vector<IntakeWork>> SqliteIntake::candidates(const IntakeWork &item) {
    return impl_->writer->run<std::vector<IntakeWork>>(
        [owner = impl_.get(), item](sqlite3 *) { return owner->candidates(item); });
}
Result<std::vector<ExternalMessage>> SqliteIntake::timeline(std::int64_t current, std::size_t count,
                                                            std::size_t bytes) {
    return impl_->writer->run<std::vector<ExternalMessage>>(
        [owner = impl_.get(), current, count, bytes](sqlite3 *) {
            return owner->timeline(current, count, bytes);
        });
}
Result<bool> SqliteIntake::take_delivery(Id128 acceptance, OperationId op) {
    return impl_->writer->run<bool>([owner = impl_.get(), acceptance, op](
                                        sqlite3 *) { return owner->take_delivery(acceptance, op); },
                                    StoreChannel::Timeout::HoldStarted);
}
Result<void> SqliteIntake::transition(const IntakeWork &item, TaskState state,
                                      OperationId operation, std::string outbound,
                                      std::string usage, SealedOperation previous) {
    return impl_->writer->run<void>(
        [owner = impl_.get(), item, state, operation, outbound = std::move(outbound),
         usage = std::move(usage), previous = std::move(previous)](sqlite3 *) mutable {
            return owner->advance(item, state, operation, std::move(outbound), usage, previous);
        },
        StoreChannel::Timeout::HoldStarted);
}
Result<void> SqliteIntake::record_reply(const IntakeWork &item) {
    return impl_->writer->run<void>(
        [owner = impl_.get(), id = item.acceptance, op = item.operation](sqlite3 *) {
            return owner->remember(id, op);
        },
        StoreChannel::Timeout::HoldStarted);
}
bool SqliteIntake::take(OperationId op) { return impl_->take(op); }
void SqliteIntake::stop_handoffs() {
    std::lock_guard lock(impl_->handoff);
    impl_->stopped = true;
}
const std::vector<OperationId> &SqliteIntake::unresolved() const { return impl_->unresolved; }

Result<std::size_t> SqliteIntake::close_until(std::chrono::steady_clock::time_point deadline) {
    auto closed = impl_->writer->close_until(deadline);
    if (!closed)
        return closed.error();
    return impl_->pending;
}
} // namespace mira
