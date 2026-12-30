#include <kairo/executor.hpp>
#include <mira/sqlite_memory_store.hpp>

#include <sqlite3.h>

#include <filesystem>
#include <iostream>
#include <source_location>
#include <stdexcept>
#include <vector>

using namespace mira;
namespace {
unsigned checks = 0;
void check(bool good, const std::source_location at = std::source_location::current()) {
    ++checks;
    if (!good)
        throw std::runtime_error("capacity check failed at " + std::to_string(at.line()));
}
#define CAP_CHECK(value) check(static_cast<bool>(value))
template <class T> T take(Result<T> r) {
    if (!r)
        throw std::runtime_error("capacity fixture failed: " + r.error().safe_message);
    CAP_CHECK(r);
    return std::move(r.value());
}
struct ExecutorOwner {
    kairo::Executor value;
    ExecutorOwner() { CAP_CHECK(value.initialize(kairo::ExecutorConfig{})); }
    ~ExecutorOwner() { CAP_CHECK(value.shutdown(true) == kairo::ShutdownResult::Completed); }
};
struct Directory {
    std::filesystem::path path = std::filesystem::temp_directory_path() /
                                 ("mira-memory-cap-" + Id128::generate().to_string());
    Directory() { std::filesystem::create_directory(path); }
    ~Directory() {
        std::error_code ignored;
        std::filesystem::remove_all(path, ignored);
    }
};
bool execute_sql(const std::filesystem::path &path, const char *sql) {
    sqlite3 *raw = nullptr;
    const int opened = sqlite3_open_v2(path.string().c_str(), &raw, SQLITE_OPEN_READWRITE, nullptr);
    const std::unique_ptr<sqlite3, decltype(&sqlite3_close)> db(raw, sqlite3_close);
    return opened == SQLITE_OK &&
           sqlite3_exec(db.get(), sql, nullptr, nullptr, nullptr) == SQLITE_OK;
}

bool record_exists(const std::filesystem::path &path, const MemoryId &id) {
    sqlite3 *raw = nullptr;
    const int opened = sqlite3_open_v2(path.string().c_str(), &raw, SQLITE_OPEN_READONLY, nullptr);
    const std::unique_ptr<sqlite3, decltype(&sqlite3_close)> db(raw, sqlite3_close);
    if (opened != SQLITE_OK)
        return false;
    sqlite3_stmt *statement = nullptr;
    if (sqlite3_prepare_v2(db.get(), "SELECT 1 FROM memory_records WHERE id = ?1", -1,
                           &statement, nullptr) != SQLITE_OK)
        return false;
    const std::unique_ptr<sqlite3_stmt, decltype(&sqlite3_finalize)> query(statement,
                                                                            sqlite3_finalize);
    const auto text = id.to_string();
    sqlite3_bind_text(query.get(), 1, text.c_str(), -1, SQLITE_TRANSIENT);
    return sqlite3_step(query.get()) == SQLITE_ROW;
}

MemoryMutation mutation(const MemoryScope &scope, std::size_t n, float importance,
                        std::size_t payload_bytes = 8192) {
    MemoryRecord record;
    record.id = MemoryId::generate();
    record.scope = scope;
    record.kind = MemoryKind::Episode;
    record.verification = MemoryVerification::Verified;
    record.confidence = 1.0F;
    record.importance = importance;
    record.statement = "capacity record " + std::to_string(n) + " " +
                       std::string(payload_bytes, 'x');
    record.recorded_at = std::chrono::system_clock::now();
    record.validity.valid_from = record.recorded_at;
    record.provenance = {EventId::generate()};
    MemoryMutation m;
    m.id = MutationId::generate();
    m.type = MemoryMutationType::Add;
    m.scope = scope;
    m.proposed = record;
    m.evidence = record.provenance;
    return m;
}
void capacity_reclaims_low_importance_records() {
    ExecutorOwner executor;
    Directory dir;
    SqliteMemoryStoreOptions options;
    options.path = dir.path / "." / "memory.db"; // Native VFS normalizes this spelling.
    options.max_storage_bytes = 2 * 1024 * 1024;
    options.capacity_reserve_bytes = 256 * 1024;
    auto store = take(SqliteMemoryStore::open(executor.value, options));
    const MemoryScope scope{MemoryScopeKind::Session, "capacity-test", std::nullopt};

    std::vector<MemoryId> low_records;
    for (std::size_t n = 0; n < 18; ++n) {
        auto record = mutation(scope, n, 0.05F);
        low_records.push_back(record.proposed.id);
        take(store->apply(record));
        const auto snapshot = take(store->capacity_snapshot());
        CAP_CHECK(snapshot.file_bytes <= options.max_storage_bytes);
        CAP_CHECK(snapshot.peak_admitted_file_bytes <= options.max_storage_bytes);
    }

    auto important = mutation(scope, 100, 0.95F);
    const auto important_id = important.proposed.id;
    take(store->apply(important));

    // The high-importance record remains available while low-importance
    // records are reclaimed first. The cleanup is internal to apply(); no
    // host-side capacity operation is involved.
    const auto retained = take(store->get(important_id, scope));
    CAP_CHECK(retained.has_value());
    CAP_CHECK(retained->importance > 0.9F);

    std::size_t purged_low = 0;
    for (const auto id : low_records) {
        if (!take(store->get(id, scope)).has_value())
            ++purged_low;
    }
    CAP_CHECK(purged_low > 0);

    const auto snapshot = take(store->capacity_snapshot());
    CAP_CHECK(snapshot.file_bytes <= options.max_storage_bytes);
    CAP_CHECK(snapshot.file_bytes <= options.max_storage_bytes * 7 / 10);
    CAP_CHECK(snapshot.file_bytes == snapshot.database_bytes + snapshot.wal_bytes +
                                      snapshot.shm_bytes + snapshot.journal_bytes);

    // Reopening keeps the same byte accounting and does not silently share
    // the exclusive capacity owner.
    auto second = SqliteMemoryStore::open(executor.value, options);
    CAP_CHECK(!second);
    CAP_CHECK(store->close());
    store.reset();
    store = take(SqliteMemoryStore::open(executor.value, options));
    CAP_CHECK(take(store->get(important_id, scope)).has_value());
    CAP_CHECK(take(store->capacity_snapshot()).file_bytes <= options.max_storage_bytes);

    CAP_CHECK(store->close());
    store.reset();
    options.max_storage_bytes = 512 * 1024; // Rejected as an invalid budget, never truncates.
    CAP_CHECK(!SqliteMemoryStore::open(executor.value, options));
    options.max_storage_bytes = 2 * 1024 * 1024;
    store = take(SqliteMemoryStore::open(executor.value, options));
    CAP_CHECK(store->close());
    store.reset();
    std::filesystem::resize_file(options.path, 3 * 1024 * 1024);
    CAP_CHECK(!SqliteMemoryStore::open(executor.value, options));
    CAP_CHECK(std::filesystem::file_size(options.path) == 3 * 1024 * 1024);
}

void capacity_reports_blocked_when_all_candidates_are_held() {
    ExecutorOwner executor;
    Directory dir;
    SqliteMemoryStoreOptions options;
    options.path = dir.path / "held.db";
    options.max_storage_bytes = 64 * 1024 * 1024;
    options.capacity_reserve_bytes = 64 * 1024;
    auto store = take(SqliteMemoryStore::open(executor.value, options));
    const MemoryScope scope{MemoryScopeKind::Session, "capacity-held", std::nullopt};
    std::vector<MemoryId> records;
    for (std::size_t n = 0; n < 180; ++n) {
        auto record = mutation(scope, n, 0.4F, 16 * 1024);
        records.push_back(record.proposed.id);
        take(store->apply(record));
    }

    const auto populated = take(store->capacity_snapshot());
    CAP_CHECK(populated.file_bytes > 3 * 1024 * 1024);
    CAP_CHECK(store->close());
    store.reset();

    // Inject the same durable scope hold produced by a failed privacy erasure.
    // This keeps the test focused on capacity reclamation's fail-closed
    // behavior without depending on a separate artifact backend fixture.
    CAP_CHECK(execute_sql(
        options.path,
        "INSERT INTO memory_scope_holds(scope_key, reason, since) "
        "SELECT scope_key, 'capacity test hold', 0 FROM memory_records LIMIT 1"));
    options.max_storage_bytes = std::filesystem::file_size(options.path) + 1024 * 1024;
    store = take(SqliteMemoryStore::open(executor.value, options));

    const auto swept = take(store->sweep(MemorySweepOptions{}));
    CAP_CHECK(swept.capacity_reclamation_triggered);
    CAP_CHECK(swept.capacity_reclamation_blocked);
    CAP_CHECK(swept.capacity_records_purged == 0);
    CAP_CHECK(swept.capacity_after_bytes > swept.capacity_target_bytes);
    CAP_CHECK(store->close());
    store.reset();
    CAP_CHECK(record_exists(options.path, records.front()));
}

void capacity_reports_blocked_for_legacy_non_full_auto_vacuum() {
    ExecutorOwner executor;
    Directory dir;
    SqliteMemoryStoreOptions options;
    options.path = dir.path / "legacy.db";
    // A zero budget creates the pre-capacity database shape, including the
    // legacy non-FULL auto-vacuum mode. The later reopen enables accounting.
    auto store = take(SqliteMemoryStore::open(executor.value, options));
    const MemoryScope scope{MemoryScopeKind::Session, "capacity-legacy", std::nullopt};
    auto record = mutation(scope, 1, 0.2F, 2 * 1024 * 1024);
    const auto id = record.proposed.id;
    take(store->apply(record));
    CAP_CHECK(store->close());
    store.reset();

    options.max_storage_bytes = std::filesystem::file_size(options.path) + 1024 * 1024;
    options.capacity_reserve_bytes = 64 * 1024;
    store = take(SqliteMemoryStore::open(executor.value, options));
    const auto swept = take(store->sweep(MemorySweepOptions{}));
    CAP_CHECK(swept.capacity_reclamation_triggered);
    CAP_CHECK(swept.capacity_reclamation_blocked);
    CAP_CHECK(swept.capacity_records_purged == 0);
    CAP_CHECK(store->close());
    store.reset();
    CAP_CHECK(record_exists(options.path, id));
}
} // namespace
int main() {
    try {
        capacity_reclaims_low_importance_records();
        capacity_reports_blocked_when_all_candidates_are_held();
        capacity_reports_blocked_for_legacy_non_full_auto_vacuum();
    } catch (const std::exception &e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
    std::cout << "[mira_m31_memory_capacity_test] " << checks << " checks, 0 failures\n";
    return 0;
}
