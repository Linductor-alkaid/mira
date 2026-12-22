#include "memory_capacity_vfs.hpp"
#include "sqlite_store_open.hpp"
#include <mira/digest.hpp>
#include <mira/sqlite_intake.hpp>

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
    checksum TEXT NOT NULL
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
                     const std::string &original, const std::string &id) {
    // Both routing components are fixed-width digests. The original is private.
    return digest_string(key + destination + id + original).to_string();
}
std::optional<Id128> checked_id(sqlite3_stmt *row, const std::string &key,
                                const std::string &destination, const std::string &original) {
    const auto id = column(row, 2);
    const auto parsed = Id128::parse(id);
    if (key.size() != 64 || destination.size() != 64 || original.empty() || !parsed ||
        parsed->is_nil() || checksum(key, destination, original, id) != column(row, 3))
        return {};
    return parsed;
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
        auto opened = open_reference_store(db, {kind.c_str(), {1, 0}, schema, failure});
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
            Statement scan(connection,
                           "SELECT destination, original, acceptance, checksum, identity "
                           "FROM intake ORDER BY sequence");
            if (!scan.valid())
                return failure(ErrorCode::DataLoss, "cannot recover pending intake");
            int step = SQLITE_OK;
            while ((step = sqlite3_step(scan.get())) == SQLITE_ROW) {
                if (!checked_id(scan.get(), column(scan.get(), 4), column(scan.get(), 0),
                                column(scan.get(), 1)))
                    return failure(ErrorCode::DataLoss, "intake original or binding is damaged");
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
        Statement read(
            db, "SELECT destination, original, acceptance, checksum FROM intake WHERE identity=?1");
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
        Transaction tx(db);
        if (!tx.valid())
            return failure(ErrorCode::Unavailable, "cannot begin intake");
        Statement insert(db,
                         "INSERT INTO intake(identity,destination,original,acceptance,checksum) "
                         "VALUES(?1,?2,?3,?4,?5)");
        auto *stmt = insert.get();
        if (!stmt || !bind_text(stmt, 1, key) || !bind_text(stmt, 2, destination) ||
            !bind_text(stmt, 3, *original) || !bind_text(stmt, 4, id) ||
            !bind_text(stmt, 5, checksum(key, destination, *original, id)) ||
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
        return acceptance;
    }
};

SqliteIntake::SqliteIntake(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}
SqliteIntake::~SqliteIntake() {
    // An abandoned wait cannot release the connection under its writer.
    if (impl_->writer)
        (void)impl_->writer->close_until(std::chrono::steady_clock::time_point::max());
}

Result<std::unique_ptr<SqliteIntake>> SqliteIntake::open(kairo::Executor &executor,
                                                         const std::filesystem::path &path,
                                                         Id128 agent, std::uint64_t bytes,
                                                         std::size_t capacity) {
    auto impl = std::make_unique<Impl>();
    impl->capacity = capacity;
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

Result<std::size_t> SqliteIntake::close_until(std::chrono::steady_clock::time_point deadline) {
    auto closed = impl_->writer->close_until(deadline);
    if (!closed)
        return closed.error();
    return impl_->pending;
}
} // namespace mira
