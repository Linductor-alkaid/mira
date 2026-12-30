#include "../support/test.hpp"

#include <mira/sqlite_memory_store.hpp>

#include <chrono>
#include <filesystem>
#include <random>
#include <thread>

#include <kairo/executor.hpp>

namespace {

using namespace mira;
using namespace std::chrono_literals;

std::filesystem::path temp_dir() {
    static const auto dir = [] {
        auto path = std::filesystem::temp_directory_path() /
                    ("mira-b05-04-" + std::to_string(std::random_device{}()));
        std::filesystem::create_directories(path);
        return path;
    }();
    return dir;
}

MemoryScope scope(std::string subject) {
    MemoryScope value;
    value.kind = MemoryScopeKind::Environment;
    value.subject_id = std::move(subject);
    return value;
}

MemoryRecord expiring_record(const MemoryScope &owner, std::string statement) {
    const auto now = std::chrono::system_clock::now();
    MemoryRecord value;
    value.id = MemoryId::generate();
    value.scope = owner;
    value.kind = MemoryKind::EnvironmentFact;
    value.statement = std::move(statement);
    value.recorded_at = now - 2s;
    value.validity.valid_from = value.recorded_at;
    value.provenance = {EventId::generate()};
    value.verification = MemoryVerification::Verified;
    value.confidence = 0.9F;
    value.expires_at = now + 100ms;
    return value;
}

MemoryMutation add(const MemoryRecord &record) {
    MemoryMutation mutation;
    mutation.id = MutationId::generate();
    mutation.type = MemoryMutationType::Add;
    mutation.scope = record.scope;
    mutation.proposed = record;
    mutation.evidence = record.provenance;
    return mutation;
}

MemoryQueryResult query(const SqliteMemoryStore &store, const MemoryScope &owner,
                        std::size_t max_results = 32) {
    MemoryQuery request;
    request.scopes = {owner};
    request.max_results = max_results;
    auto result = store.query(request);
    if (!result)
        return {};
    return std::move(result).value();
}

int recall_renews_original_lifetime() {
    kairo::Executor executor;
    MIRA_CHECK(executor.initialize(kairo::ExecutorConfig{}));
    {
        SqliteMemoryStoreOptions options;
        options.path = temp_dir() / "renewal.db";
        auto store = SqliteMemoryStore::open(executor, options);
        MIRA_CHECK(store.has_value());

        const auto recalled_scope = scope("recalled");
        const auto untouched_scope = scope("untouched");
        MIRA_CHECK(store.value()->apply(add(expiring_record(recalled_scope, "renewed"))).has_value());
        MIRA_CHECK(store.value()->apply(add(expiring_record(untouched_scope, "expired"))).has_value());

        const auto first = query(*store.value(), recalled_scope);
        MIRA_CHECK(first.records.size() == 1);
        std::this_thread::sleep_for(180ms);

        // The original deadline has passed. The recalled record remains visible
        // because the complete original lifetime was restarted at recall time.
        const auto renewed = query(*store.value(), recalled_scope);
        MIRA_CHECK(renewed.records.size() == 1);
        const auto expired = query(*store.value(), untouched_scope);
        MIRA_CHECK(expired.records.empty());
        MIRA_CHECK(store.value()->close().has_value());
    }
    MIRA_CHECK(executor.shutdown(true) == kairo::ShutdownResult::Completed);
    return 0;
}

int only_returned_records_are_renewed() {
    kairo::Executor executor;
    MIRA_CHECK(executor.initialize(kairo::ExecutorConfig{}));
    {
        SqliteMemoryStoreOptions options;
        options.path = temp_dir() / "result-boundary.db";
        auto store = SqliteMemoryStore::open(executor, options);
        MIRA_CHECK(store.has_value());
        const auto owner = scope("result-boundary");
        MIRA_CHECK(store.value()->apply(add(expiring_record(owner, "first"))).has_value());
        MIRA_CHECK(store.value()->apply(add(expiring_record(owner, "second"))).has_value());

        const auto first = query(*store.value(), owner, 1);
        MIRA_CHECK(first.records.size() == 1);
        std::this_thread::sleep_for(180ms);

        // A candidate that lost the result limit was never recalled and must
        // not become visible merely because it shared the candidate scan.
        const auto after_expiry = query(*store.value(), owner);
        MIRA_CHECK(after_expiry.records.size() == 1);
        MIRA_CHECK(store.value()->close().has_value());
    }
    MIRA_CHECK(executor.shutdown(true) == kairo::ShutdownResult::Completed);
    return 0;
}

int sweep_uses_the_renewed_deadline() {
    kairo::Executor executor;
    MIRA_CHECK(executor.initialize(kairo::ExecutorConfig{}));
    {
        SqliteMemoryStoreOptions options;
        options.path = temp_dir() / "sweep.db";
        auto store = SqliteMemoryStore::open(executor, options);
        MIRA_CHECK(store.has_value());
        const auto recalled_scope = scope("sweep-recalled");
        const auto expired_scope = scope("sweep-expired");
        MIRA_CHECK(store.value()->apply(add(expiring_record(recalled_scope, "keep"))).has_value());
        MIRA_CHECK(store.value()->apply(add(expiring_record(expired_scope, "remove"))).has_value());
        MIRA_CHECK(query(*store.value(), recalled_scope).records.size() == 1);
        std::this_thread::sleep_for(180ms);

        MemorySweepOptions sweep;
        sweep.max_records = 8;
        auto result = store.value()->sweep(sweep);
        MIRA_CHECK(result.has_value());
        MIRA_CHECK(result.value().expired_records_purged == 1);
        MIRA_CHECK(query(*store.value(), recalled_scope).records.size() == 1);
        MIRA_CHECK(query(*store.value(), expired_scope).records.empty());
        MIRA_CHECK(store.value()->close().has_value());
    }
    MIRA_CHECK(executor.shutdown(true) == kairo::ShutdownResult::Completed);
    return 0;
}

} // namespace

int main() {
    int failures = 0;
    failures += recall_renews_original_lifetime();
    failures += only_returned_records_are_renewed();
    failures += sweep_uses_the_renewed_deadline();
    std::filesystem::remove_all(temp_dir());
    return failures == 0 ? 0 : 1;
}
