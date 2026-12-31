#include <kairo/executor.hpp>
#include <mira/sqlite_memory_store.hpp>

#include <sqlite3.h>

#include <algorithm>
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
template <class T> T take(Result<T> r, std::source_location at = std::source_location::current()) {
    if (!r)
        throw std::runtime_error("capacity fixture failed at " + std::to_string(at.line()) + ": " + r.error().safe_message);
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

MemoryMutation self_memory_mutation(const MemoryScope &scope, std::string statement,
                                    float importance = 0.0F, std::size_t payload_bytes = 8192) {
    MemoryRecord record;
    record.id = self_memory_id(scope);
    record.scope = scope;
    record.kind = MemoryKind::Preference;
    record.verification = MemoryVerification::Observed;
    record.confidence = 1.0F;
    record.importance = importance;
    record.statement = std::move(statement) + " " + std::string(payload_bytes, 's');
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
void capacity_does_not_reclaim_before_hard_budget() {
    ExecutorOwner executor;
    Directory dir;
    SqliteMemoryStoreOptions options;
    options.path = dir.path / "below-budget.db";
    options.max_storage_bytes = 8 * 1024 * 1024;
    options.capacity_reserve_bytes = 2 * 1024 * 1024;
    auto store = take(SqliteMemoryStore::open(executor.value, options));
    const MemoryScope scope{MemoryScopeKind::Session, "below-budget", std::nullopt};
    const auto record = mutation(scope, 1, 0.0F, 16 * 1024);
    const auto id = record.proposed.id;
    take(store->apply(record));

    const auto before = take(store->capacity_snapshot());
    CAP_CHECK(before.file_bytes < options.max_storage_bytes);
    const auto swept = take(store->sweep(MemorySweepOptions{}));
    CAP_CHECK(!swept.capacity_reclamation_triggered);
    CAP_CHECK(take(store->get(id, scope)).has_value());
    CAP_CHECK(take(store->capacity_snapshot()).file_bytes < options.max_storage_bytes);
    CAP_CHECK(store->close());
}

void rejected_write_preserves_small_store() {
    ExecutorOwner executor;
    Directory dir;
    SqliteMemoryStoreOptions options;
    options.path = dir.path / "rejected.db";
    options.max_storage_bytes = 2 * 1024 * 1024;
    options.capacity_reserve_bytes = 0;
    auto store = take(SqliteMemoryStore::open(executor.value, options));
    const MemoryScope scope{MemoryScopeKind::Session, "rejected-write", std::nullopt};
    const auto original = mutation(scope, 1, 0.01F);
    take(store->apply(original));
    const auto rejected = store->apply(mutation(scope, 2, 0.5F, 2 * 1024 * 1024));
    CAP_CHECK(!rejected && rejected.error().code == ErrorCode::ResourceExhausted);
    const auto files = take(store->capacity_snapshot());
    CAP_CHECK(files.file_bytes <= files.limit_bytes &&
              files.peak_admitted_file_bytes <= files.limit_bytes);
    CAP_CHECK(take(store->get(original.proposed.id, scope)).has_value());
    CAP_CHECK(store->close());
    store.reset();
    store = take(SqliteMemoryStore::open(executor.value, options));
    CAP_CHECK(take(store->apply(original)).idempotent_replay);
    CAP_CHECK(take(store->capacity_snapshot()).peak_admitted_file_bytes <=
              options.max_storage_bytes);
    CAP_CHECK(store->close());
}

void capacity_reclaims_low_importance_records() {
    ExecutorOwner executor;
    Directory dir;
    SqliteMemoryStoreOptions options;
    options.path = dir.path / "." / "memory.db"; // Native VFS normalizes this spelling.
    options.max_storage_bytes = 2 * 1024 * 1024;
    options.capacity_reserve_bytes = 256 * 1024;
    // Sample actual lengths after the purge commit, before SQLite truncates the WAL.
    // A post-checkpoint snapshot alone misses temporary overshoot.
    std::uint64_t cleanup_peak = 0;
    options.erase_event_payloads = [&](std::span<const EventId> ids, const auto &) {
        std::uint64_t bytes = 0;
        for (const auto *suffix : {"", "-wal", "-shm", "-journal"}) {
            const auto file = options.path.string() + suffix;
            if (std::filesystem::exists(file))
                bytes += std::filesystem::file_size(file);
        }
        cleanup_peak = std::max(cleanup_peak, bytes);
        return std::vector<EventId>(ids.begin(), ids.end());
    };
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

    const MemoryScope self_scope{MemoryScopeKind::Agent, "mira", "capacity-test"};
    const auto self = self_memory_mutation(self_scope, "Mira prefers direct explanations");
    const auto self_id = self.proposed.id;
    take(store->apply(self));
    for (std::size_t n = 18; n < 42; ++n)
        take(store->apply(mutation(scope, n, 0.05F)));

    auto important = mutation(scope, 100, 0.95F);
    const auto important_id = important.proposed.id;
    take(store->apply(important));

    // Mira's current self memory is a durable identity record, not an ordinary
    // low-importance episode. Capacity reclamation must not delete it merely
    // because its persisted importance is low.
    const auto self_retained = take(store->get(self_id, self_scope));
    CAP_CHECK(self_retained.has_value());
    CAP_CHECK(is_self_memory(*self_retained));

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
    CAP_CHECK(cleanup_peak > 0);
    CAP_CHECK(cleanup_peak <= options.max_storage_bytes);
    CAP_CHECK(purged_low > 0);

    const auto before_final_reclaim = take(store->capacity_snapshot());
    CAP_CHECK(before_final_reclaim.file_bytes <= options.max_storage_bytes);
    // The hard-budget policy does not reclaim merely because the file is above
    // the 70% target. Drive a real admission failure so the internal retry
    // path performs a 70% cleanup before admitting the new mutation. The
    // mutation itself may grow the WAL again, so the post-write assertion is
    // the hard budget; the strictly smaller snapshot proves reclamation ran.
    auto previous = before_final_reclaim;
    bool saw_reclaim = false;
    for (std::size_t n = 200; n < 205; ++n) {
        take(store->apply(mutation(scope, n, 0.05F, 16 * 1024)));
        const auto current = take(store->capacity_snapshot());
        saw_reclaim = saw_reclaim ||
                      (previous.file_bytes > current.file_bytes + 128 * 1024);
        previous = current;
    }
    const auto snapshot = previous;
    CAP_CHECK(saw_reclaim);
    CAP_CHECK(cleanup_peak <= snapshot.peak_admitted_file_bytes);
    CAP_CHECK(snapshot.peak_admitted_file_bytes <= options.max_storage_bytes);
    CAP_CHECK(snapshot.file_bytes <= options.max_storage_bytes);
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
    CAP_CHECK(take(store->get(self_id, self_scope)).has_value());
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

MemoryMutation sourced_mutation(const MemoryScope &scope, EventId source, std::string label) {
    auto result = mutation(scope, 1, 0.2F, 1024);
    result.proposed.statement = std::move(label);
    result.proposed.provenance = {source};
    result.evidence = result.proposed.provenance;
    return result;
}

void shared_source_is_reclaimed_only_after_all_records_expire() {
    ExecutorOwner executor;
    Directory dir;
    SqliteMemoryStoreOptions options;
    options.path = dir.path / "shared-source.db";
    const auto source = EventId::generate();
    std::vector<EventId> erased;
    options.erase_event_payloads = [&](std::span<const EventId> ids, const auto &) {
        erased.insert(erased.end(), ids.begin(), ids.end());
        return Result<std::vector<EventId>>{std::vector<EventId>(ids.begin(), ids.end())};
    };
    auto store = take(SqliteMemoryStore::open(executor.value, options));
    const MemoryScope scope{MemoryScopeKind::Session, "shared-source", std::nullopt};
    const auto first = sourced_mutation(scope, source, "first matter");
    const auto second = sourced_mutation(scope, source, "second matter");
    take(store->apply(first));
    take(store->apply(second));
    const auto first_id = first.proposed.id;
    const auto second_id = second.proposed.id;
    CAP_CHECK(store->close());
    store.reset();

    // Expire only one derived matter first.  The still-live sibling must keep
    // the shared source payload protected; the source is erased only after
    // the last live record is also expired.
    const auto expire_first = "UPDATE memory_records SET expires_at = recorded_at + 1 WHERE id = '" +
                              first_id.to_string() + "'";
    CAP_CHECK(execute_sql(options.path, expire_first.c_str()));

    store = take(SqliteMemoryStore::open(executor.value, options));
    MemorySweepOptions one;
    one.max_records = 1;
    auto first_sweep = take(store->sweep(one));
    CAP_CHECK(first_sweep.expired_records_purged == 1);
    CAP_CHECK(erased.empty());
    CAP_CHECK(!take(store->get(first_id, scope)).has_value());
    CAP_CHECK(take(store->get(second_id, scope)).has_value());

    // Now expire the remaining sibling.  This second pass is the first point
    // at which the shared source is no longer referenced by a live record.
    CAP_CHECK(store->close());
    store.reset();
    const auto expire_second = "UPDATE memory_records SET expires_at = recorded_at + 1 WHERE id = '" +
                               second_id.to_string() + "'";
    CAP_CHECK(execute_sql(options.path, expire_second.c_str()));
    store = take(SqliteMemoryStore::open(executor.value, options));
    auto second_sweep = take(store->sweep(one));
    CAP_CHECK(second_sweep.expired_records_purged == 1);
    CAP_CHECK(erased == std::vector<EventId>{source});
    CAP_CHECK(store->close());
}

// Reopen a populated FULL database with room for cleanup but above the
// target. The oversized mutation forces admission failure and cannot consume
// the freed pages on retry, so the final snapshot measures the cleanup itself.
void capacity_order(bool missing_score) {
    using namespace std::chrono_literals;
    ExecutorOwner executor;
    Directory dir;
    SqliteMemoryStoreOptions options;
    options.path = dir.path / "order.db";
    options.max_storage_bytes = 32 * 1024 * 1024;
    options.purge_horizon = 1h;
    std::vector<EventId> erased;
    options.erase_event_payloads = [&](std::span<const EventId> ids, const auto &) {
        erased.insert(erased.end(), ids.begin(), ids.end());
        return std::vector<EventId>(ids.begin(), ids.end());
    };
    const MemoryScope scope{MemoryScopeKind::Session, "order", std::nullopt};
    const MemoryScope other{MemoryScopeKind::Session, "expired", std::nullopt};
    const auto now = Timestamp::now().wall;
    auto pending = mutation(other, 1, 0.0F);
    auto expired = mutation(other, 2, 1.0F);
    auto renewed = mutation(other, 3, 0.98F);
    auto near = mutation(scope, 4, 0.99F);
    auto stale = mutation(scope, 5, 1.0F);
    auto recent = mutation(scope, 6, 0.0F);
    auto low = mutation(scope, 7, 0.01F);
    auto uncertain = mutation(scope, 8, 0.5F);
    if (missing_score)
        uncertain.proposed.importance_assessment = MemoryImportanceAssessment{0.9F, {}};
    for (auto *row : {&pending, &expired, &renewed, &near}) {
        row->proposed.recorded_at = row->proposed.validity.valid_from = now - 2h;
        row->proposed.expires_at = now - 1h;
    }
    near.proposed.expires_at = now + 5min;
    unsigned probes = 0;
    options.can_reclaim = [&](MemoryId id, auto, const auto &) -> Result<bool> {
        if (id != pending.proposed.id)
            return true;
        ++probes;
        return false;
    };
    auto store = take(SqliteMemoryStore::open(executor.value, options));
    for (auto *row : {&pending, &expired, &renewed, &near, &stale, &recent, &low, &uncertain})
        take(store->apply(*row));
    for (std::size_t i = 10; i < 75; ++i)
        take(store->apply(mutation(scope, i, 0.7F)));
    CAP_CHECK(store->close());
    store.reset();

    const auto seed =
        "UPDATE memory_records SET status='tombstoned',expires_at=NULL,updated_at=0 WHERE id='" +
        stale.proposed.id.to_string() +
        "';UPDATE memory_records SET status='tombstoned',expires_at=NULL WHERE id='" +
        recent.proposed.id.to_string() +
        "';INSERT INTO memory_recall_renewals SELECT id,version,recorded_at+7200000000000"
        " FROM memory_records WHERE id='" + renewed.proposed.id.to_string() + "';";
    CAP_CHECK(execute_sql(options.path, seed.c_str()));
    options.max_storage_bytes = std::filesystem::file_size(options.path) + 512 * 1024;
    store = take(SqliteMemoryStore::open(executor.value, options));
    const auto target = options.max_storage_bytes * 7 / 10;
    CAP_CHECK(take(store->capacity_snapshot()).database_bytes > target);
    CAP_CHECK(erased.empty());
    const auto rejected = store->apply(mutation(scope, 999, 0.2F, 2 * 1024 * 1024));
    CAP_CHECK(!rejected && rejected.error().code == ErrorCode::ResourceExhausted);
    const auto files = take(store->capacity_snapshot());
    CAP_CHECK(files.peak_admitted_file_bytes <= options.max_storage_bytes);
    CAP_CHECK(probes == 1);
    CAP_CHECK(erased.size() >= 2);
    CAP_CHECK(erased[0] == expired.evidence.front());
    CAP_CHECK(erased[1] == stale.evidence.front());
    if (missing_score) {
        CAP_CHECK(erased.size() == 2 && files.file_bytes > target);
        CAP_CHECK(rejected.error().safe_message.find("importance") != std::string::npos);
        CAP_CHECK(rejected.error().safe_message.find("gap=") != std::string::npos);
        auto record = take(store->get(uncertain.proposed.id, scope));
        CAP_CHECK(record && record->importance_assessment);
        CAP_CHECK(record->importance_assessment->uniqueness == 0.9F);
        CAP_CHECK(!record->importance_assessment->mira_relevance);
        // Natural expiry remains independent of score availability.
        CAP_CHECK(store->close());
        store.reset();
        const auto expire = "UPDATE memory_records SET expires_at=recorded_at+1 WHERE id='" +
                            uncertain.proposed.id.to_string() + "'";
        CAP_CHECK(execute_sql(options.path, expire.c_str()));
        store = take(SqliteMemoryStore::open(executor.value, options));
        CAP_CHECK(take(store->sweep({})).expired_records_purged == 1);
        CAP_CHECK(erased.size() == 3 && erased.back() == uncertain.evidence.front());
    } else {
        CAP_CHECK(erased.size() >= 3 && erased[2] == low.evidence.front());
        CAP_CHECK(files.file_bytes <= target);
    }
    CAP_CHECK(store->close());
    store.reset();
    for (auto *row : {&pending, &renewed, &near, &recent})
        CAP_CHECK(record_exists(options.path, row->proposed.id));
    CAP_CHECK(record_exists(options.path, low.proposed.id) == missing_score);
    CAP_CHECK(!record_exists(options.path, expired.proposed.id));
    CAP_CHECK(!record_exists(options.path, stale.proposed.id));
}

void capacity_stops_when_files_do_not_shrink() {
    ExecutorOwner executor;
    Directory dir;
    SqliteMemoryStoreOptions options;
    options.path = dir.path / "no-progress.db";
    options.max_storage_bytes = 16 * 1024 * 1024;
    const MemoryScope scope{MemoryScopeKind::Session, "no-progress", std::nullopt};
    const auto first = mutation(scope, 0, 0.0F, 32);
    const auto next = mutation(scope, 1, 0.1F);
    auto store = take(SqliteMemoryStore::open(executor.value, options));
    take(store->apply(first));
    take(store->apply(next));
    for (std::size_t n = 2; n < 60; ++n)
        take(store->apply(mutation(scope, n, 0.8F)));
    CAP_CHECK(store->close());
    store.reset();
    // Force a real committed purge with no net file savings, independent
    // of how SQLite happens to pack the small record into its leaf page.
    CAP_CHECK(execute_sql(options.path,
        "CREATE TABLE test_padding(data BLOB);"
        "CREATE TRIGGER no_savings AFTER DELETE ON memory_records BEGIN "
        "INSERT INTO test_padding VALUES(zeroblob(32768)); END;"));
    options.max_storage_bytes = std::filesystem::file_size(options.path) + 512 * 1024;
    store = take(SqliteMemoryStore::open(executor.value, options));
    const auto before = take(store->capacity_snapshot());
    const auto write = store->apply(mutation(scope, 100, 0.1F, 2 * 1024 * 1024));
    CAP_CHECK(!write && write.error().code == ErrorCode::ResourceExhausted);
    CAP_CHECK(write.error().safe_message.find("no file size progress") != std::string::npos);
    const auto after = take(store->capacity_snapshot());
    CAP_CHECK(after.database_bytes >= before.database_bytes);
    CAP_CHECK(after.peak_admitted_file_bytes <= options.max_storage_bytes);
    CAP_CHECK(!take(store->get(first.proposed.id, scope)));
    CAP_CHECK(take(store->get(next.proposed.id, scope)));
    CAP_CHECK(store->close());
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
    // Reopen below the hard budget, then make one concrete admission attempt
    // large enough to cross it.  The write path must invoke the internal
    // forced reclaim and fail closed because every candidate is held.  A
    // periodic sweep must not report a reclaim merely because the reserve is
    // present; the hard budget is the only ordinary trigger.
    options.max_storage_bytes = std::filesystem::file_size(options.path) + 1024 * 1024;
    store = take(SqliteMemoryStore::open(executor.value, options));
    auto oversized = mutation(scope, 999, 0.1F, 2 * 1024 * 1024);
    CAP_CHECK(!store->apply(oversized));
    const auto swept = take(store->sweep(MemorySweepOptions{}));
    CAP_CHECK(!swept.capacity_reclamation_triggered);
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
    // A legacy non-FULL database cannot safely shrink in place.  A concrete
    // admission failure must therefore be rejected before any record is
    // deleted; the periodic sweep itself is not a soft-watermark trigger.
    auto oversized = mutation(scope, 2, 0.1F, 2 * 1024 * 1024);
    CAP_CHECK(!store->apply(oversized));
    const auto swept = take(store->sweep(MemorySweepOptions{}));
    CAP_CHECK(!swept.capacity_reclamation_triggered);
    CAP_CHECK(store->close());
    store.reset();
    CAP_CHECK(record_exists(options.path, id));
}
void retired_records_do_not_protect_shared_source() {
    const auto run = [](std::string_view name, const std::function<void(SqliteMemoryStore &,
                                                                         const MemoryScope &,
                                                                         MemoryId)> &retire) {
        ExecutorOwner executor;
        Directory dir;
        SqliteMemoryStoreOptions options;
        options.path = dir.path / (std::string(name) + ".db");
        const auto source = EventId::generate();
        std::vector<EventId> erased;
        options.erase_event_payloads = [&](std::span<const EventId> ids, const auto &) {
            erased.insert(erased.end(), ids.begin(), ids.end());
            return Result<std::vector<EventId>>{std::vector<EventId>(ids.begin(), ids.end())};
        };
        auto store = take(SqliteMemoryStore::open(executor.value, options));
        const MemoryScope scope{MemoryScopeKind::Session, std::string(name), std::nullopt};
        auto retired = sourced_mutation(scope, source, std::string(name) + " retired");
        const auto retired_id = retired.proposed.id;
        take(store->apply(retired));
        auto live = sourced_mutation(scope, source, std::string(name) + " live");
        const auto live_id = live.proposed.id;
        take(store->apply(live));
        retire(*store, scope, retired_id);
        CAP_CHECK(erased.empty());
        CAP_CHECK(store->close());
        store.reset();

        const auto expire = "UPDATE memory_records SET expires_at = recorded_at + 1 WHERE id = '" +
                            live_id.to_string() + "'";
        CAP_CHECK(execute_sql(options.path, expire.c_str()));
        store = take(SqliteMemoryStore::open(executor.value, options));
        const auto swept = take(store->sweep(MemorySweepOptions{}));
        CAP_CHECK(swept.expired_records_purged == 1);
        CAP_CHECK(erased == std::vector<EventId>{source});
        CAP_CHECK(store->close());
    };

    run("tombstone-source", [](SqliteMemoryStore &store, const MemoryScope &scope,
                                MemoryId retired_id) {
        auto request = mutation(scope, 0, 0.0F, 1024);
        request.type = MemoryMutationType::Tombstone;
        request.target = retired_id;
        request.expected_version = 1;
        request.proposed.id = retired_id;
        request.proposed.scope = scope;
        CAP_CHECK(store.apply(request));
    });

    run("superseded-source", [](SqliteMemoryStore &store, const MemoryScope &scope,
                                 MemoryId retired_id) {
        auto request = mutation(scope, 0, 0.0F, 1024);
        request.type = MemoryMutationType::Supersede;
        request.target = retired_id;
        request.expected_version = 1;
        request.proposed.validity.valid_from =
            request.proposed.recorded_at + std::chrono::seconds(1);
        request.proposed.supersedes = retired_id;
        CAP_CHECK(store.apply(request));
    });

    // Physical deletion is the privacy path.  The live sibling keeps the
    // source payload present while the retired row is removed.
    {
        ExecutorOwner executor;
        Directory dir;
        SqliteMemoryStoreOptions options;
        options.path = dir.path / "physical-source.db";
        const auto source = EventId::generate();
        std::vector<EventId> erased;
        options.erase_event_payloads = [&](std::span<const EventId> ids, const auto &) {
            erased.insert(erased.end(), ids.begin(), ids.end());
            return Result<std::vector<EventId>>{std::vector<EventId>(ids.begin(), ids.end())};
        };
        auto store = take(SqliteMemoryStore::open(executor.value, options));
        const MemoryScope scope{MemoryScopeKind::Session, "physical-source", "capacity-test"};
        auto retired = sourced_mutation(scope, source, "physical retired");
        const auto retired_id = retired.proposed.id;
        take(store->apply(retired));
        auto live = sourced_mutation(scope, source, "physical live");
        const auto live_id = live.proposed.id;
        take(store->apply(live));
        CAP_CHECK(store->erase_record({OperationId::generate(), scope, retired_id, 1}));
        CAP_CHECK(erased.empty());
        CAP_CHECK(store->close());
        store.reset();

        const auto expire = "UPDATE memory_records SET expires_at = recorded_at + 1 WHERE id = '" +
                            live_id.to_string() + "'";
        CAP_CHECK(execute_sql(options.path, expire.c_str()));
        store = take(SqliteMemoryStore::open(executor.value, options));
        const auto swept = take(store->sweep(MemorySweepOptions{}));
        CAP_CHECK(swept.expired_records_purged == 1);
        CAP_CHECK(erased == std::vector<EventId>{source});
        CAP_CHECK(store->close());
    }
}

void pending_scores_are_bounded_and_versioned() {
    using namespace std::chrono_literals;
    ExecutorOwner executor;
    Directory dir;
    SqliteMemoryStoreOptions options;
    options.path = dir.path / "scores.db";
    const auto runtime = RuntimeId::generate();
    const MemoryScope scope{MemoryScopeKind::Agent, "mira", runtime.to_string()};
    const auto partial = [](MemoryMutation row) {
        row.proposed.importance_assessment = MemoryImportanceAssessment{0.9F, {}};
        return row;
    };
    auto store = take(SqliteMemoryStore::open(executor.value, options));
    auto now = Timestamp::now().wall;
    auto renewed = partial(mutation(scope, 1, 0.5F, 64));
    auto expired = partial(mutation(scope, 2, 0.5F, 64));
    for (auto *item : {&renewed, &expired}) {
        item->proposed.recorded_at = item->proposed.validity.valid_from = now - 2h;
        item->proposed.expires_at = now - 1h;
        item->proposed.version = take(store->apply(*item)).new_version;
    }
    auto held =
        partial(mutation({MemoryScopeKind::Session, "held", runtime.to_string()}, 3, 0.5F, 64));
    take(store->apply(held));
    std::vector<MemoryId> expected{renewed.proposed.id};
    for (std::size_t i = 4; i < 148; ++i) {
        auto item = mutation(scope, i, 0.5F, i < 15 ? 8192 : 64);
        if (i < 15) {
            item = partial(item);
            expected.push_back(item.proposed.id);
        }
        take(store->apply(item));
    }
    CAP_CHECK(store->close());
    store.reset();
    // Age only the maintenance gate. Preserve event times and actual TTLs.
    const auto setup =
        "UPDATE memory_records SET updated_at=0;"
        "INSERT INTO memory_scope_holds(scope_key,reason,since) SELECT scope_key,'held',0"
        " FROM memory_records WHERE id='" +
        held.proposed.id.to_string() +
        "';INSERT INTO memory_recall_renewals SELECT id,version,recorded_at+7200000000000"
        " FROM memory_records WHERE id='" +
        renewed.proposed.id.to_string() +
        "';"
        "CREATE TRIGGER fail_score BEFORE UPDATE ON memory_versions WHEN OLD.record_id='" +
        expected[3].to_string() + "' BEGIN SELECT RAISE(ABORT,'interrupt score'); END;";
    CAP_CHECK(execute_sql(options.path, setup.c_str()));
    store = take(SqliteMemoryStore::open(executor.value, options));
    auto context = make_control_context();
    auto cancelled = context;
    cancelled.cancellation_requested = [] { return true; };
    CAP_CHECK(!store->pending_scores(runtime, {}, cancelled));
    CAP_CHECK(take(store->pending_scores(RuntimeId::generate(), {}, context)).records.empty());
    MemoryId after{};
    std::vector<MemoryRecord> pending;
    for (int pass = 0; pass < 8; ++pass) {
        auto page = take(store->pending_scores(runtime, after, context));
        std::size_t bytes = 0;
        for (const auto &row : page.records)
            bytes += row.statement.size();
        CAP_CHECK(page.records.size() <= 8 && bytes <= 32 * 1024);
        pending.insert(pending.end(), page.records.begin(), page.records.end());
        after = page.after;
        if (after.is_nil())
            break;
    }
    CAP_CHECK(after.is_nil() && pending.size() == expected.size());
    for (const auto id : expected)
        CAP_CHECK(std::ranges::count(pending, id, &MemoryRecord::id) == 1);
    const MemoryImportanceAssessment score{0.9F, 0.7F};
    CAP_CHECK(!store->finish_score(pending.front(), score, cancelled));
    auto timeout = context;
    timeout.deadline = std::chrono::steady_clock::now() - 1s;
    CAP_CHECK(!store->finish_score(pending.front(), score, timeout));
    CAP_CHECK(!store->finish_score(pending.front(), {0.1F, 0.7F}, context));
    CAP_CHECK(!take(store->finish_score(expired.proposed, score, context)));
    const auto interrupted = take(store->get(expected[3], scope)).value();
    CAP_CHECK(!store->finish_score(interrupted, score, context));
    CAP_CHECK(!take(store->get(interrupted.id, scope))->importance_assessment->complete());
    const auto original = take(store->get(renewed.proposed.id, scope)).value();
    CAP_CHECK(take(store->finish_score(original, score, context)));
    CAP_CHECK(!take(store->finish_score(original, score, context)));
    const auto record = take(store->get(original.id, scope)).value();
    CAP_CHECK(record.importance > 0.79F && record.importance < 0.81F);
    CAP_CHECK(record.version == original.version && record.expires_at == original.expires_at &&
              record.recorded_at == original.recorded_at &&
              record.statement == original.statement && record.provenance == original.provenance);
    // The renewed record must still be live, and scanning did not renew its expired sibling.
    CAP_CHECK(take(store->sweep({})).expired_records_purged == 1);
    CAP_CHECK(take(store->get(original.id, scope)));
    const auto changed = take(store->get(expected[1], scope)).value();
    auto edit = mutation(scope, 500, 0.5F);
    edit.type = MemoryMutationType::Update;
    edit.expected_version = changed.version;
    edit.target = changed.id;
    edit.proposed = changed;
    edit.proposed.statement = "new version";
    edit.evidence = changed.provenance;
    take(store->apply(edit));
    CAP_CHECK(!take(store->finish_score(changed, score, context)));
    const auto erased = take(store->get(expected[2], scope)).value();
    ErasureRequest request;
    request.record = erased.id;
    request.reason = "score test";
    take(store->erase(request));
    CAP_CHECK(!take(store->finish_score(erased, score, context)));
    CAP_CHECK(!take(store->get(erased.id, scope)));
    CAP_CHECK(store->close());
    store.reset();
    // Inspect both documents after releasing the exclusive store. Neither a
    // failed second UPDATE nor a successful score should split the two views.
    const auto inspect =
        "CREATE TEMP TABLE verify(ok INTEGER CHECK(ok=1));"
        "INSERT INTO verify SELECT count(*)=2 FROM memory_records r JOIN memory_versions v"
        " ON r.id=v.record_id AND r.version=v.version WHERE r.document=v.document"
        " AND r.updated_at=0 AND ((r.id='" +
        original.id.to_string() + "' AND json_extract(r.document,'$.importance')>0.79) OR (r.id='" +
        interrupted.id.to_string() + "' AND json_type(r.document,'$.importance') IS NULL));";
    CAP_CHECK(execute_sql(options.path, inspect.c_str()));
}

} // namespace
int main() {
    try {
        pending_scores_are_bounded_and_versioned();
        capacity_does_not_reclaim_before_hard_budget();
        rejected_write_preserves_small_store();
        capacity_order(false);
        capacity_order(true);
        capacity_stops_when_files_do_not_shrink();
        capacity_reclaims_low_importance_records();
        capacity_reports_blocked_when_all_candidates_are_held();
        capacity_reports_blocked_for_legacy_non_full_auto_vacuum();
        shared_source_is_reclaimed_only_after_all_records_expire();
        retired_records_do_not_protect_shared_source();
    } catch (const std::exception &e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
    std::cout << "[mira_m31_memory_capacity_test] " << checks << " checks, 0 failures\n";
    return 0;
}
