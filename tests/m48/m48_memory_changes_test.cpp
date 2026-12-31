#include "managed_fixture.hpp"

#include <mira/social_profile.hpp>
#include <sqlite3.h>

namespace {
using namespace mira;

JsonValue claim(std::string text, JsonValue::Array citations, std::string field, JsonValue about,
                JsonValue to = "") {
    return JsonValue::Object{
        {"kind", to == JsonValue{""} ? "social-attribute" : "social-relationship"},
        {"text", text},
        {"citations", std::move(citations)},
        {"subject", ""},
        {"value", ""},
        {"social",
         JsonValue::Object{
             {"field", field}, {"source", "self-reported"}, {"about", about}, {"to", to}}},
        {"importance", JsonValue::Object{{"uniqueness", 0.8}, {"mira_relevance", 0.8}}}};
}

// Freeze the input set before enabling the same production Record timer on restart.
int record_window(PublicDeployment &d) {
    const auto offset = std::filesystem::file_size(journal(d));
    d.config.memory_time_window = 1ms;
    d.config.memory_time_scan_interval = 50ms;
    auto service = ManagedConversation::open(d.config);
    MIRA_CHECK(service && wait_logged(d, "MiraAgentRoleMemoryTimeWindowRecorded", offset));
    MIRA_CHECK(service.value()->close(wait_limit()));
    d.config.memory_time_window = d.config.memory_time_scan_interval = 0ms;
    return 0;
}

std::string recalled(const ModelRequest &request) {
    std::string text;
    for (const auto &item : request.input)
        for (const auto &part : item.content)
            if (const auto *block = std::get_if<TextPart>(&part);
                block && block->text.starts_with("[recalled memory"))
                text += block->text;
    return text;
}

int social_changes() {
    PublicDeployment d;
    auto &outward = *d.script.outward;
    outward.script = {text_response("first"), text_response("second")};
    const std::string previous = "team amber713", current = "team cobalt713";
    const std::string old_edge = "mentorship active713", new_edge = "mentorship ended713";
    const std::string parallel = "colleague713";
    auto opened = ManagedConversation::open(d.config);
    MIRA_CHECK(opened);
    auto &service = *opened.value();
    const auto first = service.receive(
        {{d.chat, "a"}, previous + " " + old_edge + " " + parallel, {}}, wait_limit());
    MIRA_CHECK(completed(service, first));
    MIRA_CHECK(
        completed(service, service.receive({{d.other, "b"}, "Bob present", {}}, wait_limit())));
    MIRA_CHECK(service.close(wait_limit()));
    d.script.record_page = [&](const JsonValue::Array &events) -> JsonValue {
        JsonValue::Array evidence, people, rows;
        for (const auto &event : events) {
            const auto *person = event.find("data")->find("speaker");
            if (!person)
                continue;
            evidence.push_back(*event.find("index"));
            people.push_back(*person);
        }
        if (people.size() == 2) {
            rows.push_back(claim(previous, {evidence.front()}, "team", people[0]));
            rows.push_back(claim(old_edge, evidence, "mentors", people[0], people[1]));
            rows.push_back(claim(parallel, evidence, "works_with", people[0], people[1]));
        }
        return JsonValue::Object{{"memories", std::move(rows)}};
    };
    MIRA_CHECK(record_window(d) == 0);
    MemoryId original;
    SocialObjectKey alice, bob;
    {
        auto storage = ServiceStorage::open(d.config);
        MIRA_CHECK(storage);
        auto &store = storage.value();
        auto page = store.events->read({agent_role_session(store.runtime_id), {}, 4096});
        MIRA_CHECK(page);
        std::vector<SocialObjectKey> speakers;
        for (const auto &event : page.value().events)
            if (event.payload.type == "RoleMessageInjected") {
                auto speech = store.memory_config().service.resolve_speech(event);
                MIRA_CHECK(speech && speech.value());
                speakers.push_back(speech.value()->speaker);
            }
        MIRA_CHECK(speakers.size() == 2);
        alice = speakers[0];
        bob = speakers[1];
        MemoryQuery query;
        query.scopes = {social_relationship_scope({alice, bob}).value()};
        query.social_relationship_predicate = "mentors";
        query.max_sensitivity = Sensitivity::Sensitive;
        auto prior = store.memory->query(query);
        MIRA_CHECK(prior && prior.value().records.size() == 1);
        original = prior.value().records.front().id;
        MIRA_CHECK(store.close());
    }
    const auto context =
        context_asset_id_from_seed("mira.memory.recall|" + original.to_string() + "|1");
    outward.script.push_back(commitment_tool_call(
        "context_retain", to_json_string(JsonValue::Object{{"context_id", context.to_string()}})));
    outward.script.push_back(text_response("changed"));
    opened = ManagedConversation::open(d.config);
    MIRA_CHECK(opened);
    auto changed =
        opened.value()->receive({{d.chat, "a2"}, current + " " + new_edge, {}}, wait_limit());
    MIRA_CHECK(completed(*opened.value(), changed));
    MIRA_CHECK(opened.value()->close(wait_limit()));
    const auto initial = outward.recorded();
    MIRA_CHECK(initial.size() == 4 && receipt(initial.back()) && !receipt(initial.back())->failed);
    MIRA_CHECK(recalled(initial[2]).find(previous) != std::string::npos);
    MIRA_CHECK(recalled(initial[2]).find(old_edge) != std::string::npos);
    MIRA_CHECK(recalled(initial[2]).find(parallel) != std::string::npos);
    // Bob does not speak in this window. Only the previous exact edge can bind him.
    d.script.record_page = [&](const JsonValue::Array &events) -> JsonValue {
        JsonValue::Array rows;
        for (const auto &event : events) {
            const auto *data = event.find("data");
            const auto *prior = data->find("prior_assertions");
            if (!prior || !prior->as_array() ||
                to_json_string(*prior).find(previous) == std::string::npos)
                continue;
            const auto &speaker = *data->find("speaker");
            const JsonValue::Array citation{*event.find("index")};
            rows.push_back(claim(current, citation, "team", speaker));
            for (const auto &edge : *prior->as_array()) {
                if (!edge.find("predicate") || *edge.find("predicate") != JsonValue{"mentors"})
                    continue;
                rows.push_back(claim(new_edge, citation, "mentors", speaker, *edge.find("to")));
                rows.push_back(claim(new_edge, citation, "forged", speaker, *edge.find("to")));
                rows.push_back(
                    claim(new_edge, citation, "mentors", speaker, Id128::generate().to_string()));
                rows.push_back(claim(previous, citation, "team", speaker));
            }
        }
        return JsonValue::Object{{"memories", std::move(rows)}};
    };
    MIRA_CHECK(record_window(d) == 0);
    MemoryId updated;
    {
        auto storage = ServiceStorage::open(d.config);
        MIRA_CHECK(storage);
        auto &store = storage.value();
        MemoryQuery query;
        query.max_sensitivity = Sensitivity::Sensitive;
        query.scopes = {social_object_scope(alice).value()};
        query.social_relationship_direction = SocialRelationshipDirection::Either;
        query.social_relationship_latest_by_reporter = true;
        auto page = store.memory->query(query);
        MIRA_CHECK(page && page.value().records.size() == 2);
        for (const auto &row : page.value().records)
            if (row.statement == new_edge) {
                updated = row.id;
                MIRA_CHECK(row.provenance.size() == 1 && row.labels.size() == 1 &&
                           row.labels.front() == "prior-edge:" + original.to_string());
            }
        MIRA_CHECK(!updated.is_nil() && updated != original);
        query.social_read = SocialReadMode::History;
        MIRA_CHECK(!store.memory->query(query));
        MIRA_CHECK(store.close());
    }
    const auto lookup = [&](std::string key, std::string value, EventId source) {
        return commitment_tool_call("social_history",
                                    to_json_string(JsonValue::Object{
                                        {"input_reference", source.to_string()}, {key, value}}));
    };
    outward.script.push_back(lookup("field", "team", EventId{*changed.acceptance}));
    outward.script.push_back(
        lookup("relationship_id", updated.to_string(), EventId{*changed.acceptance}));
    outward.script.push_back(
        lookup("relationship_id", original.to_string(), EventId{*changed.acceptance}));
    outward.script.push_back(lookup("field", "team", EventId::generate()));
    outward.script.push_back(text_response("reviewed"));
    outward.script.push_back(text_response("bob"));
    outward.script.push_back(text_response("stranger"));
    opened = ManagedConversation::open(d.config);
    MIRA_CHECK(opened);
    for (const auto &message :
         std::vector<InboundMessage>{{{d.chat, "a3"}, "team", {}}, {{d.other, "b2"}, "team", {}}})
        MIRA_CHECK(completed(*opened.value(), opened.value()->receive(message, wait_limit())));
    const auto stranger = opened.value()->receive({{d.mail, "c"}, "team", {}}, wait_limit());
    MIRA_CHECK(completed(*opened.value(), stranger));
    MIRA_CHECK(opened.value()->close(wait_limit()));
    const auto calls = outward.recorded();
    MIRA_CHECK(calls.size() == 11);
    auto latest = recalled(calls[4]);
    MIRA_CHECK(latest.find(current) != std::string::npos &&
               latest.find(previous) == std::string::npos);
    MIRA_CHECK(latest.find(new_edge) != std::string::npos &&
               latest.find(old_edge) == std::string::npos);
    MIRA_CHECK(latest.find(parallel) != std::string::npos &&
               latest.find("forged") == std::string::npos);
    for (std::size_t i : {5U, 6U}) {
        const auto *result = receipt(calls[i]);
        MIRA_CHECK(result && !result->failed && result->result.find("historical"));
        const auto *entries = result->result.find("entries");
        MIRA_CHECK(entries && entries->as_array() && entries->as_array()->size() == 2);
        const auto &rows = *entries->as_array();
        MIRA_CHECK(*rows.front().find("statement") == JsonValue{i == 5 ? current : new_edge});
        MIRA_CHECK(*rows.back().find("statement") == JsonValue{i == 5 ? previous : old_edge});
        MIRA_CHECK(rows.front().find("source_event") && rows.back().find("valid_from_unix_nanos"));
    }
    MIRA_CHECK(receipt(calls[7]) && receipt(calls[7])->failed && receipt(calls[8]) &&
               receipt(calls[8])->failed);
    MIRA_CHECK(recalled(calls[9]).find("incoming") != std::string::npos &&
               recalled(calls[9]).find(current) == std::string::npos);
    MIRA_CHECK(recalled(calls[10]).find(new_edge) == std::string::npos);
    std::size_t compacted = 0;
    for (const auto &item : calls[9].input)
        for (const auto &part : item.content)
            if (const auto *result = std::get_if<ToolResultPart>(&part)) {
                MIRA_CHECK(!result->result.find("entries"));
                if (result->result.find("compacted") && result->result.find("historical"))
                    ++compacted;
            }
    MIRA_CHECK(compacted == 2);
    // Even with a valid input and a known current ID, the object must be an endpoint.
    outward.script.push_back(
        lookup("relationship_id", updated.to_string(), EventId{*stranger.acceptance}));
    outward.script.push_back(text_response("denied"));
    opened = ManagedConversation::open(d.config);
    MIRA_CHECK(opened &&
               completed(*opened.value(),
                         opened.value()->receive({{d.mail, "c2"}, "team", {}}, wait_limit())));
    MIRA_CHECK(opened.value()->close(wait_limit()));
    const auto denied = outward.recorded();
    MIRA_CHECK(denied.size() == 13 && receipt(denied.back()) && receipt(denied.back())->failed);
    MIRA_CHECK(recalled(denied.back()).find(new_edge) == std::string::npos);
    return 0;
}

// Inspect the renewal ledger only after releasing the service's exclusive handle.
bool renewals(const PublicDeployment &d, int expected) {
    const auto path = d.config.data_directory / d.config.agent_id.to_string() / "memory.db";
    sqlite3 *db = nullptr;
    sqlite3_stmt *statement = nullptr;
    const bool ok =
        sqlite3_open_v2(path.string().c_str(), &db, SQLITE_OPEN_READONLY, nullptr) == SQLITE_OK &&
        sqlite3_prepare_v2(db, "SELECT count(*) FROM memory_recall_renewals", -1, &statement,
                           nullptr) == SQLITE_OK &&
        sqlite3_step(statement) == SQLITE_ROW && sqlite3_column_int(statement, 0) == expected;
    sqlite3_finalize(statement);
    return sqlite3_close(db) == SQLITE_OK && ok;
}

int temporal_edges() {
    PublicDeployment d;
    auto storage = ServiceStorage::open(d.config);
    MIRA_CHECK(storage);
    auto &store = storage.value();
    const SocialEnvironmentKey environment{store.principal.tenant_id, d.config.agent_id};
    const SocialObjectKey a{environment, Id128::generate()}, b{environment, Id128::generate()};
    const auto now = std::chrono::system_clock::now();
    const auto write = [&](std::string predicate, std::string text, ValidityInterval validity,
                           std::chrono::system_clock::time_point recorded) {
        auto edge = make_social_relationship({a, b}, {predicate, SocialAttributeSource::Inferred},
                                             text, EventId::generate(), validity, recorded);
        MIRA_CHECK(edge);
        MemoryCandidate item;
        item.proposed = edge.value();
        item.proposed.expires_at = now + 24h;
        item.evidence = item.proposed.provenance;
        auto report = MemoryConsolidator{}.consolidate_candidates(
            *store.memory, {item}, item.proposed.scope, Timestamp::now());
        MIRA_CHECK(report && report.value().count_of(CandidateDisposition::Applied) == 1);
        return 0;
    };
    MIRA_CHECK(write("mentors", "current", {now - 2h, {}}, now - 1h) == 0);
    MIRA_CHECK(write("mentors", "late", {now - 4h, {}}, now - 1min) == 0);
    MIRA_CHECK(write("mentors", "future", {now + 1h, {}}, now) == 0);
    MIRA_CHECK(write("reports_to", "old", {now - 6h, {}}, now - 5h) == 0);
    MIRA_CHECK(write("reports_to", "ended", {now - 3h, now - 1h}, now - 2h) == 0);
    MemoryQuery query;
    query.scopes = {social_object_scope(b).value()};
    query.max_sensitivity = Sensitivity::Sensitive;
    query.social_relationship_direction = SocialRelationshipDirection::Incoming;
    query.social_relationship_latest_by_reporter = true;
    query.social_read = SocialReadMode::Context;
    const auto neighbor = query;
    auto incoming = store.memory->query(query);
    MIRA_CHECK(incoming && incoming.value().records.size() == 1 &&
               incoming.value().records.front().statement == "current");
    query.social_relationship_direction = SocialRelationshipDirection::Outgoing;
    auto wrong = store.memory->query(query);
    MIRA_CHECK(wrong && wrong.value().records.empty());
    query.social_relationship_direction.reset();
    query.social_relationship_latest_by_reporter = false;
    query.social_read = SocialReadMode::History;
    query.scopes = {social_relationship_scope({a, b}).value()};
    query.social_relationship_predicate = "reports_to";
    auto history = store.memory->query(query);
    MIRA_CHECK(history && history.value().records.size() == 2 &&
               history.value().records.front().statement == "ended");
    query.social_relationship_predicate = "mentors";
    history = store.memory->query(query);
    MIRA_CHECK(history && history.value().records.size() == 2 &&
               history.value().records.front().statement == "current");
    query.token_budget = 1;
    history = store.memory->query(query);
    MIRA_CHECK(history && history.value().records.empty() && history.value().quality.degraded);
    MIRA_CHECK(store.close() && renewals(d, 0));
    auto reopened = ServiceStorage::open(d.config);
    MIRA_CHECK(reopened);
    query = neighbor;
    query.social_read = SocialReadMode::Recall;
    incoming = reopened.value().memory->query(query);
    MIRA_CHECK(incoming && incoming.value().records.size() == 1);
    MIRA_CHECK(reopened.value().close() && renewals(d, 1));
    return 0;
}

// A rejected tap may be retried. The replacement input has no definite receipt.
class UncertainEnvironment final : public IEnvironment {
    adapters::simulator::SimulatorEnvironment simulator_;

  public:
    EnvironmentCapabilities capabilities() const override { return simulator_.capabilities(); }
    Result<Observation> observe(const ObservationRequest &request,
                                const OperationContext &context) override {
        return simulator_.observe(request, context);
    }
    Result<ExecutionReceipt> execute(const InputSequence &input,
                                     const OperationContext &) override {
        const bool rejected = input.events.front().kind == "tap";
        return ExecutionReceipt{rejected ? ExecutionStatus::Rejected : ExecutionStatus::Unknown,
                                !rejected, simulator_.environment_epoch(), "private receipt"};
    }
    Result<void> interrupt(const OperationContext &context) override {
        return simulator_.interrupt(context);
    }
};

enum class Scenario { Confirmed, Unconfirmed, RejectedThenUncertain };

int episodes(Scenario scenario) {
    const bool confirmed = scenario == Scenario::Confirmed;
    const bool uncertain = scenario == Scenario::RejectedThenUncertain;
    PublicDeployment d;
    if (uncertain)
        d.config.environment = std::make_shared<UncertainEnvironment>();
    auto &decision = *d.script.decision;
    decision.resolve_tool_names = true;
    d.script.outward->script = {send_message_call("decision", "private message 713"),
                                text_response("ok"), text_response("noted")};
    decision.script = {create_task_call("verify controls"), text_response("started")};
    d.script.task->script = {
        text_response(R"({"action":"tap","x":0.4,"y":0.6,"reason":"private rationale 713"})"),
        text_response(confirmed ? R"({"action":"done","effect_confirmed":true,"reason":"ok"})"
                                : R"({"action":"done","effect_confirmed":false,"reason":"no"})")};
    if (uncertain) {
        auto &script = d.script.task->script;
        script.insert(script.begin() + 1, text_response(R"({"action":"back","reason":"retry"})"));
    }
    auto opened = ManagedConversation::open(d.config);
    MIRA_CHECK(opened &&
               completed(*opened.value(), opened.value()->receive(d.first, wait_limit())));
    MIRA_CHECK(wait_logged(d, "MiraTaskAgentSettled") &&
               wait_logged(d, "mira.memory-agent.completed.v1"));
    MIRA_CHECK(opened.value()->close(wait_limit()));
    const auto offset = std::filesystem::file_size(journal(d));
    d.config.memory_time_window = 1ms;
    d.config.memory_time_scan_interval = 50ms;
    opened = ManagedConversation::open(d.config);
    MIRA_CHECK(opened && wait_logged(d, "MiraAgentRoleMemoryTimeWindowRecorded", offset));
    const auto end = wait_limit().deadline;
    while (!in_order(d, {"MiraAgentRoleMemoryTimeWindowRecorded",
                         "MiraAgentRoleMemoryTimeWindowRecorded"}) &&
           std::chrono::steady_clock::now() < end)
        std::this_thread::sleep_for(5ms);
    MIRA_CHECK(in_order(
        d, {"MiraAgentRoleMemoryTimeWindowRecorded", "MiraAgentRoleMemoryTimeWindowRecorded"}));
    MIRA_CHECK(opened.value()->close(wait_limit()));
    d.config.memory_time_window = d.config.memory_time_scan_interval = 0ms;
    {
        auto storage = ServiceStorage::open(d.config);
        MIRA_CHECK(storage);
        auto &store = storage.value();
        const MemoryScope scope{MemoryScopeKind::Agent, "mira", d.config.agent_id.to_string()};
        std::string text;
        auto sources = store.events->read_sources({"MiraTaskAgentSettled", store.runtime_id});
        MIRA_CHECK(sources && sources.value().sources.size() == 1);
        // Ordinary recall has a per-kind diversity cap. Check every source by its
        // durable identity, independently of ranking, then check actual recall below.
        for (const auto session :
             {agent_role_session(store.runtime_id), sources.value().sources.front().session}) {
            auto events = store.events->read({session, {}, 4096});
            MIRA_CHECK(events);
            for (const auto &event : events.value().events) {
                const auto seed = "mira.native.episode.v1|" + event.event_id.to_string();
                const MemoryId id{context_asset_id_from_seed(seed).value};
                auto row = store.memory->get(id, scope);
                MIRA_CHECK(row);
                if (!row.value())
                    continue;
                const auto &record = *row.value();
                text += record.statement + "\n";
                MIRA_CHECK(record.kind == MemoryKind::Episode && record.version == 1 &&
                           record.verification == MemoryVerification::Observed &&
                           record.provenance == std::vector{event.event_id});
                MIRA_CHECK(record.recorded_at == event.timestamp.wall &&
                           record.expires_at ==
                               memory_default_expiry(record.kind, record.recorded_at));
            }
        }
        for (const auto *marker :
             {"internal decision turn", "decision tool create_task succeeded",
              "internal message injected from outward to decision", "task decision tap",
              "input action prepared", "input action dispatch started"})
            MIRA_CHECK(text.find(marker) != std::string::npos);
        MIRA_CHECK((text.find("input action verification model confirmed") != std::string::npos) ==
                   confirmed);
        MIRA_CHECK((text.find("input action effect unconfirmed") != std::string::npos) !=
                   confirmed);
        MIRA_CHECK((text.find("task decision done") != std::string::npos) == confirmed);
        MIRA_CHECK(text.find(confirmed ? "task loop outcome Completed"
                                       : "task loop outcome Failed") != std::string::npos);
        const std::string marker = "input action prepared ";
        const auto first = text.substr(text.find(marker) + marker.size(), 32);
        const auto last = text.substr(text.rfind(marker) + marker.size(), 32);
        MIRA_CHECK(ActionId::parse(first) && ActionId::parse(last) &&
                   text.find("dispatch started " + first) != std::string::npos &&
                   text.find("dispatch started " + last) != std::string::npos &&
                   text.find((confirmed ? "verification model confirmed " : "effect unconfirmed ") +
                             last) != std::string::npos);
        if (uncertain) {
            MIRA_CHECK(first != last && text.find("task decision back") != std::string::npos &&
                       text.find("platform receipt rejected " + first) != std::string::npos &&
                       text.find("input action uncertain " + last) != std::string::npos &&
                       text.find("platform receipt completed") == std::string::npos);
        } else {
            MIRA_CHECK(first == last &&
                       text.find("platform receipt completed " + first) != std::string::npos);
        }
        MIRA_CHECK(text.find("private") == std::string::npos);
        MIRA_CHECK(store.close());
    }
    opened = ManagedConversation::open(d.config);
    MIRA_CHECK(opened &&
               completed(*opened.value(),
                         opened.value()->receive({{d.chat, "after"}, "internal platform", {}},
                                                 wait_limit())));
    MIRA_CHECK(opened.value()->close(wait_limit()));
    auto text = recalled(d.script.outward->recorded().back());
    MIRA_CHECK(text.find("internal decision turn") != std::string::npos &&
               text.find(uncertain
                             ? "input action platform receipt rejected"
                             : "input action platform receipt completed") != std::string::npos);
    return 0;
}
} // namespace
int main() {
    MIRA_CHECK(temporal_edges() == 0);
    MIRA_CHECK(social_changes() == 0);
    MIRA_CHECK(episodes(Scenario::Confirmed) == 0);
    MIRA_CHECK(episodes(Scenario::Unconfirmed) == 0);
    return episodes(Scenario::RejectedThenUncertain);
}
