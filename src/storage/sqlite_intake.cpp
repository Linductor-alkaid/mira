#include "memory_capacity_vfs.hpp"
#include "sqlite_store_open.hpp"
#include <mira/digest.hpp>
#include <mira/sqlite_intake.hpp>

#include <algorithm>

namespace mira {
namespace {
using namespace storage;
constexpr auto schema = R"sql(
CREATE TABLE store_meta(key TEXT PRIMARY KEY, value TEXT NOT NULL);
CREATE TABLE intake(
    sequence INTEGER PRIMARY KEY,
    identity TEXT NOT NULL UNIQUE,
    destination TEXT NOT NULL,
    original TEXT NOT NULL,
    acceptance TEXT NOT NULL UNIQUE,
    checksum TEXT NOT NULL,
    work TEXT NOT NULL UNIQUE,
    phase TEXT NOT NULL,
    operation TEXT NOT NULL,
    draft TEXT NOT NULL,
    usage TEXT NOT NULL,
    work_checksum TEXT NOT NULL
);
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
                     const std::string &original, const std::string &id, const std::string &work) {
    // Both routing components are fixed-width digests. The original is private.
    return digest_string(key + destination + id + work + original).to_string();
}
std::optional<Id128> checked_id(sqlite3_stmt *row, const std::string &key,
                                const std::string &destination, const std::string &original) {
    const auto id = column(row, 2);
    const auto parsed = Id128::parse(id);
    if (key.size() != 64 || destination.size() != 64 || original.empty() || !parsed ||
        parsed->is_nil() ||
        checksum(key, destination, original, id, column(row, 5)) != column(row, 3))
        return {};
    return parsed;
}
std::string work_digest(const std::string &work, const std::string &phase,
                        const std::string &operation, const std::string &draft,
                        const std::string &usage) {
    return digest_string(work + phase + ":" + operation + ":" + digest_string(draft).to_string() +
                         usage)
        .to_string();
}
constexpr auto select_work = "SELECT destination,original,acceptance,checksum,identity,work,"
                             "phase,operation,draft,usage,work_checksum,sequence FROM intake ";
Result<IntakeWork> decode(sqlite3_stmt *row) {
    auto original = column(row, 1);
    auto acceptance = checked_id(row, column(row, 4), column(row, 0), original);
    auto work = Id128::parse(column(row, 5));
    const auto phase = column(row, 6);
    const auto state = task_state_from_name(phase);
    const auto op = column(row, 7);
    const auto draft = column(row, 8);
    const auto operation = OperationId::parse(op);
    const bool unstarted = state == TaskState::Idle || state == TaskState::Paused;
    if (!acceptance || !work || work->is_nil() || *work == *acceptance ||
        (!unstarted && state != TaskState::Reasoning && state != TaskState::Recovering &&
         state != TaskState::Verifying && state != TaskState::Failed) ||
        (unstarted ? !op.empty() : (!operation || operation->is_nil())) ||
        unstarted != column(row, 9).empty() || (state == TaskState::Verifying) != !draft.empty() ||
        work_digest(column(row, 5), phase, op, draft, column(row, 9)) != column(row, 10))
        return failure(ErrorCode::DataLoss, "intake original or binding is damaged");
    return IntakeWork{
        sqlite3_column_int64(row, 11),     *acceptance,   *work, std::move(original), *state,
        operation.value_or(OperationId{}), column(row, 9)};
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
    OperationId active;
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
            open_reference_store(db, {kind.c_str(), {3, 0}, schema, failure, reject_migration});
        if (!opened)
            return opened.error();
        database = std::move(opened.value().database);
        auto *connection = database.get();
        if (opened.value().diagnostics.journal_mode != "wal" ||
            !exec_sql(connection, "PRAGMA synchronous=FULL"))
            return failure(ErrorCode::Unavailable, "durable intake requires a writable WAL");
        {
            // Validate every unclassified original, including those beyond a newly
            // reduced admission limit. Never treat a damaged binding as a new input.
            const auto sql = std::string(select_work) + "ORDER BY sequence";
            Statement scan(connection, sql.c_str());
            if (!scan.valid())
                return failure(ErrorCode::DataLoss, "cannot recover pending intake");
            int step = SQLITE_OK;
            while ((step = sqlite3_step(scan.get())) == SQLITE_ROW) {
                auto item = decode(scan.get());
                if (!item)
                    return item.error();
                if (item.value().state == TaskState::Reasoning ||
                    item.value().state == TaskState::Recovering)
                    unresolved.push_back(item.value().operation);
                ++pending;
            }
            if (step != SQLITE_DONE)
                return failure(ErrorCode::DataLoss, "pending intake scan incomplete");
        }
        return {};
    }

    Result<Id128> resolve(const std::string &key, const std::string &destination,
                          const std::optional<std::string> &original) {
        auto *db = database.get();
        if (uncertain || !sqlite3_get_autocommit(db))
            return failure(ErrorCode::ExecutionUncertain, "reopen to check the intake transaction");
        Statement read(db, "SELECT destination,original,acceptance,checksum,identity,work FROM "
                           "intake WHERE identity=?1");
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
        if (pending >= capacity)
            return failure(ErrorCode::ResourceExhausted, "pending intake is full");

        const auto acceptance = Id128::generate();
        const auto id = acceptance.to_string();
        const auto work = Id128::generate().to_string();
        Transaction tx(db);
        if (!tx.valid())
            return failure(ErrorCode::Unavailable, "cannot begin intake");
        Statement insert(db, "INSERT INTO "
                             "intake(identity,destination,original,acceptance,checksum,work,phase,"
                             "operation,draft,usage,work_checksum) "
                             "VALUES(?1,?2,?3,?4,?5,?6,'Idle','','','',?7)");
        auto *stmt = insert.get();
        if (!stmt || !bind_text(stmt, 1, key) || !bind_text(stmt, 2, destination) ||
            !bind_text(stmt, 3, *original) || !bind_text(stmt, 4, id) ||
            !bind_text(stmt, 5, checksum(key, destination, *original, id, work)) ||
            !bind_text(stmt, 6, work) ||
            !bind_text(stmt, 7, work_digest(work, "Idle", "", "", "")) ||
            sqlite3_step(stmt) != SQLITE_DONE)
            return failure(budget->rejected() ? ErrorCode::ResourceExhausted
                                              : ErrorCode::Unavailable,
                           "cannot store intake original");
        // A failed commit cannot justify a second write, even if rollback appears to work.
        uncertain = true;
        try {
            if (!tx.commit())
                return failure(ErrorCode::ExecutionUncertain, "intake commit needs reconciliation");
        } catch (...) {
            return failure(ErrorCode::ExecutionUncertain, "intake commit status unavailable");
        }
        ++pending;
        uncertain = false;
        wake(); // The caller may already have abandoned its receipt.
        return acceptance;
    }

    Result<std::optional<IntakeWork>> read(Id128 acceptance, std::int64_t after) {
        if (uncertain)
            return failure(ErrorCode::ExecutionUncertain, "reopen to check intake");
        const auto sql =
            std::string(select_work) +
            (acceptance.is_nil()
                 ? "WHERE sequence>?1 AND phase IN ('Idle','Paused','Reasoning','Recovering') "
                   "ORDER BY sequence LIMIT 1"
                 : "WHERE acceptance=?1");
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
        // Only progress projects an abandoned Reasoning row as Recovering. The
        // worker needs the exact persisted phase for a conditional update.
        if (!acceptance.is_nil() && item.value().state == TaskState::Reasoning &&
            item.value().operation != active)
            item.value().state = TaskState::Recovering;
        return std::optional<IntakeWork>{std::move(item.value())};
    }

    Result<void> advance(const IntakeWork &item, TaskState state, OperationId op,
                         const std::string &draft, const std::string &usage) {
        if (uncertain)
            return failure(ErrorCode::ExecutionUncertain, "reopen to check work");
        const bool recovery =
            item.state == TaskState::Reasoning || item.state == TaskState::Recovering;
        const bool begin = state == TaskState::Reasoning;
        const bool settle = !begin && !op.is_nil();
        if (recovery) {
            if (!active.is_nil() || op.is_nil() || item.operation != op ||
                state != TaskState::Failed || std::ranges::find(unresolved, op) == unresolved.end())
                return failure(ErrorCode::InvalidState, "invalid recovered operation");
        } else if ((item.state != TaskState::Idle && item.state != TaskState::Paused) ||
                   (begin && (op.is_nil() || !active.is_nil())) || (settle && op != active) ||
                   (!begin && state != TaskState::Paused &&
                    (!settle || (state != TaskState::Recovering && state != TaskState::Failed &&
                                 state != TaskState::Verifying))))
            return failure(ErrorCode::InvalidState, "invalid work transition");
        if (((state == TaskState::Paused) != usage.empty()) ||
            ((state == TaskState::Verifying) != !draft.empty()))
            return failure(ErrorCode::InvalidState, "invalid work evidence");
        auto *db = database.get();
        const auto work = item.work.to_string();
        const std::string phase(task_state_name(state));
        const auto operation = state == TaskState::Paused ? std::string{} : op.to_string();
        const auto previous = settle ? op.to_string() : std::string{};
        const auto from = settle && !recovery ? TaskState::Reasoning : item.state;
        Transaction tx(db);
        if (!tx.valid())
            return failure(ErrorCode::Unavailable, "cannot begin work update");
        Statement update(
            db, "UPDATE intake SET phase=?1,operation=?2,draft=?3,usage=?4,work_checksum=?5 "
                "WHERE work=?6 AND operation=?7 AND phase=?8 AND (?9 IS NULL OR usage=?9)");
        auto *stmt = update.get();
        if (!stmt || !bind_text(stmt, 1, phase) || !bind_text(stmt, 2, operation) ||
            !bind_text(stmt, 3, draft) || !bind_text(stmt, 4, usage) ||
            !bind_text(stmt, 5, work_digest(work, phase, operation, draft, usage)) ||
            !bind_text(stmt, 6, work) || !bind_text(stmt, 7, previous) ||
            !bind_text(stmt, 8, std::string(task_state_name(from))) ||
            (recovery && !bind_text(stmt, 9, item.usage)) || sqlite3_step(stmt) != SQLITE_DONE ||
            sqlite3_changes(db) != 1)
            return failure(ErrorCode::Unavailable, "cannot advance work");
        if (begin)
            unresolved.push_back(op);
        uncertain = true;
        if (!tx.commit())
            return failure(ErrorCode::ExecutionUncertain, "work commit needs reconciliation");
        uncertain = false;
        if (begin)
            active = op;
        if (settle) {
            active = {};
            if (state != TaskState::Recovering)
                std::erase(unresolved, op);
        }
        return {};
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
                                                        std::optional<std::string> original) {
    return impl_->writer->enqueue<Id128>([owner = impl_.get(), key = std::move(key),
                                          destination = std::move(destination),
                                          original = std::move(original)](sqlite3 *) {
        owner->budget->reset_rejection();
        return owner->resolve(key, destination, original);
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
            return std::move(*item.value());
        });
}
Result<std::optional<IntakeWork>> SqliteIntake::next(std::int64_t after) {
    return impl_->writer->run<std::optional<IntakeWork>>(
        [owner = impl_.get(), after](sqlite3 *) { return owner->read({}, after); });
}
Result<void> SqliteIntake::transition(const IntakeWork &item, TaskState state,
                                      OperationId operation, std::string draft, std::string usage) {
    return impl_->writer->run<void>(
        [owner = impl_.get(), item, state, operation, draft = std::move(draft),
         usage = std::move(usage)](sqlite3 *) {
            return owner->advance(item, state, operation, draft, usage);
        },
        StoreChannel::Timeout::HoldStarted);
}
const std::vector<OperationId> &SqliteIntake::unresolved() const { return impl_->unresolved; }

Result<std::size_t> SqliteIntake::close_until(std::chrono::steady_clock::time_point deadline) {
    auto closed = impl_->writer->close_until(deadline);
    if (!closed)
        return closed.error();
    return impl_->pending;
}
} // namespace mira
