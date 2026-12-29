#pragma once

#include <mira/sqlite_goal_store.hpp>

#include <kairo/executor.hpp>
#include <sqlite3.h>

#include <cstdlib>
#include <utility>

namespace mira::testing {

inline constexpr const char *kDropContinuationColumns =
    "ALTER TABLE goal_dispatches DROP COLUMN source_session;"
    " ALTER TABLE goal_dispatches DROP COLUMN source_task;"
    " ALTER TABLE goal_dispatches DROP COLUMN verification_sequence;";

inline constexpr const char *kDropOccurrenceContinuation =
    "ALTER TABLE recurring_plans DROP COLUMN original_at;"
    "DROP TABLE delegation_decisions;"
    "ALTER TABLE recurring_occurrences DROP COLUMN source_session;"
    " ALTER TABLE recurring_occurrences DROP COLUMN source_task;"
    " ALTER TABLE recurring_occurrences DROP COLUMN verification_sequence;";

inline const std::string kDropOccurrenceRecovery =
    std::string(kDropOccurrenceContinuation) +
    " DROP TABLE goal_commitment_receipts;"
    " DROP INDEX recurring_occurrences_recovery;"
    " ALTER TABLE recurring_occurrences DROP COLUMN rebound_at;"
    " ALTER TABLE recurring_occurrences DROP COLUMN recovery_closed;";

struct GoalFixture final {
    GoalFixture(std::size_t total, std::size_t per_owner) {
        kairo::ExecutorConfig executor_options;
        executor_options.min_threads = 2;
        executor_options.max_threads = 2;
        if (!executor.initialize(executor_options))
            std::abort();
        root =
            std::filesystem::temp_directory_path() / ("mira-goal-" + Id128::generate().to_string());
        std::filesystem::create_directories(root);
        options.path = root / "goals.db";
        options.max_goals = total;
        options.max_pending_per_owner = per_owner;
    }

    ~GoalFixture() {
        store.reset();
        (void)executor.shutdown(true);
        std::error_code ignored;
        std::filesystem::remove_all(root, ignored);
    }

    bool reopen(GoalStoreAuthorizer authorize = {}) {
        if (store && !store->close())
            return false;
        store.reset();
        auto opened =
            authorize ? SqliteGoalStore::open_authorized(executor, options, std::move(authorize))
                      : SqliteGoalStore::open(executor, options);
        if (!opened)
            return false;
        store = std::move(opened).value();
        return true;
    }

    bool update_database(const std::string &sql) {
        if (store && !store->close())
            return false;
        store.reset();
        sqlite3 *raw = nullptr;
        const bool opened = sqlite3_open(options.path.string().c_str(), &raw) == SQLITE_OK;
        const bool changed =
            opened && sqlite3_exec(raw, sql.c_str(), nullptr, nullptr, nullptr) == SQLITE_OK;
        sqlite3_close(raw);
        return changed;
    }

    bool restore_legacy_occurrence_layout(const std::string &sql) {
        return update_database(std::string(kDropOccurrenceRecovery) +
                               " DROP INDEX recurring_occurrences_operation;"
                               " ALTER TABLE recurring_occurrences DROP COLUMN dispatch_operation;"
                               " ALTER TABLE recurring_occurrences DROP COLUMN dispatch_session;"
                               " ALTER TABLE recurring_occurrences DROP COLUMN dispatch_task;"
                               " ALTER TABLE recurring_occurrences DROP COLUMN dispatched_at;" +
                               sql);
    }

    kairo::Executor executor;
    std::filesystem::path root;
    SqliteGoalStoreOptions options;
    std::unique_ptr<SqliteGoalStore> store;
    const GoalOwner owner{TenantId::generate(), UserId::generate()};
    const GoalTime now =
        std::chrono::time_point_cast<std::chrono::milliseconds>(std::chrono::system_clock::now());
};

} // namespace mira::testing
