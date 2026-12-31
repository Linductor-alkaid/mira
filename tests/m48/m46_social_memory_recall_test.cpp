#include "deployment_fixture.hpp"

#include <mira/memory_consolidation.hpp>
#include <mira/social_profile.hpp>

namespace {
HostWait wait_limit() { return {std::chrono::steady_clock::now() + 5s, {}}; }

struct PublicDeployment final {
    Deployment deployment;
    DeploymentScript script;
    ServiceConfig &config = deployment.config;
    const HostRoute chat{"alice", "chat", "room"};
    const HostRoute unbound{"guest", "chat", "room"};

    PublicDeployment() {
        config.environment = std::make_shared<adapters::simulator::SimulatorEnvironment>();
        config.models = {scripted_entry("main", script)};
        config.routes = {chat, unbound};
        config.channel.authorized = [](const HostRoute &, HostAccess) { return true; };
        script.outward->resolve_tool_names = true;
    }
};

bool completed(ManagedConversation &service, const IntakeReceipt &receipt) {
    if (!receipt.acceptance || receipt.reason)
        return false;
    const auto wait = wait_limit();
    do {
        auto progress = service.progress(receipt.input.route, *receipt.acceptance, wait);
        if (!progress)
            return false;
        if (!progress.value().empty()) {
            const auto &work = progress.value().front();
            if (work.state != TaskState::Reasoning)
                return work.state == TaskState::Completed && work.visible_result.empty() &&
                       work.generation && work.work != *receipt.acceptance;
        }
        std::this_thread::sleep_for(5ms);
    } while (std::chrono::steady_clock::now() < wait.deadline);
    return false;
}

ModelResponse retain(MemoryId record) {
    const auto id = context_asset_id_from_seed("mira.memory.recall|" + record.to_string() + "|1");
    return commitment_tool_call("context_retain",
                                to_json_string(JsonValue::Object{{"context_id", id.to_string()}}));
}

int social_memory_is_recalled_in_the_external_turn() {
    PublicDeployment d;
    const auto environment = SocialEnvironmentKey{TenantId{d.config.agent_id}, d.config.agent_id};
    const auto object = SocialObjectKey{environment, Id128::generate()};
    const auto unrelated = SocialObjectKey{environment, Id128::generate()};
    const auto now = std::chrono::system_clock::now();
    const auto source = EventId::generate();
    const auto record = make_social_attribute(object, {"team", SocialAttributeSource::SelfReported},
                                              "cobalt", source, {now - 1h, {}}, now - 30min);
    // A late recording of an older fact is not the speaker's current team.
    const auto older = make_social_attribute(object, {"team", SocialAttributeSource::SelfReported},
                                             "amber", EventId::generate(), {now - 2h, {}}, now);
    const auto other =
        make_social_attribute(unrelated, {"team", SocialAttributeSource::SelfReported}, "quartz",
                              EventId::generate(), {now - 1h, {}}, now);
    const auto relationship = make_social_relationship(
        {object, unrelated}, {"mentors", SocialAttributeSource::Inferred},
        "Alice mentors Bob", EventId::generate(), {now - 1h, {}}, now - 20min);
    MIRA_CHECK(record && older && other && relationship);

    {
        auto storage = ServiceStorage::open(d.config);
        MIRA_CHECK(storage);
        const auto account_seed = to_json_string(JsonValue::Array{d.chat.channel, d.chat.source});
        const auto account = context_asset_id_from_seed(account_seed);
        MIRA_CHECK(storage.value().social->activate(object, {1, {"Alice"}}));
        MIRA_CHECK(storage.value().social->observe_account(
            environment, {"mira.intake", account.value}, source, object));
        for (const auto *value : {&record.value(), &older.value(), &other.value(),
                                  &relationship.value()}) {
            MemoryCandidate candidate;
            candidate.proposed = *value;
            candidate.evidence = value->provenance;
            const auto written = MemoryConsolidator{}.consolidate_candidates(
                *storage.value().memory, {std::move(candidate)}, value->scope, Timestamp::now());
            MIRA_CHECK(written && written.value().count_of(CandidateDisposition::Applied) == 1);
        }
        MIRA_CHECK(storage.value().close());
    }

    d.script.outward->script = {text_response("ack"), retain(record.value().id),
                                text_response("ack"), text_response("ok"), text_response("ok")};
    auto opened = ManagedConversation::open(d.config);
    MIRA_CHECK(opened);
    const InboundMessage guest{{d.unbound, "memory-0"}, "I am Alice. Which team?", {}};
    MIRA_CHECK(completed(*opened.value(), opened.value()->receive(guest, wait_limit())));
    const InboundMessage message{{d.chat, "memory-1"}, "What is my team?", {}};
    const auto accepted = opened.value()->receive(message, wait_limit());
    MIRA_CHECK(completed(*opened.value(), accepted));
    MIRA_CHECK(opened.value()->close(wait_limit()).value().state == CloseState::Closed);

    const auto requests = d.script.outward->recorded();
    MIRA_CHECK(requests.size() == 3);
    const auto first = request_text(requests.front());
    MIRA_CHECK(first.find("I am Alice. Which team?") != std::string::npos);
    MIRA_CHECK(first.find("[recalled memory") == std::string::npos);
    const auto text = request_text(requests[1]);
    MIRA_CHECK(text.find("I am Alice. Which team?") != std::string::npos);
    MIRA_CHECK(text.find("What is my team?") != std::string::npos);
    MIRA_CHECK(text.find("quartz") == std::string::npos);
    MIRA_CHECK(text.find("Alice mentors Bob") != std::string::npos);
    MIRA_CHECK(text.find("amber") == std::string::npos);
    constexpr std::string_view prefix = "[recalled memory v1|count=1]\n- ";
    std::size_t matches = 0, edges = 0;
    for (const auto &item : requests[1].input) {
        for (const auto &part : item.content) {
            const auto *block = std::get_if<TextPart>(&part);
            if (!block || !block->text.starts_with(prefix))
                continue;
            auto line = parse_json(block->text.substr(prefix.size()));
            if (!line)
                continue;
            const auto &attribute = line.value();
            if (const auto *predicate = attribute.find("predicate")) {
                MIRA_CHECK(*predicate == JsonValue{"mentors"} && attribute.find("direction") &&
                           *attribute.find("direction") == JsonValue{"outgoing"});
                MIRA_CHECK(attribute.find("relationship_id") &&
                           *attribute.find("relationship_id") ==
                               JsonValue{relationship.value().id.to_string()});
                ++edges;
                continue;
            }
            MIRA_CHECK(attribute.find("field") && *attribute.find("field") == JsonValue{"team"});
            MIRA_CHECK(attribute.find("statement") &&
                       *attribute.find("statement") == JsonValue{"cobalt"});
            MIRA_CHECK(attribute.find("source") &&
                       *attribute.find("source") == JsonValue{"self-reported"});
            MIRA_CHECK(attribute.find("input_reference") &&
                       *attribute.find("input_reference") ==
                           JsonValue{accepted.acceptance->to_string()});
            ++matches;
        }
    }
    MIRA_CHECK(matches == 1 && edges == 1);

    // An unrelated message cannot identify this speaker's team. Only the retained reference can.
    const auto unrelated_turn = [&](std::string key) {
        auto service = ManagedConversation::open(d.config);
        MIRA_CHECK(service);
        const InboundMessage input{{d.unbound, key}, "hello", {}};
        MIRA_CHECK(completed(*service.value(), service.value()->receive(input, wait_limit())));
        MIRA_CHECK(service.value()->close(wait_limit()).value().state == CloseState::Closed);
        return 0;
    };
    MIRA_CHECK(unrelated_turn("memory-2") == 0);
    const auto retained = request_text(d.script.outward->recorded().back());
    MIRA_CHECK(retained.find("cobalt") != std::string::npos);
    MIRA_CHECK(retained.find(accepted.acceptance->to_string()) != std::string::npos);
    {
        auto storage = ServiceStorage::open(d.config);
        MIRA_CHECK(storage);
        auto newer = make_social_attribute(object, {"team", SocialAttributeSource::SelfReported},
                                           "indigo", EventId::generate(), {now - 1min, {}}, now);
        MIRA_CHECK(newer);
        MemoryCandidate candidate;
        candidate.proposed = newer.value();
        candidate.evidence = newer.value().provenance;
        const auto written = MemoryConsolidator{}.consolidate_candidates(
            *storage.value().memory, {std::move(candidate)}, newer.value().scope, Timestamp::now());
        MIRA_CHECK(written && written.value().count_of(CandidateDisposition::Applied) == 1);
        const auto page = storage.value().events->read(
            {agent_role_session(storage.value().runtime_id), {}, 4096});
        MIRA_CHECK(page && !page.value().has_more);
        for (const auto &event : page.value().events)
            if (event.payload.type == "MiraAgentRoleCheckpoint")
                MIRA_CHECK(event.payload.data.find("cobalt") == std::string::npos);
        MIRA_CHECK(storage.value().close());
    }
    MIRA_CHECK(unrelated_turn("memory-3") == 0);
    const auto changed = request_text(d.script.outward->recorded().back());
    MIRA_CHECK(changed.find("cobalt") == std::string::npos);
    MIRA_CHECK(changed.find("indigo") == std::string::npos);
    return 0;
}

enum class RecallLifecycle { Online, Reopen, ReopenAfterSweep };

int retained_memory(RecallLifecycle mode) {
    PublicDeployment d;
    MemoryMutation add;
    add.id = MutationId::generate();
    add.scope = {MemoryScopeKind::Agent, "mira", d.config.agent_id.to_string()};
    auto &record = add.proposed;
    record.id = MemoryId::generate();
    record.scope = add.scope;
    record.statement = "inventory violet713";
    const bool online = mode == RecallLifecycle::Online;
    constexpr auto lifetime = 3s;
    record.recorded_at = std::chrono::system_clock::now() - (online ? 0h : 1h);
    record.validity.valid_from = record.recorded_at;
    record.expires_at = record.recorded_at + (online ? lifetime : 24h);
    record.provenance = add.evidence = {EventId::generate()};
    record.verification = MemoryVerification::Verified;
    record.confidence = 0.9F;
    {
        auto storage = ServiceStorage::open(d.config);
        MIRA_CHECK(storage && storage.value().memory->apply(add));
        MIRA_CHECK(storage.value().close());
    }
    auto &outward = *d.script.outward;
    outward.script = {commitment_tool_call("context_recall", R"({"query":"inventory"})"),
                      retain(record.id), text_response("ack"), text_response("ok"),
                      text_response("done")};
    std::unique_ptr<ManagedConversation> service;
    const auto turn = [&](std::string key) {
        if (!service) {
            auto opened = ManagedConversation::open(d.config);
            MIRA_CHECK(opened);
            service = std::move(opened).value();
        }
        const InboundMessage msg{{d.chat, key}, key == "a" ? "opening753" : "unrelated", {}};
        MIRA_CHECK(completed(*service, service->receive(msg, wait_limit())));
        if (!online) {
            MIRA_CHECK(service->close(wait_limit()).value().state == CloseState::Closed);
            service.reset();
        }
        return 0;
    };
    MIRA_CHECK(turn("a") == 0);
    const auto requests = outward.recorded();
    MIRA_CHECK(requests.size() == 3);
    MIRA_CHECK(request_text(requests.front()).find("violet713") == std::string::npos);
    const auto encoded = [](const ModelRequest &r) {
        return to_json_string(model_request_to_json(r));
    };
    MIRA_CHECK(encoded(requests[1]).find("violet713") != std::string::npos);
    MIRA_CHECK(encoded(requests[2]).find("retained") != std::string::npos);
    const auto sql = [&](std::string statement) {
        const auto path = d.config.data_directory / d.config.agent_id.to_string() / "memory.db";
        sqlite3 *db = nullptr;
        const bool ok =
            sqlite3_open(path.string().c_str(), &db) == SQLITE_OK &&
            sqlite3_exec(db, statement.c_str(), nullptr, nullptr, nullptr) == SQLITE_OK &&
            sqlite3_changes(db) == 1;
        return sqlite3_close(db) == SQLITE_OK && ok;
    };
    const auto key = "'" + record.id.to_string() + "'";
    if (!online)
        MIRA_CHECK(sql("UPDATE memory_recall_renewals SET last_recalled=(SELECT recorded_at FROM "
                       "memory_records WHERE id=record_id) WHERE record_id=" +
                       key));
    MIRA_CHECK(turn("b") == 0);
    MIRA_CHECK(request_text(outward.recorded().back()).find("violet713") != std::string::npos);
    if (online) {
        // The running service owns SQLite exclusively. Let the renewed record expire naturally.
        std::this_thread::sleep_for(lifetime);
    } else {
        MIRA_CHECK(sql("DELETE FROM memory_recall_renewals WHERE last_recalled=(SELECT recorded_at "
                       "FROM memory_records WHERE id=record_id) AND record_id=" +
                       key));
        MIRA_CHECK(sql("UPDATE memory_records SET expires_at=recorded_at+1 WHERE id=" + key));
    }
    if (mode == RecallLifecycle::ReopenAfterSweep) {
        auto storage = ServiceStorage::open(d.config);
        MIRA_CHECK(storage);
        auto swept = storage.value().memory->sweep({});
        MIRA_CHECK(swept && swept.value().expired_records_purged == 1);
        MIRA_CHECK(storage.value().close());
    }
    MIRA_CHECK(turn("c") == 0);
    if (service)
        MIRA_CHECK(service->close(wait_limit()).value().state == CloseState::Closed);
    const auto final_requests = outward.recorded();
    MIRA_CHECK(final_requests.size() == 5);
    const auto after = encoded(final_requests.back());
    MIRA_CHECK(after.find("opening753") != std::string::npos);
    MIRA_CHECK(after.find("violet713") == std::string::npos);
    // A mid-run retain also saves a checkpoint. The live tool feedback must
    // still carry the text until settlement, then keep only the same hit ID.
    const JsonValue *first_id = nullptr;
    for (std::size_t i = 1; i < final_requests.size(); ++i) {
        bool receipt_kept = false;
        for (const auto &item : final_requests[i].input) {
            for (const auto &part : item.content) {
                const auto *result = std::get_if<ToolResultPart>(&part);
                const auto *hits = result ? result->result.find("recalled") : nullptr;
                if (!hits)
                    continue;
                MIRA_CHECK(!result->failed && hits->as_array() && hits->as_array()->size() == 1);
                const auto &hit = hits->as_array()->front();
                const auto *id = hit.find("context_id");
                MIRA_CHECK(!receipt_kept && id && id->as_string());
                if (!first_id)
                    first_id = id;
                MIRA_CHECK(*id == *first_id);
                const auto *text = hit.find("text");
                if (i < requests.size())
                    MIRA_CHECK(text && text->as_string() &&
                               text->as_string()->find("violet713") != std::string::npos);
                else
                    MIRA_CHECK(!text);
                receipt_kept = true;
            }
        }
        MIRA_CHECK(receipt_kept);
    }
    auto storage = ServiceStorage::open(d.config);
    MIRA_CHECK(storage);
    auto &store = storage.value();
    const auto page = store.events->read({agent_role_session(store.runtime_id), {}, 4096});
    MIRA_CHECK(page && !page.value().has_more);
    bool checked = false;
    for (const auto &event : page.value().events) {
        if (event.payload.type == "MiraAgentRoleCheckpoint") {
            MIRA_CHECK(event.payload.data.find("violet713") == std::string::npos);
            checked = true;
        }
    }
    MIRA_CHECK(checked && store.close());
    return 0;
}

} // namespace

int main() {
    MIRA_CHECK(social_memory_is_recalled_in_the_external_turn() == 0);
    MIRA_CHECK(retained_memory(RecallLifecycle::Online) == 0);
    MIRA_CHECK(retained_memory(RecallLifecycle::ReopenAfterSweep) == 0);
    return retained_memory(RecallLifecycle::Reopen);
}
