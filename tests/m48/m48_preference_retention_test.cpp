#include "managed_fixture.hpp"

#include <mira/social_profile.hpp>
#include <mira/sqlite_commitment_service.hpp>
#include <sqlite3.h>

namespace {
const std::string preference = "I prefer saffron713";
const std::string summary = "cuisine amber942";

bool sql(const PublicDeployment &d, const std::string &statement) {
    const auto path = journal(d).parent_path().parent_path() / "memory.db";
    sqlite3 *db = nullptr;
    const bool ok =
        sqlite3_open_v2(path.string().c_str(), &db, SQLITE_OPEN_READWRITE, nullptr) == SQLITE_OK &&
        sqlite3_exec(db, statement.c_str(), nullptr, nullptr, nullptr) == SQLITE_OK;
    return sqlite3_close(db) == SQLITE_OK && ok;
}

bool reached(SubagentProbe &probe, std::size_t count) {
    std::unique_lock lock(probe.mutex);
    return probe.cv.wait_for(lock, 5s, [&] { return probe.requests.size() >= count; });
}

JsonValue select_speech(const JsonValue::Array &events) {
    JsonValue::Array items;
    for (const auto &event : events) {
        const auto *speaker = event.find("data")->find("speaker");
        const auto *content = event.find("data")->find("content");
        if (!speaker || !content || !content->as_string() ||
            content->as_string()->find(preference) == std::string::npos)
            continue;
        JsonValue row = JsonValue::Object{
            {"kind", "episode"},
            {"text", summary},
            {"subject", ""},
            {"value", ""},
            {"citations", JsonValue::Array{*event.find("index")}},
            {"importance", JsonValue::Object{{"uniqueness", 0.9}, {"mira_relevance", 0.8}}}};
        items.push_back(row);
        row.set("kind", "social-attribute");
        row.set("text", preference);
        row.set("social", JsonValue::Object{{"field", "food"},
                                            {"source", "self-reported"},
                                            {"about", *speaker},
                                            {"to", ""}});
        items.push_back(row);
    }
    return JsonValue::Object{{"memories", std::move(items)}};
}

MemoryMutation add_episode(const MemoryScope &scope, EventId source, std::string text) {
    MemoryMutation add;
    add.id = MutationId::generate();
    add.type = MemoryMutationType::Add;
    add.scope = scope;
    auto &record = add.proposed;
    record.id = MemoryId::generate();
    record.scope = scope;
    record.kind = MemoryKind::Episode;
    record.statement = std::move(text);
    record.provenance = add.evidence = {source};
    record.verification = MemoryVerification::Observed;
    record.confidence = 0.9F;
    record.recorded_at = record.validity.valid_from = Timestamp::now().wall;
    return add;
}

// Recreate both durable prefixes in the same real control partition. Neither
// unfinished registration nor completed selection may be submitted as work.
int interrupted_cleanup(PublicDeployment &d, SessionId control) {
    std::vector<ArtifactDescriptor> refs;
    {
        auto opened = ServiceStorage::open(d.config);
        MIRA_CHECK(opened);
        auto &store = opened.value();
        for (const bool settled : {false, true}) {
            auto writer = store.artifacts->begin(
                {"application/json", ArtifactEncoding::Utf8, Sensitivity::Sensitive, {1, 0}});
            const auto payload = to_json_string(JsonValue::Object{
                {"copy", summary}, {"attempt", OperationId::generate().to_string()}});
            MIRA_CHECK(writer && writer.value().write(payload.data(), payload.size()));
            auto ref = store.artifacts->planned_descriptor(writer.value());
            MIRA_CHECK(ref);
            const auto append = [&](std::string type) {
                return store.events->append(
                    {EventId::generate(),
                     store.runtime_id,
                     control,
                     {},
                     {std::move(type), to_json_string(json_artifact_reference(ref.value())),
                      EventClass::Critical}});
            };
            MIRA_CHECK(append("mira.memory-agent.selection-prepared.v1"));
            MIRA_CHECK(store.artifacts->commit(writer.value()));
            if (settled) {
                MIRA_CHECK(append("mira.memory-agent.selected.v1"));
                MIRA_CHECK(append("mira.memory-agent.selection-settled.v1"));
            }
            refs.push_back(ref.value());
        }
        MIRA_CHECK(store.close());
    }
    const auto prior = d.script.inferred.load();
    for (int pass = 0; pass < 2; ++pass) {
        const auto offset = std::filesystem::file_size(journal(d));
        auto opened = ManagedConversation::open(d.config);
        MIRA_CHECK(opened && opened.value()->close(wait_limit()) && d.script.inferred == prior);
        MIRA_CHECK(logged(journal(d), "mira.memory-agent.selection-cleaned.v1", offset) ==
                   (pass == 0));
        auto storage = ServiceStorage::open(d.config);
        MIRA_CHECK(storage);
        for (const auto &ref : refs) {
            const auto state = storage.value().artifacts->inspect_commit(ref);
            MIRA_CHECK(state && state.value() == FileArtifactCommitState::Erased);
            MIRA_CHECK(!storage.value().artifacts->open(ref));
        }
        MIRA_CHECK(storage.value().close());
    }
    return 0;
}

// Fail only the summary write in the second run. Record still writes the
// social attribute, but the original selection then needs recovery on open.
int forget_preference(bool delayed, bool dependent = false) {
    const std::string reminder =
        dependent ? "order lunch using my food preference" : "remind me to order lunch";
    PublicDeployment d;
    auto &out = *d.script.outward;
    auto &decision = *d.script.decision;
    decision.resolve_tool_names = true;
    d.config.memory_retention_scan_interval = 0ms;
    const InboundMessage input{d.first.input, preference + ". Please " + reminder, {}};
    out.script = {send_message_call("decision", reminder), text_response("noted")};
    decision.script = {
        commitment_tool_call("commitment_create",
                             to_json_string(JsonValue::Object{
                                 {"title", reminder},
                                 {"due_at_unix_nanos", wall_nanos(Timestamp::now().wall + 1h)}})),
        commitment_tool_call("commitment_list", "{}"), text_response("saved")};
    int sent = 0;
    d.config.channel.send = [&](const HostRoute &route, std::string_view body,
                                const OperationContext &, const PublicationHandoff &handoff) {
        if (route != d.chat || body != "order lunch" || !handoff())
            return DeliveryState::NotSent;
        ++sent;
        return DeliveryState::Delivered;
    };
    auto opened = ManagedConversation::open(d.config);
    MIRA_CHECK(opened);
    const auto accepted = opened.value()->receive(input, wait_limit());
    MIRA_CHECK(completed(*opened.value(), accepted) && reached(decision, 3));
    MIRA_CHECK(opened.value()->close(wait_limit()));
    const auto choices = decision.recorded();
    auto *list = receipt(choices.back());
    MIRA_CHECK(list && list->result.find("commitments"));
    const auto *goals = list->result.find("commitments")->as_array();
    MIRA_CHECK(goals && goals->size() == 1);
    const auto &goal = goals->front();
    MIRA_CHECK(goal.find("id") && goal.find("revision") &&
               *goal.find("title") == JsonValue{reminder});

    if (delayed)
        MIRA_CHECK(
            sql(d, "CREATE TRIGGER reject_summary BEFORE INSERT ON memory_records "
                   "WHEN NEW.statement='cuisine amber942' BEGIN SELECT RAISE(ABORT,'test'); END"));
    d.script.record_page = select_speech;
    d.config.memory_time_window = 1ms;
    d.config.memory_time_scan_interval = 20ms;
    opened = ManagedConversation::open(d.config);
    MIRA_CHECK(opened && wait_logged(d, delayed ? "MiraAgentRoleMemoryTimeWindowFailed"
                                                : "MiraAgentRoleMemoryTimeWindowRecorded"));
    MIRA_CHECK(opened.value()->close(wait_limit()));
    d.config.memory_time_window = d.config.memory_time_scan_interval = 0ms;
    if (delayed)
        MIRA_CHECK(sql(d, "DROP TRIGGER reject_summary"));
    const MemoryScope agent{MemoryScopeKind::Agent, "mira", d.config.agent_id.to_string()};
    MemoryQuery episodes;
    episodes.scopes = {agent};
    episodes.exact_terms = {"amber942"};
    const auto embedder = EmbedderId::generate();
    const std::array<float, 2> vector{0.5F, 0.75F};
    const auto independent = add_episode(agent, EventId::generate(), "independent jade415");
    MemoryQuery food;
    food.social_attribute_field = "food";
    EventId injection;
    MemoryId episode;
    SessionId control;
    MemoryRecordErasureRequest forget;
    std::vector<ArtifactDescriptor> selections;
    {
        auto storage = ServiceStorage::open(d.config);
        MIRA_CHECK(storage);
        auto &store = storage.value();
        const auto page = store.events->read({agent_role_session(store.runtime_id), {}, 4096});
        MIRA_CHECK(page);
        for (const auto &event : page.value().events) {
            if (event.payload.type != "RoleMessageInjected")
                continue;
            const auto speech = store.memory_config().service.resolve_speech(event);
            MIRA_CHECK(speech);
            if (speech.value()) {
                injection = event.event_id;
                food.scopes = {social_object_scope(speech.value()->speaker).value()};
            }
        }
        MIRA_CHECK(!injection.is_nil());
        const auto rows = store.memory->query(food);
        MIRA_CHECK(rows && rows.value().records.size() == 1);
        const auto &profile = rows.value().records.front();
        MIRA_CHECK(profile.statement == preference && profile.provenance == std::vector{injection});
        forget = {OperationId::generate(), profile.scope, profile.id, profile.version};
        const auto derived = store.memory->query(episodes);
        MIRA_CHECK(derived && derived.value().records.size() == (delayed ? 0U : 1U));
        if (!delayed) {
            const auto &item = derived.value().records.front();
            MIRA_CHECK(item.provenance == profile.provenance && item.statement == summary);
            episode = item.id;
            // Seed an old projection directly. Episodes do not normally request embedding.
            MIRA_CHECK(store.memory->index_embedding(episode, embedder, vector));
        }
        MIRA_CHECK(store.memory->apply(independent));
        MIRA_CHECK(store.memory->index_embedding(independent.proposed.id, embedder, vector));
        const auto controls =
            store.events->read_sources({"mira.memory-agent.selected.v1", store.runtime_id});
        MIRA_CHECK(controls && controls.value().sources.size() == 1);
        control = controls.value().sources.front().session;
        auto log = store.events->read({control, 0, 4096});
        MIRA_CHECK(log);
        for (const auto &event : log.value().events) {
            if (event.payload.type == "mira.memory-agent.selected.v1") {
                auto ref = sensitive_json_artifact(parse_json(event.payload.data).value());
                MIRA_CHECK(ref);
                selections.push_back(*ref);
            }
        }
        MIRA_CHECK(!selections.empty());
        if (delayed)
            MIRA_CHECK(std::ranges::any_of(selections, [&](const auto &ref) {
                auto raw = store.artifacts->open(ref);
                if (!raw)
                    return false;
                const auto &bytes = raw.value().bytes();
                return std::string_view(reinterpret_cast<const char *>(bytes.data()), bytes.size())
                           .find(summary) != std::string_view::npos;
            }));
        MIRA_CHECK(store.close());
    }

    if (!delayed) {
        // Warm the working history and persist an explicit retain reference.
        const auto id =
            context_asset_id_from_seed("mira.memory.recall|" + episode.to_string() + "|1");
        out.script.push_back(commitment_tool_call("context_recall", R"({"query":"cuisine"})"));
        out.script.push_back(commitment_tool_call(
            "context_retain", to_json_string(JsonValue::Object{{"context_id", id.to_string()}})));
        out.script.push_back(text_response("remembered"));
        opened = ManagedConversation::open(d.config);
        MIRA_CHECK(opened);
        auto result = opened.value()->receive({{d.chat, "warm"}, "check", {}}, wait_limit());
        MIRA_CHECK(completed(*opened.value(), result) && opened.value()->close(wait_limit()));
        const auto requests = out.recorded();
        MIRA_CHECK(requests.size() == 5 && receipt(requests.back()) &&
                   !receipt(requests.back())->failed);
        MIRA_CHECK(request_text(requests.back()).find("amber942") != std::string::npos);
    }
    const auto before = out.recorded().size();
    const auto calls = d.script.memory_calls.load();
    const std::string rebuild = "INSERT INTO memory_fts(memory_fts) VALUES('rebuild')";
    if (!delayed)
        MIRA_CHECK(sql(d, rebuild));
    {
        auto storage = ServiceStorage::open(d.config);
        MIRA_CHECK(storage);
        auto &store = storage.value();
        auto stale = forget;
        ++stale.expected_version;
        MIRA_CHECK(!store.memory->erase_record(stale));
        MIRA_CHECK(store.inspect(d.config, input.input, wait_limit()));
        if (delayed) {
            // Keep the registration gate busy through SQLite commit. Source
            // publication must already be blocked before file redaction.
            std::unique_lock gate(store.revisit_fence->mutex);
            const auto pending = store.memory->erase_record(forget);
            MIRA_CHECK(pending && pending.value().erasure.status == ErasureStatus::Pending);
            MIRA_CHECK(store.events->find(injection).value()->payload.data.size() > 0);
            const auto late = store.memory->apply(add_episode(agent, injection, summary));
            MIRA_CHECK(!late && late.error().code == ErrorCode::PermissionDenied);
            gate.unlock();
            MIRA_CHECK(store.close());
        }
    }
    {
        auto storage = ServiceStorage::open(d.config);
        MIRA_CHECK(storage);
        auto &store = storage.value();
        if (delayed) {
            const auto entry = store.events->find(injection);
            MIRA_CHECK(entry && entry.value() && entry.value()->payload.data.empty());
        }
        const auto erased = store.memory->erase_record(forget);
        MIRA_CHECK(erased && erased.value().erasure.status == ErasureStatus::Complete &&
                   erased.value().idempotent_replay == delayed);
        const auto gone = store.inspect(d.config, input.input, wait_limit());
        MIRA_CHECK(!gone && gone.error().code == ErrorCode::NotFound);
        const auto event = store.events->find(injection);
        MIRA_CHECK(event && event.value() && event.value()->payload.data.empty());
        MIRA_CHECK(store.memory->query(food).value().records.empty());
        MIRA_CHECK(store.memory->query(episodes).value().records.empty());
        if (!delayed) {
            MIRA_CHECK(!store.memory->get(episode, agent).value());
            MIRA_CHECK(!store.memory->has_embedding(episode, embedder).value());
            MIRA_CHECK(!store.memory->index_embedding(episode, embedder, vector));
        }
        MIRA_CHECK(store.memory->clear_embeddings(embedder).value() == 1);
        MIRA_CHECK(store.close());
    }
    MIRA_CHECK(sql(d, rebuild));
    // Inspect the actual FTS5 posting lists and version documents offline,
    // including the positive control. An empty index is not a valid rebuild.
    MIRA_CHECK(sql(d, "CREATE TEMP TABLE verified(ok INTEGER CHECK(ok=1));"
                      "INSERT INTO verified SELECT "
                      "(SELECT count(*) FROM memory_fts WHERE memory_fts MATCH 'amber942')=0 AND "
                      "(SELECT count(*) FROM memory_fts WHERE memory_fts MATCH 'jade415')=1 AND "
                      "NOT EXISTS(SELECT 1 FROM memory_versions WHERE document LIKE '%amber942%' "
                      "OR document LIKE '%saffron713%') AND "
                      "NOT EXISTS(SELECT 1 FROM memory_input_withdrawals)"));
    out.script.push_back(commitment_tool_call("context_recall", R"({"query":"cuisine"})"));
    if (dependent) {
        // The controlled decision leaves the title and the requirement
        // intact. Only an empty recall can take this path.
        out.continuation = [](const ModelRequest &request) {
            const auto *tool = receipt(request);
            const auto *items = tool && !tool->failed ? tool->result.find("recalled") : nullptr;
            if (items && items->as_array() && items->as_array()->empty())
                return send_message_call("decision", "required food preference missing");
            return text_response("waiting");
        };
        decision.script.push_back(commitment_tool_call("commitment_list", "{}"));
    } else {
        out.script.push_back(commitment_tool_call(
            "publish_external",
            to_json_string(JsonValue::Object{{"destination", "room"},
                                             {"content", "order lunch"},
                                             {"commitment_id", *goal.find("id")},
                                             {"revision", *goal.find("revision")}})));
        out.script.push_back(send_message_call("decision", "lunch reminder delivered"));
        out.script.push_back(text_response("complete"));
        decision.script.push_back(commitment_tool_call(
            "commitment_fulfill",
            to_json_string(JsonValue::Object{{"id", *goal.find("id")},
                                             {"revision", *goal.find("revision")},
                                             {"notify", false}})));
    }
    decision.script.push_back(text_response(dependent ? "await clarification" : "done"));
    opened = ManagedConversation::open(d.config);
    MIRA_CHECK(opened && d.script.memory_calls == calls);
    auto history = opened.value()->history(d.chat, "", wait_limit());
    MIRA_CHECK(history && std::ranges::none_of(history.value().entries, [](const auto &line) {
                   return line.find("saffron713") != std::string::npos;
               }));
    auto next =
        opened.value()->receive({{d.chat, "later"}, "deliver the reminder", {}}, wait_limit());
    MIRA_CHECK(completed(*opened.value(), next) && reached(decision, 5));
    MIRA_CHECK(opened.value()->close(wait_limit()) && sent == (dependent ? 0 : 1));
    const auto after = out.recorded();
    MIRA_CHECK(after.size() == before + (dependent ? 3 : 4));
    const auto *answer = receipt(after[before + 1]);
    MIRA_CHECK(answer && !answer->failed && answer->result.find("recalled") &&
               *answer->result.find("recalled") == JsonValue{JsonValue::Array{}});
    for (std::size_t i = before; i < after.size(); ++i) {
        const auto text = to_json_string(model_request_to_json(after[i]));
        MIRA_CHECK(text.find("saffron713") == std::string::npos &&
                   text.find("amber942") == std::string::npos);
    }
    const auto settled = decision.recorded();
    MIRA_CHECK(receipt(settled.back()) && !receipt(settled.back())->failed);
    MIRA_CHECK(!logged(journal(d), "saffron713") && !logged(journal(d), "amber942"));
    {
        auto storage = ServiceStorage::open(d.config);
        MIRA_CHECK(storage);
        auto &store = storage.value();
        auto commitments = SqliteCommitmentService::for_deployment(*store.goals)(store.principal);
        auto current = commitments->list({});
        MIRA_CHECK(current);
        if (dependent) {
            MIRA_CHECK(current.value().size() == 1);
            const auto &item = current.value().front();
            MIRA_CHECK(item.title == reminder && item.state == CommitmentLifecycleState::Pending &&
                       item.revision == 1 && item.due_at);
            MIRA_CHECK(*goal.find("id") == JsonValue{item.id} &&
                       *goal.find("due_at_unix_nanos") == JsonValue{wall_nanos(*item.due_at)});
            MIRA_CHECK(request_text(settled.back()).find("required food preference missing") !=
                       std::string::npos);
            MIRA_CHECK(!logged(journal(d), "MiraExternalPublicationPrepared") &&
                       !logged(journal(d), "MiraGoalTaskStarted"));
        } else {
            MIRA_CHECK(std::ranges::none_of(current.value(), [](const auto &item) {
                return item.state == CommitmentLifecycleState::Pending;
            }));
        }
        for (const auto &ref : selections)
            MIRA_CHECK(store.artifacts->inspect_commit(ref).value() ==
                       FileArtifactCommitState::Erased);
        auto replay = store.memory->erase_record(forget);
        MIRA_CHECK(replay && replay.value().idempotent_replay);
        MIRA_CHECK(store.memory->query(food).value().records.empty());
        MIRA_CHECK(store.memory->query(episodes).value().records.empty());
        auto still = episodes;
        still.exact_terms = {"jade415"};
        MIRA_CHECK(store.memory->query(still).value().records.size() == 1);
        MIRA_CHECK(store.memory->index_embedding(independent.proposed.id, embedder, vector));
        auto late = store.memory->apply(add_episode(agent, injection, summary));
        MIRA_CHECK(!late && late.error().code == ErrorCode::PermissionDenied);
        MIRA_CHECK(store.close());
    }
    if (!dependent && !delayed)
        MIRA_CHECK(interrupted_cleanup(d, control) == 0);
    if (delayed) {
        // No continuing prohibition. Identical words under a new authenticated
        // input are independent evidence and must not revive the old claim ID.
        out.script.push_back(text_response("new evidence"));
        opened = ManagedConversation::open(d.config);
        MIRA_CHECK(opened);
        const auto fresh =
            opened.value()->receive({{d.chat, "new-evidence"}, preference, {}}, wait_limit());
        MIRA_CHECK(completed(*opened.value(), fresh) && opened.value()->close(wait_limit()));
        const auto offset = std::filesystem::file_size(journal(d));
        d.config.memory_time_window = 1ms;
        d.config.memory_time_scan_interval = 20ms;
        opened = ManagedConversation::open(d.config);
        MIRA_CHECK(opened && wait_logged(d, "MiraAgentRoleMemoryTimeWindowRecorded", offset));
        MIRA_CHECK(opened.value()->close(wait_limit()));
        auto storage = ServiceStorage::open(d.config);
        MIRA_CHECK(storage);
        auto &store = storage.value();
        const auto renewed = store.memory->query(food);
        MIRA_CHECK(renewed && renewed.value().records.size() == 1);
        const auto &value = renewed.value().records.front();
        MIRA_CHECK(value.statement == preference && value.id != forget.record &&
                   value.provenance.size() == 1 && value.provenance.front() != injection);
        MIRA_CHECK(!store.memory->get(forget.record, forget.scope).value());
        MIRA_CHECK(store.close());
    }
    return 0;
}
} // namespace
int main() {
    MIRA_CHECK(forget_preference(false) == 0);
    MIRA_CHECK(forget_preference(true) == 0);
    return forget_preference(false, true);
}
