#include "managed_fixture.hpp"
#include <sqlite3.h>

namespace {
MemoryMutation filler(std::size_t index) {
    MemoryMutation add;
    add.id = MutationId::generate();
    add.type = MemoryMutationType::Add;
    add.scope = {MemoryScopeKind::Session, "pressure", std::nullopt};
    auto &r = add.proposed;
    r.id = MemoryId::generate();
    r.scope = add.scope;
    r.kind = MemoryKind::Episode;
    r.statement = std::to_string(index) + " " + std::string(8192, 'x');
    r.recorded_at = r.validity.valid_from = Timestamp::now().wall;
    r.confidence = 1.0F;
    r.importance = 0.7F;
    r.verification = MemoryVerification::Verified;
    r.provenance = add.evidence = {EventId::generate()};
    return add;
}

int check_measurements(ServiceStorage &store, std::uint64_t limit, std::string_view expected_block,
                       bool require_target) {
    const auto sessions =
        store.events->read_sources({"MiraMemoryCapacityMeasured", store.runtime_id});
    MIRA_CHECK(sessions && sessions.value().sources.size() == 1);
    auto events = store.events->read({sessions.value().sources.front().session, {}, 512});
    MIRA_CHECK(events);
    bool blocked = false, reached_target = false;
    for (const auto &event : events.value().events) {
        MIRA_CHECK(event.payload.type == "MiraMemoryCapacityMeasured");
        auto payload = parse_json(event.payload.data);
        MIRA_CHECK(payload);
        const auto number = [&](const char *key) {
            const auto *field = payload.value().find(key);
            return static_cast<std::uint64_t>(field ? field->as_integer().value_or(-1) : -1);
        };
        const auto bytes = number("bytes");
        MIRA_CHECK(number("database") + number("wal") + number("shm") + number("journal") == bytes);
        MIRA_CHECK(number("limit") == limit && number("target") == limit * 7 / 10);
        MIRA_CHECK(bytes <= number("peak") && number("peak") <= limit);
        const auto *reason = payload.value().find("reason");
        MIRA_CHECK(reason && reason->is_string());
        const auto *flag = payload.value().find("blocked");
        MIRA_CHECK(flag && *flag == JsonValue{!reason->as_string()->empty()});
        if (!reason->as_string()->empty()) {
            MIRA_CHECK(bytes > number("target"));
            blocked |= *reason->as_string() == expected_block;
        } else {
            MIRA_CHECK(bytes <= number("target"));
            reached_target |= number("purged") > 0;
        }
    }
    MIRA_CHECK(expected_block.empty() || blocked);
    MIRA_CHECK(!require_target || reached_target);
    return 0;
}

// Prime an isolated deployment offline. Only Record invoked by receive()
// writes memory between the two inspections of the committed delete order.
enum class Pressure { Normal, NoProgress, Protected };
int service_record_triggers_cleanup(Pressure pressure) {
    const bool interrupt = pressure == Pressure::NoProgress;
    const bool held = pressure == Pressure::Protected;
    PublicDeployment d;
    d.config.memory_retention_scan_interval = 0ms;
    auto near = filler(1), expired = filler(2), low = filler(3);
    const auto now = Timestamp::now().wall;
    for (auto *item : {&near, &expired}) {
        auto &r = item->proposed;
        r.recorded_at = r.validity.valid_from = now - 1h;
        r.importance = 1.0F;
    }
    expired.proposed.expires_at = now - 1min;
    near.proposed.expires_at = now + 5min;
    low.proposed.importance = 0.01F;
    {
        auto storage = ServiceStorage::open(d.config);
        MIRA_CHECK(storage);
        auto &store = storage.value();
        for (auto *item : {&near, &expired, &low})
            MIRA_CHECK(store.memory->apply(*item));
        for (std::size_t i = 4; i < 68; ++i) {
            auto row = filler(i);
            row.proposed.importance = 0.3F; // Ahead of small native entries.
            MIRA_CHECK(store.memory->apply(row));
        }
        MIRA_CHECK(store.close());
    }
    const auto path = journal(d).parent_path().parent_path() / "memory.db";
    {
        sqlite3 *raw = nullptr;
        MIRA_CHECK(sqlite3_open_v2(path.string().c_str(), &raw, SQLITE_OPEN_READWRITE, nullptr) ==
                   SQLITE_OK);
        const std::unique_ptr<sqlite3, decltype(&sqlite3_close)> db(raw, sqlite3_close);
        MIRA_CHECK(sqlite3_exec(raw,
                                "CREATE TABLE test_order(id TEXT);"
                                "CREATE TRIGGER audit_purge AFTER DELETE ON memory_records BEGIN "
                                "INSERT INTO test_order VALUES(OLD.id); END;",
                                nullptr, nullptr, nullptr) == SQLITE_OK);
        if (held)
            MIRA_CHECK(sqlite3_exec(raw,
                                    "INSERT INTO memory_scope_holds(scope_key,reason,since) "
                                    "SELECT scope_key,'S09',0 FROM memory_records LIMIT 1",
                                    nullptr, nullptr, nullptr) == SQLITE_OK);
        // Offset the first purge exactly once. This makes no-progress and
        // durable page recovery independent of SQLite leaf-page packing.
        if (interrupt)
            MIRA_CHECK(
                sqlite3_exec(
                    raw,
                    "CREATE TABLE test_padding(data BLOB);"
                    "CREATE TRIGGER no_savings AFTER INSERT ON test_order WHEN NEW.rowid=1 BEGIN "
                    "INSERT INTO test_padding VALUES(zeroblob(65536)); END;",
                    nullptr, nullptr, nullptr) == SQLITE_OK);
    }
    const auto original_limit = d.config.memory_bytes;
    d.config.memory_bytes = std::filesystem::file_size(path) + (held ? 72 : 384) * 1024;
    MIRA_CHECK(std::filesystem::file_size(path) > d.config.memory_bytes * 7 / 10);
    d.config.memory_time_window = 1ms;
    d.config.memory_time_scan_interval = 50ms;
    d.script.outward->script = {text_response("noted")};
    d.script.record_page = [](const JsonValue::Array &events) -> JsonValue {
        JsonValue::Array rows;
        for (const auto &event : events) {
            if (!event.find("data")->find("speaker"))
                continue;
            for (int i = 0; i < 16; ++i)
                rows.emplace_back(JsonValue::Object{
                    {"kind", "episode"},
                    {"text", "afterpressure" + std::to_string(i)},
                    {"subject", ""},
                    {"value", ""},
                    {"citations", JsonValue::Array{*event.find("index")}},
                    {"importance", JsonValue::Object{{"uniqueness", 1}, {"mira_relevance", 0.9}}}});
            break;
        }
        return JsonValue::Object{{"memories", std::move(rows)}};
    };
    auto opened = ManagedConversation::open(d.config);
    MIRA_CHECK(opened &&
               completed(*opened.value(), opened.value()->receive(d.first, wait_limit())));
    if (held) {
        MIRA_CHECK(wait_logged(d, "MiraAgentRoleMemoryTimeWindowFailed"));
        MIRA_CHECK(opened.value()->close(wait_limit()));
        MIRA_CHECK(!logged(journal(d), "mira.memory-agent.selection-settled.v1"));
        auto storage = ServiceStorage::open(d.config);
        MIRA_CHECK(storage);
        MIRA_CHECK(check_measurements(storage.value(), d.config.memory_bytes, "no eligible records",
                                      false) == 0);
        MIRA_CHECK(storage.value().close());
        // Restore space only. No new inbound message, unhold or second proposal.
        d.config.memory_bytes = original_limit;
        d.config.memory_time_window = 0ms;
        opened = ManagedConversation::open(d.config);
        MIRA_CHECK(opened);
    }
    MIRA_CHECK(wait_logged(d, interrupt || held ? "mira.memory-agent.selection-cleaned.v1"
                                                : "MiraAgentRoleMemoryTimeWindowRecorded"));
    MIRA_CHECK(opened.value()->close(wait_limit()));
    MIRA_CHECK(d.script.memory_calls == 1);
    MIRA_CHECK(logged(journal(d), "MiraAgentRoleMemoryTimeWindowFailed") == (interrupt || held));
    if (interrupt || held)
        MIRA_CHECK(in_order(
            d, {"mira.memory-agent.selected.v1", "MiraAgentRoleMemoryTimeWindowFailed",
                "mira.memory-agent.record-page.v1", "mira.memory-agent.selection-settled.v1",
                "mira.memory-agent.selection-cleaned.v1"}));
    {
        sqlite3 *raw = nullptr;
        MIRA_CHECK(sqlite3_open_v2(path.string().c_str(), &raw, SQLITE_OPEN_READONLY, nullptr) ==
                   SQLITE_OK);
        const std::unique_ptr<sqlite3, decltype(&sqlite3_close)> db(raw, sqlite3_close);
        sqlite3_stmt *counts = nullptr;
        MIRA_CHECK(sqlite3_prepare_v2(raw,
                                      "SELECT count(*),count(DISTINCT statement),max(version)"
                                      " FROM memory_records WHERE statement LIKE 'afterpressure%'",
                                      -1, &counts, nullptr) == SQLITE_OK);
        const std::unique_ptr<sqlite3_stmt, decltype(&sqlite3_finalize)> totals(counts,
                                                                                sqlite3_finalize);
        MIRA_CHECK(sqlite3_step(counts) == SQLITE_ROW && sqlite3_column_int(counts, 0) == 16 &&
                   sqlite3_column_int(counts, 1) == 16 && sqlite3_column_int(counts, 2) == 1);
        sqlite3_stmt *statement = nullptr;
        MIRA_CHECK(sqlite3_prepare_v2(raw, "SELECT id FROM test_order ORDER BY rowid LIMIT 2", -1,
                                      &statement, nullptr) == SQLITE_OK);
        const std::unique_ptr<sqlite3_stmt, decltype(&sqlite3_finalize)> rows(statement,
                                                                              sqlite3_finalize);
        if (held) {
            MIRA_CHECK(sqlite3_step(statement) == SQLITE_DONE);
            return 0;
        }
        for (auto *item : {&expired, &low}) {
            MIRA_CHECK(sqlite3_step(statement) == SQLITE_ROW);
            MIRA_CHECK(item->proposed.id.to_string() ==
                       reinterpret_cast<const char *>(sqlite3_column_text(statement, 0)));
        }
    }
    auto storage = ServiceStorage::open(d.config);
    MIRA_CHECK(storage);
    auto &store = storage.value();
    MIRA_CHECK(check_measurements(store, d.config.memory_bytes,
                                  interrupt ? "no file size progress" : "", true) == 0);
    MIRA_CHECK(store.memory->get(near.proposed.id, near.scope).value());
    MemoryQuery query;
    query.scopes = {{MemoryScopeKind::Agent, "mira", d.config.agent_id.to_string()}};
    query.exact_terms = {"afterpressure15"};
    const auto page = store.memory->query(query);
    MIRA_CHECK(page && page.value().records.size() == 1 &&
               page.value().records.front().importance == 0.95F);
    MIRA_CHECK(store.close());
    return 0;
}

int record_and_recall_under_pressure(bool missing, std::string tone) {
    PublicDeployment d;
    auto &out = *d.script.outward;
    d.config.memory_bytes = 2 * 1024 * 1024;
    d.config.memory_retention_scan_interval = 0ms;
    d.config.memory_time_window = 1ms;
    d.config.memory_time_scan_interval = 50ms;
    out.script = {text_response("noted")};
    d.script.record_page = [missing](const JsonValue::Array &events) -> JsonValue {
        JsonValue::Array rows;
        for (const auto &event : events) {
            if (!event.find("data")->find("speaker"))
                continue;
            JsonValue high =
                JsonValue::Object{{"kind", "episode"},
                                  {"text", "zircon513 keepindigo"},
                                  {"subject", ""},
                                  {"value", ""},
                                  {"citations", JsonValue::Array{*event.find("index")}}};
            auto low = high;
            low.set("text", "zircon513 discardpearl");
            low.set("importance", JsonValue::Object{{"uniqueness", 0}, {"mira_relevance", 0.1}});
            if (missing)
                high.set("importance", JsonValue::Object{{"uniqueness", 1}});
            else
                high.set("importance",
                         JsonValue::Object{{"uniqueness", 1}, {"mira_relevance", 0.8}});
            rows = {high, low};
            break;
        }
        return JsonValue::Object{{"memories", std::move(rows)}};
    };
    auto opened = ManagedConversation::open(d.config);
    MIRA_CHECK(opened);
    const InboundMessage input{d.first.input, std::move(tone), {}};
    MIRA_CHECK(completed(*opened.value(), opened.value()->receive(input, wait_limit())));
    // The fixture declines the score-only request by returning a non-score response.
    MIRA_CHECK(wait_logged(d, "MiraAgentRoleMemoryTimeWindowRecorded"));
    MIRA_CHECK(opened.value()->close(wait_limit()));
    MIRA_CHECK(d.script.memory_calls == (missing ? 2 : 1));
    MIRA_CHECK(!logged(journal(d), "keepindigo") && !logged(journal(d), "discardpearl"));
    MemoryRecord before;
    MemoryId low_id;
    d.config.memory_time_window = d.config.memory_time_scan_interval = 0ms;
    {
        auto storage = ServiceStorage::open(d.config);
        MIRA_CHECK(storage);
        auto &store = storage.value();
        const MemoryScope agent{MemoryScopeKind::Agent, "mira", d.config.agent_id.to_string()};
        MemoryQuery query;
        query.scopes = {agent};
        query.exact_terms = {"zircon513"};
        const auto page = store.memory->query(query);
        MIRA_CHECK(page && page.value().records.size() == 2);
        const auto &rows = page.value().records;
        const auto high = std::ranges::find(rows, "zircon513 keepindigo", &MemoryRecord::statement);
        const auto low =
            std::ranges::find(rows, "zircon513 discardpearl", &MemoryRecord::statement);
        MIRA_CHECK(high != rows.end() && low != rows.end() && !high->provenance.empty() &&
                   high->provenance == low->provenance);
        MIRA_CHECK(low->importance_assessment && low->importance == 0.05F);
        MIRA_CHECK(high->importance_assessment &&
                   high->importance_assessment->complete() != missing);
        const auto document = memory_record_to_json(*high);
        const auto *assessment = document.find("importance_assessment");
        MIRA_CHECK(assessment && assessment->find("version")->as_integer() == 1 &&
                   !assessment->find("mira_emotional_state"));
        if (missing)
            MIRA_CHECK(!document.find("importance"));
        else
            MIRA_CHECK(high->importance == 0.9F &&
                       high->importance_assessment->mira_relevance == 0.8F);
        before = *high;
        low_id = low->id;
        bool triggered = false;
        for (std::size_t i = 0; i < 100 && !triggered; ++i) {
            const auto write = store.memory->apply(filler(i));
            auto survivor = store.memory->get(low->id, agent);
            MIRA_CHECK(survivor);
            if (!write) {
                MIRA_CHECK(write.error().code == ErrorCode::ResourceExhausted);
                MIRA_CHECK(write.error().safe_message.find(missing ? "importance"
                                                                   : "no file size progress") !=
                           std::string::npos);
                triggered = true;
            }
            triggered |= !survivor.value();
            MIRA_CHECK(survivor.value().has_value() == (!triggered || missing));
        }
        const auto files = store.memory->capacity_snapshot();
        MIRA_CHECK(triggered && files &&
                   files.value().peak_admitted_file_bytes <= d.config.memory_bytes);
        MIRA_CHECK(store.memory->get(high->id, agent).value());
        MIRA_CHECK(store.close());
    }
    out.script.push_back(commitment_tool_call("context_recall", R"({"query":"zircon513"})"));
    out.script.push_back(text_response("recalled"));
    opened = ManagedConversation::open(d.config);
    MIRA_CHECK(opened &&
               completed(*opened.value(), opened.value()->receive(d.second, wait_limit())));
    MIRA_CHECK(opened.value()->close(wait_limit()));
    const auto requests = out.recorded();
    MIRA_CHECK(requests.size() == 3 && receipt(requests.back()));
    const auto recalled = to_json_string(receipt(requests.back())->result);
    MIRA_CHECK(recalled.find("keepindigo") != std::string::npos);
    MIRA_CHECK((recalled.find("discardpearl") != std::string::npos) == missing);
    MIRA_CHECK(d.script.memory_calls == (missing ? 2 : 1));
    if (!missing)
        return 0;

    // A rejected page must retry on the same service without another inbound
    // message. Cancel that retry while it is returning a valid late response.
    d.config.memory_time_scan_interval = 50ms;
    struct Attempt {
        std::chrono::steady_clock::time_point first;
        std::promise<std::chrono::steady_clock::duration> delay;
        std::atomic<bool> cancelled{};
    };
    auto attempt = std::make_shared<Attempt>();
    auto delay = attempt->delay.get_future();
    d.script.score_attempt = [attempt, &d](const OperationContext &context) {
        const auto now = std::chrono::steady_clock::now();
        if (d.script.memory_calls == 3) {
            attempt->first = now;
            return; // The default non-score response leaves the record pending.
        }
        d.script.memory_reply = R"({"scores":[{"row":0,"uniqueness":0.1,"mira_relevance":0.8}]})";
        attempt->delay.set_value(now - attempt->first);
        while (!context.cancelled_or_expired(Timestamp::now()) &&
               std::chrono::steady_clock::now() < now + 5s)
            std::this_thread::sleep_for(5ms);
        attempt->cancelled = context.cancelled();
    };
    opened = ManagedConversation::open(d.config);
    MIRA_CHECK(opened && wait_logged(d, "MiraMemoryScoreRetryFailed"));
    MIRA_CHECK(delay.wait_for(8s) == std::future_status::ready && delay.get() >= 5s);
    MIRA_CHECK(opened.value()->close(wait_limit()) && attempt->cancelled);
    MIRA_CHECK(d.script.memory_calls == 4);
    MIRA_CHECK(!logged(journal(d), "MiraMemoryScoresCompleted"));
    d.script.score_attempt = {};
    opened = ManagedConversation::open(d.config);
    MIRA_CHECK(opened && wait_logged(d, "MiraMemoryScoresCompleted"));
    MIRA_CHECK(opened.value()->close(wait_limit()) && d.script.memory_calls == 5);
    MIRA_CHECK(!logged(journal(d), "keepindigo") && !logged(journal(d), "discardpearl"));
    {
        auto storage = ServiceStorage::open(d.config);
        MIRA_CHECK(storage);
        auto &store = storage.value();
        MIRA_CHECK(check_measurements(store, d.config.memory_bytes,
                                      "importance assessment unavailable", false) == 0);
        const auto row = store.memory->get(before.id, before.scope);
        MIRA_CHECK(row && row.value());
        const auto &updated = *row.value();
        MIRA_CHECK(
            updated.version == before.version && updated.statement == before.statement &&
            updated.recorded_at == before.recorded_at && updated.expires_at == before.expires_at &&
            updated.provenance == before.provenance && updated.verification == before.verification);
        MIRA_CHECK(
            updated.importance_assessment && updated.importance_assessment->uniqueness == 1.0F &&
            updated.importance_assessment->mira_relevance == 0.8F && updated.importance == 0.9F);
        // Retry pressure with the original budget. A small first deletion
        // may legitimately report no file savings. Later writes must recover.
        bool recovered = false;
        for (std::size_t i = 200; i < 240; ++i) {
            auto write = store.memory->apply(filler(i));
            if (!write) {
                MIRA_CHECK(write.error().safe_message.find("no file size progress") !=
                           std::string::npos);
                continue;
            }
            if (!store.memory->get(low_id, before.scope).value() &&
                store.memory->capacity_snapshot().value().database_bytes <=
                    d.config.memory_bytes * 7 / 10) {
                recovered = true;
                break;
            }
        }
        MIRA_CHECK(recovered && store.memory->get(before.id, before.scope).value());
        MIRA_CHECK(check_measurements(store, d.config.memory_bytes,
                                      "importance assessment unavailable", true) == 0);
        MIRA_CHECK(store.close());
    }
    // Stale work is not run again; only the surviving sibling reaches the next model request.
    const auto count = d.script.memory_calls.load();
    out.script.push_back(commitment_tool_call("context_recall", R"({"query":"zircon513"})"));
    out.script.push_back(text_response("rechecked"));
    opened = ManagedConversation::open(d.config);
    MIRA_CHECK(opened && completed(*opened.value(),
                                   opened.value()->receive({{d.chat, "next"}, "look again", {}},
                                                           wait_limit())));
    MIRA_CHECK(opened.value()->close(wait_limit()) && d.script.memory_calls == count);
    const auto later = out.recorded();
    MIRA_CHECK(receipt(later.back()));
    const auto text = to_json_string(receipt(later.back())->result);
    MIRA_CHECK(text.find("keepindigo") != std::string::npos &&
               text.find("discardpearl") == std::string::npos);
    return 0;
}
} // namespace

int main() {
    MIRA_CHECK(service_record_triggers_cleanup(Pressure::Normal) == 0);
    MIRA_CHECK(service_record_triggers_cleanup(Pressure::NoProgress) == 0);
    MIRA_CHECK(service_record_triggers_cleanup(Pressure::Protected) == 0);
    MIRA_CHECK(record_and_recall_under_pressure(false, "Please note this.") == 0);
    MIRA_CHECK(record_and_recall_under_pressure(false, "Please note this!!!") == 0);
    return record_and_recall_under_pressure(true, "Please note this.");
}
