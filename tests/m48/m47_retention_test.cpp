#include "managed_fixture.hpp"

#include <future>
#include <sqlite3.h>

namespace {
bool memory_sql(const PublicDeployment &d, const char *statement) {
    const auto path = d.config.data_directory / d.config.agent_id.to_string() / "memory.db";
    sqlite3 *db = nullptr;
    const bool ok = sqlite3_open(path.string().c_str(), &db) == SQLITE_OK &&
                    sqlite3_exec(db, statement, nullptr, nullptr, nullptr) == SQLITE_OK;
    return sqlite3_close(db) == SQLITE_OK && ok;
}
ModelResponse revisit_call(EventId input) {
    return commitment_tool_call(
        "send_message", to_json_string(JsonValue::Object{
                            {"recipient", "self"},
                            {"input_reference", input.to_string()},
                            {"send_at_unix_nanos", wall_nanos(Timestamp::now().wall + 1h)}}));
}

// Pause the real tool between reading the original and committing its schedule.
// A scan already past its log snapshot must defer too, even after the lock is free.
int register_during_cleanup(PublicDeployment &d, ServiceStorage &store, EventId input,
                            EventId injection) {
    auto &probe = *d.script.outward;
    probe.script.push_back(revisit_call(input));
    probe.script.push_back(text_response("scheduled"));
    probe.blocked = true;
    probe.entered = false;
    {
        auto agents = ServiceAgents::assemble(d.config, store);
        MIRA_CHECK(agents);
        auto &reader = agents.value().roles.loop.read_input;
        std::promise<void> entered, release;
        auto ready = entered.get_future();
        auto resume = release.get_future().share();
        std::atomic<bool> armed{false};
        reader = [&, read = reader](EventId id) {
            auto result = read(id);
            if (result && id == input && armed.exchange(false)) {
                entered.set_value();
                resume.wait_for(3s);
            }
            return result;
        };
        MiraRuntime runtime(d.config.executor, store.runtime_id);
        MIRA_CHECK(runtime.initialize(d.config.environment, 3s, store.principal));
        MIRA_CHECK(std::move(agents).value().configure(runtime));
        const auto offset = std::filesystem::file_size(journal(d));
        const auto next =
            store.receive(d.config, runtime, {{d.chat, "2"}, "remind me", {}}, wait_limit());
        MIRA_CHECK(next.acceptance && probe.wait_entered());
        bool deferred = false;
        auto operation = make_control_context();
        const auto interleave = [&](EventId) -> Result<bool> {
            armed = true;
            probe.release();
            if (ready.wait_for(3s) == std::future_status::ready) {
                const auto busy =
                    store.memory->expire_input(injection, input, make_control_context());
                deferred = busy && !busy.value();
            }
            release.set_value();
            if (!wait_logged(d, "MiraAgentRoleCheckpoint", offset))
                return service_error(ErrorCode::DeadlineExceeded, "schedule not committed");
            return false;
        };
        const auto raced =
            erase_memory_payloads(*store.events, *store.artifacts, std::span{&injection, 1},
                                  *store.revisit_fence, {operation, interleave, input});
        MIRA_CHECK(raced && raced.value().empty() && deferred);
        MIRA_CHECK(logged(journal(d), "MiraAgentMessageScheduled", offset));
        MIRA_CHECK(runtime.close_agent_role_runtime(3s) && runtime.finish_shutdown().clean);
    }
    MIRA_CHECK(store.close());
    auto reopened = ServiceStorage::open(d.config);
    MIRA_CHECK(reopened);
    const auto pending =
        reopened.value().memory->expire_input(injection, input, make_control_context());
    MIRA_CHECK(pending && !pending.value());
    MIRA_CHECK(reopened.value().role_config().loop.read_input(input));
    MIRA_CHECK(reopened.value().close());
    return 0;
}

MemoryMutation episode(const PublicDeployment &d, EventId source, bool expired) {
    MemoryMutation mutation;
    mutation.id = MutationId::generate();
    mutation.type = MemoryMutationType::Add;
    auto &record = mutation.proposed;
    record.scope = mutation.scope = {MemoryScopeKind::Agent, "mira", d.config.agent_id.to_string()};
    record.id = MemoryId::generate();
    record.kind = MemoryKind::Episode;
    record.statement = expired ? "first-source" : "sibling-source";
    record.recorded_at = Timestamp::now().wall - 2h;
    record.validity.valid_from = record.recorded_at;
    record.expires_at = record.recorded_at + (expired ? 1h : 4h);
    record.provenance = mutation.evidence = {source};
    record.verification = MemoryVerification::Observed;
    record.confidence = 0.9F;
    return mutation;
}

int periodic_retention_service() {
    PublicDeployment d;
    d.script.outward->script = {text_response("noted")};
    d.script.record_page = [](const JsonValue::Array &) {
        return JsonValue::Object{{"memories", JsonValue::Array{}}};
    };
    d.config.memory_time_window = 1ms;
    d.config.memory_time_scan_interval = 10ms;
    d.config.memory_retention_scan_interval = 10ms;
    d.config.unrecorded_input_retention = 1ms;

    auto opened = ManagedConversation::open(d.config);
    MIRA_CHECK(opened);
    auto &service = *opened.value();
    const auto received = service.receive(d.first, wait_limit());
    MIRA_CHECK(completed(service, received));
    MIRA_CHECK(wait_logged(d, "mira.memory-agent.completed.v1"));

    bool forgotten = false;
    const auto deadline = std::chrono::steady_clock::now() + 5s;
    while (std::chrono::steady_clock::now() < deadline) {
        auto inspected = service.inspect(d.first.input, wait_limit());
        if (!inspected && inspected.error().code == ErrorCode::NotFound) {
            forgotten = true;
            break;
        }
        std::this_thread::sleep_for(10ms);
    }
    MIRA_CHECK(forgotten && received.acceptance);
    // If erasure won, the tool must not create a dangling reminder.
    {
        std::lock_guard lock(d.script.outward->mutex);
        d.script.outward->script.push_back(revisit_call(EventId{*received.acceptance}));
        d.script.outward->script.push_back(text_response("unavailable"));
    }
    const auto next = service.receive({{d.chat, "2"}, "try again", {}}, wait_limit());
    MIRA_CHECK(completed(service, next));
    const auto calls = d.script.outward->recorded();
    MIRA_CHECK(calls.size() == 3 && receipt(calls.back()) && receipt(calls.back())->failed);
    MIRA_CHECK(request_text(calls[1]).find(d.first.text) == std::string::npos);
    MIRA_CHECK(!logged(journal(d), "MiraAgentMessageScheduled"));
    MIRA_CHECK(service.close(wait_limit()));
    return 0;
}

int expire_incoming(bool revisit) {
    PublicDeployment d;
    const HostRoute elsewhere{d.chat.source, d.chat.channel, "elsewhere"};
    d.config.routes.push_back(elsewhere);
    d.script.outward->blocked = revisit;
    d.script.outward->script = {text_response("noted"), text_response("noted")};
    const std::string prefix(5000, 'a');
    const InboundMessage first{{d.chat, "1"}, (revisit ? "old-tag" : "") + prefix + "old-tail", {}};
    const InboundMessage other{{d.other, "1"}, prefix + "live-tail", {}};
    auto opened = ManagedConversation::open(d.config);
    MIRA_CHECK(opened);
    const auto received = opened.value()->receive(first, wait_limit());
    if (revisit) {
        auto &probe = *d.script.outward;
        MIRA_CHECK(received.acceptance && probe.wait_entered());
        auto args = to_json_string(
            JsonValue::Object{{"recipient", "self"},
                              {"input_reference", received.acceptance->to_string()},
                              {"send_at_unix_nanos", wall_nanos(Timestamp::now().wall + 2s)}});
        {
            std::lock_guard lock(probe.mutex);
            probe.script.insert(probe.script.begin(), commitment_tool_call("send_message", args));
            probe.script.push_back(commitment_tool_call(
                "context_recall", to_json_string(JsonValue::Object{
                                      {"input_reference", received.acceptance->to_string()},
                                      {"offset_bytes", 5000}})));
            probe.script.push_back(text_response("revisited"));
        }
        probe.release();
    }
    MIRA_CHECK(completed(*opened.value(), received));
    const auto live = opened.value()->receive(other, wait_limit());
    MIRA_CHECK(completed(*opened.value(), live));
    MIRA_CHECK(opened.value()->close(wait_limit()));

    d.script.record_page = [](const JsonValue::Array &events) -> JsonValue {
        for (const auto &event : events) {
            if (!event.find("data")->find("speaker"))
                continue;
            JsonValue episode = JsonValue::Object{
                {"kind", "episode"},
                {"text", "ambermarker"},
                {"subject", ""},
                {"value", ""},
                {"citations", JsonValue::Array{*event.find("index")}},
                {"importance", JsonValue::Object{{"uniqueness", 0.9}, {"mira_relevance", 0.8}}}};
            return JsonValue::Object{{"memories", JsonValue::Array{episode}}};
        }
        return JsonValue::Object{{"memories", JsonValue::Array{}}};
    };
    d.config.memory_time_window = 1ms;
    d.config.memory_time_scan_interval = 50ms;
    opened = ManagedConversation::open(d.config);
    MIRA_CHECK(opened && wait_logged(d, "MiraAgentRoleMemoryTimeWindowRecorded"));
    MIRA_CHECK(opened.value()->close(wait_limit()) && d.script.memory_calls == 1);
    d.config.memory_time_window = d.config.memory_time_scan_interval = 0ms;
    MIRA_CHECK(memory_sql(d, "UPDATE memory_records SET expires_at=recorded_at+1 "
                             "WHERE statement='ambermarker'"));
    auto storage = ServiceStorage::open(d.config);
    MIRA_CHECK(storage);
    const auto accepted = storage.value().events->find(EventId{*received.acceptance});
    MIRA_CHECK(accepted && accepted.value());
    const auto ref = sensitive_json_artifact(parse_json(accepted.value()->payload.data).value());
    MIRA_CHECK(ref);
    const auto digest = ref->digest.to_string();
    const auto file = journal(d).parent_path().parent_path() / "artifacts" / "objects" /
                      digest.substr(0, 2) / digest.substr(2, 2) / digest;
    std::filesystem::rename(file, file.string() + ".hidden");
    const auto missing = storage.value().history(d.config, d.chat, "", wait_limit());
    std::filesystem::rename(file.string() + ".hidden", file);
    MIRA_CHECK(!missing && missing.error().code == ErrorCode::DataLoss);
    const auto swept = storage.value().memory->sweep({});
    MIRA_CHECK(swept && swept.value().expired_records_purged == 1);
    if (revisit) {
        MIRA_CHECK(storage.value().artifacts->open(*ref) && storage.value().close());
        const auto before = std::filesystem::file_size(journal(d));
        opened = ManagedConversation::open(d.config);
        MIRA_CHECK(opened && wait_logged(d, "MiraAgentRoleCheckpoint", before));
        MIRA_CHECK(opened.value()->close(wait_limit()));
        const auto requests = d.script.outward->recorded();
        MIRA_CHECK(requests.size() == 5);
        MIRA_CHECK(request_text(requests[3]).find(received.acceptance->to_string()) !=
                   std::string::npos);
        const auto *read = receipt(requests.back());
        MIRA_CHECK(read && !read->failed && read->result.find("content") &&
                   *read->result.find("content") == JsonValue{first.text.substr(5000)});
        storage = ServiceStorage::open(d.config);
        MIRA_CHECK(storage);
        auto retry = storage.value().memory->sweep({});
        MIRA_CHECK(retry && retry.value().expired_records_purged == 0);
    }
    const auto page =
        storage.value().events->read({agent_role_session(storage.value().runtime_id), {}, 4096});
    MIRA_CHECK(page);
    std::vector<bool> removed;
    int reminders = 0;
    for (const auto &event : page.value().events) {
        if (event.payload.type == "MiraAgentRoleCheckpoint")
            MIRA_CHECK(event.payload.data.find(std::string(48, 'a')) == std::string::npos &&
                       event.payload.data.find("old-tail") == std::string::npos);
        if (event.payload.type == "RoleMessageInjected")
            removed.push_back(event.payload.data.empty());
        if (event.payload.type == "MiraAgentReminderInjected") {
            ++reminders;
            auto data = parse_json(event.payload.data);
            const auto *detail = data ? data.value().find("detail") : nullptr;
            MIRA_CHECK(detail && !detail->find("text"));
            MIRA_CHECK(detail->find("input_reference") &&
                       *detail->find("input_reference") ==
                           JsonValue{received.acceptance->to_string()});
            MIRA_CHECK(detail->find("original_digest") &&
                       *detail->find("original_digest") == JsonValue{digest});
        }
    }
    MIRA_CHECK(reminders == (revisit ? 1 : 0));
    MIRA_CHECK((removed == std::vector<bool>{true, false}));
    auto pending = storage.value().pending_work();
    MIRA_CHECK(pending && pending.value().inputs.empty());
    MIRA_CHECK(!std::filesystem::exists(file));
    MIRA_CHECK(storage.value().artifacts->inspect_commit(*ref).value() ==
               FileArtifactCommitState::Erased);
    MIRA_CHECK(storage.value().close());

    const auto calls = d.script.inferred.load();
    opened = ManagedConversation::open(d.config);
    MIRA_CHECK(opened);
    auto &service = *opened.value();
    const auto history = service.history(d.chat, "", wait_limit());
    const auto kept = service.history(d.other, "", wait_limit());
    MIRA_CHECK(history && history.value().entries.empty());
    MIRA_CHECK(kept && kept.value().entries.size() == 1 &&
               kept.value().entries[0].find("live-tail") != std::string::npos &&
               completed(service, live));
    const auto inspected = service.inspect(first.input, wait_limit());
    const auto progress = service.progress(d.chat, *received.acceptance, wait_limit());
    MIRA_CHECK(!inspected && inspected.error().code == ErrorCode::NotFound);
    MIRA_CHECK(!progress && progress.error().code == ErrorCode::NotFound);
    const auto duplicate = service.receive(first, wait_limit());
    MIRA_CHECK(duplicate.state == IntakeState::Accepted &&
               duplicate.acceptance == received.acceptance);
    for (const auto &conflict : {InboundMessage{first.input, prefix + "new-tail", {}},
                                 InboundMessage{{elsewhere, "1"}, first.text, {}},
                                 InboundMessage{first.input, first.text, other.input}}) {
        const auto changed = service.receive(conflict, wait_limit());
        MIRA_CHECK(changed.state == IntakeState::Rejected && changed.reason &&
                   changed.reason->code == ErrorCode::AlreadyExists);
    }
    MIRA_CHECK(service.history(d.chat, "", wait_limit()).value().entries.empty());
    MIRA_CHECK(d.script.inferred == calls);
    MIRA_CHECK(completed(service, service.receive(d.second, wait_limit())));
    MIRA_CHECK(service.close(wait_limit()));
    const auto requests = d.script.outward->recorded();
    if (revisit) {
        const auto *read = receipt(requests.back());
        const JsonValue forgotten = JsonValue::Object{{"forgotten", true}};
        MIRA_CHECK(read && !read->failed && read->result == forgotten);
        // The next checkpoint must not try to read the placeholder as a new page.
        opened = ManagedConversation::open(d.config);
        MIRA_CHECK(opened && opened.value()->close(wait_limit()));
    }
    const auto next = request_text(requests.back());
    MIRA_CHECK(next.find("correction") != next.npos && next.find("old-tag") == next.npos);
    MIRA_CHECK(next.find(std::string(512, 'a')) != std::string::npos);
    return 0;
}

enum class Scenario { Ordinary, Interrupted, Unrelated, Selected, Register };
int input_retention(Scenario scenario) {
    PublicDeployment d;
    d.config.memory_time_window = d.config.memory_time_scan_interval = 0ms;
    d.config.memory_retention_scan_interval = 0ms;
    d.config.unrecorded_input_retention = 1ms;
    d.script.outward->script = {text_response("noted")};

    auto opened = ManagedConversation::open(d.config);
    MIRA_CHECK(opened);
    const auto received = opened.value()->receive(d.first, wait_limit());
    MIRA_CHECK(completed(*opened.value(), received));
    MIRA_CHECK(opened.value()->close(wait_limit()));

    auto storage = ServiceStorage::open(d.config);
    MIRA_CHECK(storage);
    auto &store = storage.value();
    const auto accepted = store.events->find(EventId{*received.acceptance});
    MIRA_CHECK(accepted && accepted.value());
    const auto original_json = parse_json(accepted.value()->payload.data);
    MIRA_CHECK(original_json);
    const auto original = sensitive_json_artifact(original_json.value());
    MIRA_CHECK(original);

    const auto page = store.events->read({agent_role_session(store.runtime_id), {}, 4096});
    MIRA_CHECK(page);
    std::optional<EventEnvelope> first_injection;
    for (const auto &event : page.value().events) {
        if (event.payload.type == "RoleMessageInjected" && !event.payload.data.empty()) {
            first_injection = event;
            break;
        }
    }
    MIRA_CHECK(first_injection && first_injection->task_id);

    // The first derived turn has completed Memory Agent Record. A second
    // resumed turn for the same accepted input is settled but still pending
    // Record, so the source must remain protected.
    AppendRequest first_recorded{
        EventId::generate(),
        store.runtime_id,
        first_injection->session_id,
        first_injection->task_id,
        {"mira.memory-agent.completed.v1",
         to_json_string(JsonValue::Object{
             {"mode", 1}, {"through_sequence", std::to_string(first_injection->session_sequence)}}),
         EventClass::State}};
    MIRA_CHECK(store.events->append(first_recorded));

    const auto first_id = first_injection->event_id;
    if (scenario == Scenario::Register)
        return register_during_cleanup(d, store, accepted.value()->event_id, first_id);
    const auto second_task = TaskId::generate();
    auto detail = parse_json(first_injection->payload.data);
    MIRA_CHECK(detail);
    auto run_detail = detail.value().find("detail");
    MIRA_CHECK(run_detail && run_detail->is_object());
    run_detail->set("run", "synthetic-resumed-run");
    detail.value().set("detail", *run_detail);
    AppendRequest duplicate{
        EventId::generate(),
        store.runtime_id,
        first_injection->session_id,
        second_task,
        {"RoleMessageInjected", to_json_string(detail.value()), EventClass::State}};
    const auto duplicate_receipt = store.events->append(duplicate);
    MIRA_CHECK(duplicate_receipt);
    std::vector<EventId> siblings{first_id, duplicate_receipt.value().event_id};
    auto through = duplicate_receipt.value().session_sequence;
    if (scenario == Scenario::Selected) {
        // This copy is never cited by a record, so it cannot enter the SQLite purge queue.
        duplicate.event_id = EventId::generate();
        const auto uncited = store.events->append(duplicate);
        MIRA_CHECK(uncited);
        siblings.push_back(uncited.value().event_id);
        through = uncited.value().session_sequence;
    }
    AppendRequest settled{EventId::generate(),
                          store.runtime_id,
                          first_injection->session_id,
                          second_task,
                          {"MiraAgentRoleLoopSettled",
                           to_json_string(JsonValue::Object{{"run", "synthetic-resumed-run"}}),
                           EventClass::State}};
    MIRA_CHECK(store.events->append(settled));

    std::this_thread::sleep_for(3ms);
    const auto second_id = duplicate_receipt.value().event_id;
    if (scenario == Scenario::Selected) {
        MIRA_CHECK(store.memory->apply(episode(d, first_id, true)));
        const auto purged = store.memory->sweep({});
        MIRA_CHECK(purged && purged.value().expired_records_purged == 1);
    }
    const auto first_pass = store.expire_unselected_inputs(1ms);
    MIRA_CHECK(first_pass && first_pass.value() == 0);
    MIRA_CHECK(store.artifacts->inspect_commit(*original).value() ==
               FileArtifactCommitState::Committed);
    const auto retained = store.events->find(duplicate_receipt.value().event_id);
    MIRA_CHECK(retained && retained.value() && !retained.value()->payload.data.empty());

    // Once the second Record completion arrives, both derived turns are
    // eligible and the accepted original can be erased in the same pass.
    AppendRequest second_recorded{EventId::generate(),
                                  store.runtime_id,
                                  first_injection->session_id,
                                  second_task,
                                  {"mira.memory-agent.completed.v1",
                                   to_json_string(JsonValue::Object{
                                       {"mode", 1}, {"through_sequence", std::to_string(through)}}),
                                   EventClass::State}};
    MIRA_CHECK(store.events->append(second_recorded));
    // Simulate a stop between the artifact tombstone and the event rewrite.
    // A different reason must not authorize erasure of the remaining evidence.
    if (scenario == Scenario::Interrupted || scenario == Scenario::Unrelated)
        MIRA_CHECK(store.artifacts->erase({original->id, scenario == Scenario::Interrupted
                                                             ? "mira.input.forgotten"
                                                             : "unrelated"}));
    if (scenario == Scenario::Interrupted || scenario == Scenario::Unrelated) {
        const auto late = store.memory->apply(episode(d, second_id, false));
        MIRA_CHECK(!late && late.error().code == (scenario == Scenario::Interrupted
                                                      ? ErrorCode::PermissionDenied
                                                      : ErrorCode::DataLoss));
    }
    if (scenario == Scenario::Selected) {
        MIRA_CHECK(store.memory->apply(episode(d, second_id, false)));
        MIRA_CHECK(store.memory->sweep({}));
        auto held = store.expire_unselected_inputs(1ms);
        MIRA_CHECK(held && held.value() == 0 && store.artifacts->open(*original));
        for (auto id : siblings) {
            const auto event = store.events->find(id);
            MIRA_CHECK(event && event.value() && !event.value()->payload.data.empty());
        }
    }
    MIRA_CHECK(store.close());
    if (scenario == Scenario::Selected)
        MIRA_CHECK(memory_sql(d, "UPDATE memory_records SET expires_at=recorded_at+1 "
                                 "WHERE statement='sibling-source'"));
    auto restart = ServiceStorage::open(d.config);
    MIRA_CHECK(restart);
    auto &reopened = restart.value();
    if (scenario == Scenario::Selected) {
        auto swept = reopened.memory->sweep({});
        MIRA_CHECK(swept && swept.value().expired_records_purged == 1);
        MIRA_CHECK(reopened.artifacts->inspect_commit(*original).value() ==
                   FileArtifactCommitState::Erased);
        for (auto id : siblings) {
            const auto event = reopened.events->find(id);
            MIRA_CHECK(event && event.value() && event.value()->payload.data.empty());
            const auto late = reopened.memory->apply(episode(d, id, false));
            MIRA_CHECK(!late && late.error().code == ErrorCode::PermissionDenied);
        }
        MIRA_CHECK(reopened.close());
        return 0;
    }
    SessionSequence cursor = 0;
    auto operation = make_control_context();
    operation.deadline = std::chrono::steady_clock::now();
    const auto late = reopened.expire_unselected_inputs(1ms, operation, &cursor);
    MIRA_CHECK(!late && late.error().code == ErrorCode::DeadlineExceeded && cursor == 0);

    // A concurrent receive can own the intake lock. The scan must still
    // enter its nested queries and honour cancellation before erasure.
    operation.deadline = wait_limit().deadline;
    int probes = 0;
    operation.cancellation_requested = [&] { return ++probes == 6; };
    std::unique_lock intake(*reopened.intake);
    auto scan = d.config.executor.submit_auto(
        [&] { return reopened.expire_unselected_inputs(1ms, operation, &cursor); });
    const auto status = scan.wait_for(1s);
    intake.unlock();
    const auto cancelled = scan.get();
    MIRA_CHECK(status == std::future_status::ready && cursor == 0);
    MIRA_CHECK(!cancelled && cancelled.error().code == ErrorCode::Cancelled);
    const auto prior = reopened.events->find(first_injection->event_id);
    MIRA_CHECK(prior && prior.value() && !prior.value()->payload.data.empty());
    const auto second_pass = reopened.expire_unselected_inputs(1ms, {}, &cursor);
    if (scenario == Scenario::Unrelated) {
        MIRA_CHECK(!second_pass && second_pass.error().code == ErrorCode::DataLoss);
        const auto kept = reopened.events->find(first_injection->event_id);
        MIRA_CHECK(kept && kept.value() && !kept.value()->payload.data.empty());
    } else {
        MIRA_CHECK(second_pass && second_pass.value() == 1);
        MIRA_CHECK(reopened.artifacts->inspect_commit(*original).value() ==
                   FileArtifactCommitState::Erased);
        for (const auto id : {first_injection->event_id, duplicate_receipt.value().event_id}) {
            const auto cleared = reopened.events->find(id);
            MIRA_CHECK(cleared && cleared.value() && cleared.value()->payload.data.empty());
        }
        const auto again = reopened.expire_unselected_inputs(1ms);
        MIRA_CHECK(again && again.value() == 0);
    }
    if (scenario == Scenario::Ordinary) {
        // Uninjected receipts still consume a page. A later tick must reach
        // the tail and wrap, even when nothing on the first page can expire.
        for (std::size_t i = 0; i < EventSliceQuery{}.limit; ++i) {
            AppendRequest request{EventId::generate(),
                                  reopened.runtime_id,
                                  first_injection->session_id,
                                  {},
                                  accepted.value()->payload};
            MIRA_CHECK(reopened.events->append(request));
        }
        std::this_thread::sleep_for(3ms);
        auto head = reopened.expire_unselected_inputs(1ms, {}, &cursor);
        MIRA_CHECK(head && head.value() == 0 && cursor > 0);
        auto tail = reopened.expire_unselected_inputs(1ms, {}, &cursor);
        MIRA_CHECK(tail && tail.value() == 0 && cursor == 0);
    }
    MIRA_CHECK(reopened.close());
    return 0;
}

} // namespace
int main() {
    MIRA_CHECK(periodic_retention_service() == 0);
    MIRA_CHECK(expire_incoming(false) == 0);
    MIRA_CHECK(expire_incoming(true) == 0);
    for (auto scenario : {Scenario::Ordinary, Scenario::Interrupted, Scenario::Unrelated,
                          Scenario::Selected, Scenario::Register})
        MIRA_CHECK(input_retention(scenario) == 0);
    return 0;
}
