#pragma once

#include "sqlite_memory_record_erasure.hpp"

namespace mira::storage::scope_erasure {

inline constexpr const char *schema =
    "CREATE TABLE IF NOT EXISTS memory_scope_erasure_ops("
    " operation_id TEXT PRIMARY KEY, scope_key TEXT NOT NULL,"
    " complete INTEGER NOT NULL DEFAULT 0 CHECK(complete IN (0, 1)),"
    " records INTEGER NOT NULL DEFAULT 0, versions INTEGER NOT NULL DEFAULT 0,"
    " fts INTEGER NOT NULL DEFAULT 0, embeddings INTEGER NOT NULL DEFAULT 0,"
    " artifacts INTEGER NOT NULL DEFAULT 0);"
    "CREATE UNIQUE INDEX IF NOT EXISTS memory_scope_erasure_pending_scope"
    " ON memory_scope_erasure_ops(scope_key) WHERE complete = 0;"
    "CREATE VIEW IF NOT EXISTS memory_pending_guarded_erasures AS"
    " SELECT scope_key FROM memory_record_erasure_ops WHERE complete = 0"
    " UNION ALL SELECT scope_key FROM memory_scope_erasure_ops WHERE complete = 0;";

inline Error unavailable_scope() {
    return make_memory_error(MemoryDomainCode::ScopeDenied, "scope erasure target unavailable");
}

inline Result<void> validate(const MemoryScopeErasureRequest &request) {
    if (request.operation.is_nil())
        return make_memory_error(MemoryDomainCode::InvalidRecord, "invalid scope erasure identity");
    const auto &scope = request.scope;
    const auto component = [](const std::string &value) {
        return !value.empty() && value.find('|') == std::string::npos &&
               value.find('\0') == std::string::npos;
    };
    if ((scope.kind != MemoryScopeKind::User && scope.kind != MemoryScopeKind::Session) ||
        !component(scope.subject_id) || !scope.tenant_id || !component(*scope.tenant_id))
        return unavailable_scope();
    MemoryQuery query;
    query.scopes = {scope};
    return query.validate();
}

inline Result<std::optional<MemoryScopeErasureReceipt>>
lookup(sqlite3 *db, const MemoryScopeErasureRequest &request, const std::string &scope_key) {
    Statement row(db, "SELECT scope_key, complete, records, versions, fts, embeddings, artifacts"
                      " FROM memory_scope_erasure_ops WHERE operation_id = ?1");
    const auto operation = request.operation.to_string();
    if (!row.valid() ||
        sqlite3_bind_text(row.get(), 1, operation.c_str(), -1, transient_copy()) != SQLITE_OK)
        return record_erasure::failure("scope erasure receipt read failed");
    const int step = sqlite3_step(row.get());
    if (step == SQLITE_DONE)
        return std::optional<MemoryScopeErasureReceipt>{};
    if (step != SQLITE_ROW)
        return record_erasure::failure("scope erasure receipt read failed");
    const auto *owner = reinterpret_cast<const char *>(sqlite3_column_text(row.get(), 0));
    if (!owner || scope_key != owner)
        return unavailable_scope();
    ErasureResult erasure;
    const bool complete = sqlite3_column_int(row.get(), 1) == 1;
    if (complete) {
        erasure.counts = {static_cast<std::size_t>(sqlite3_column_int64(row.get(), 2)),
                          static_cast<std::size_t>(sqlite3_column_int64(row.get(), 3)),
                          static_cast<std::size_t>(sqlite3_column_int64(row.get(), 4)),
                          static_cast<std::size_t>(sqlite3_column_int64(row.get(), 5)),
                          static_cast<std::size_t>(sqlite3_column_int64(row.get(), 6))};
    } else {
        erasure.status = ErasureStatus::Pending;
        erasure.held_scope = request.scope;
    }
    return std::optional{MemoryScopeErasureReceipt{request, std::move(erasure), complete}};
}

inline Result<void> insert_intent(sqlite3 *db, OperationId operation,
                                  const std::string &scope_key) {
    Statement row(db,
                  "INSERT INTO memory_scope_erasure_ops(operation_id, scope_key) VALUES(?1, ?2)");
    const auto id = operation.to_string();
    if (!row.valid() ||
        sqlite3_bind_text(row.get(), 1, id.c_str(), -1, transient_copy()) != SQLITE_OK ||
        sqlite3_bind_text(row.get(), 2, scope_key.c_str(), -1, transient_copy()) != SQLITE_OK ||
        sqlite3_step(row.get()) != SQLITE_DONE)
        return record_erasure::failure("scope erasure intent write failed");
    return {};
}

inline Result<void> complete(sqlite3 *db, OperationId operation, const ErasureCounts &counts) {
    Statement row(db, "UPDATE memory_scope_erasure_ops SET complete = 1, records = ?2,"
                      " versions = ?3, fts = ?4, embeddings = ?5, artifacts = ?6"
                      " WHERE operation_id = ?1 AND complete = 0");
    const auto id = operation.to_string();
    if (!row.valid() ||
        sqlite3_bind_text(row.get(), 1, id.c_str(), -1, transient_copy()) != SQLITE_OK ||
        sqlite3_bind_int64(row.get(), 2, static_cast<std::int64_t>(counts.records_removed)) !=
            SQLITE_OK ||
        sqlite3_bind_int64(row.get(), 3, static_cast<std::int64_t>(counts.versions_removed)) !=
            SQLITE_OK ||
        sqlite3_bind_int64(row.get(), 4, static_cast<std::int64_t>(counts.fts_entries_removed)) !=
            SQLITE_OK ||
        sqlite3_bind_int64(row.get(), 5, static_cast<std::int64_t>(counts.embeddings_removed)) !=
            SQLITE_OK ||
        sqlite3_bind_int64(row.get(), 6, static_cast<std::int64_t>(counts.artifacts_erased)) !=
            SQLITE_OK ||
        sqlite3_step(row.get()) != SQLITE_DONE || sqlite3_changes(db) != 1)
        return record_erasure::failure("scope erasure receipt write failed");
    return {};
}
} // namespace mira::storage::scope_erasure
