#include "managed_fixture.hpp"
#include "support/m36_support.hpp"

#include <mira/memory_contracts.hpp>
#include <mira/social_profile.hpp>

#include <algorithm>
#include <span>
#include <string_view>

namespace {
using namespace mira;

MemoryMutation add_record(const MemoryScope &scope, MemoryKind kind, std::string statement,
                          MemoryVerification verification, bool self = false) {
    MemoryMutation mutation;
    mutation.id = MutationId::generate();
    mutation.scope = scope;
    mutation.type = MemoryMutationType::Add;
    auto &record = mutation.proposed;
    record.id = self ? self_memory_id(scope) : MemoryId::generate();
    record.scope = scope;
    record.kind = kind;
    record.statement = std::move(statement);
    record.recorded_at = Timestamp::now().wall;
    record.validity.valid_from = record.recorded_at;
    record.provenance = mutation.evidence = {EventId::generate()};
    record.verification = verification;
    record.confidence = 0.9F;
    record.sensitivity = Sensitivity::Sensitive;
    if (!self)
        record.expires_at = memory_default_expiry(kind, record.recorded_at);
    return mutation;
}

bool seed(const PublicDeployment &deployment, const std::vector<MemoryMutation> &mutations) {
    auto storage = ServiceStorage::open(deployment.config);
    if (!storage)
        return false;
    for (const auto &mutation : mutations)
        if (!storage.value().memory->apply(mutation))
            return false;
    return storage.value().close().has_value();
}

bool request_contains(const std::vector<ModelRequest> &requests, std::string_view value) {
    return std::ranges::any_of(requests, [&](const ModelRequest &request) {
        return request_text(request).find(value) != std::string::npos;
    });
}

int managed_entry_recalls_all_agent_kinds() {
    PublicDeployment deployment;
    const MemoryScope agent{MemoryScopeKind::Agent, "mira", deployment.config.agent_id.to_string()};
    const std::vector mutations{
        add_record(agent, MemoryKind::Preference, "Mira prefers blue713",
                   MemoryVerification::Observed, true),
        add_record(agent, MemoryKind::EnvironmentFact, "environment fact env713 first-input",
                   MemoryVerification::Observed),
        add_record(agent, MemoryKind::ApplicationFact, "application fact app713 first-input",
                   MemoryVerification::Observed),
        add_record(agent, MemoryKind::Episode, "episode fact episode713 first-input",
                   MemoryVerification::Unverified),
        add_record(agent, MemoryKind::Procedure, "procedure fact procedure713 first-input",
                   MemoryVerification::Unverified),
        add_record(agent, MemoryKind::RecoveryLesson, "recovery lesson recovery713 first-input",
                   MemoryVerification::Verified),
    };
    MIRA_CHECK(seed(deployment, mutations));

    deployment.script.outward->script = {text_response("ack")};
    auto opened = ManagedConversation::open(deployment.config);
    MIRA_CHECK(opened);
    const auto receipt = opened.value()->receive(deployment.first, wait_limit());
    MIRA_CHECK(completed(*opened.value(), receipt));
    MIRA_CHECK(opened.value()->close(wait_limit()));

    const auto requests = deployment.script.outward->recorded();
    for (const auto marker : {"env713", "app713", "episode713", "procedure713", "recovery713"})
        MIRA_CHECK(request_contains(requests, marker));
    // Preference self-memory is assembled by the role runtime as its current
    // self projection, not through the generic recall list.
    MIRA_CHECK(request_contains(requests, "Mira prefers blue713"));
    return 0;
}

int task_scope_is_available_through_unified_recall() {
    using namespace mira;
    mira::testing::MemoryAgentFixture fixture;
    const MemoryScope task{MemoryScopeKind::Task, "task-scope-713",
                           fixture.principal.tenant_id.to_string()};
    const auto mutation = add_record(task, MemoryKind::SkillHint, "skill hint skill713",
                                     MemoryVerification::Observed);
    MIRA_CHECK(fixture.memory->apply(mutation));
    fixture.start();
    const auto hits =
        fixture.service->recall_agent_context(fixture.principal, "skill713", std::span{&task, 1});
    MIRA_CHECK(hits && hits.value().size() == 1);
    MIRA_CHECK(hits.value().front().item.content.size() == 1);
    const auto *text = std::get_if<TextPart>(&hits.value().front().item.content.front());
    MIRA_CHECK(text && text->text.find("skill713") != std::string::npos);
    return 0;
}

enum class Competition { Count, Bytes, Tokens, InputSlots };

// Seed current reports in the production store. The two accounts use different
// search terms; a concatenated query would return both cross-account traps.
int seed_speakers(PublicDeployment &d, int peers, std::size_t padding) {
    auto storage = ServiceStorage::open(d.config);
    MIRA_CHECK(storage);
    auto &store = storage.value();
    const SocialEnvironmentKey environment{store.principal.tenant_id, d.config.agent_id};
    const SocialObjectKey alice{environment, Id128::generate()},
        bob{environment, Id128::generate()};
    const auto now = std::chrono::system_clock::now() - 1min;
    const auto write = [&](Result<MemoryRecord> record) {
        MIRA_CHECK(record);
        MemoryCandidate candidate;
        candidate.proposed = record.value();
        candidate.evidence = candidate.proposed.provenance;
        auto report = MemoryConsolidator{}.consolidate_candidates(
            *store.memory, {candidate}, candidate.proposed.scope, Timestamp::now());
        MIRA_CHECK(report && report.value().count_of(CandidateDisposition::Applied) == 1);
        return 0;
    };
    for (const auto &who : {alice, bob}) {
        const auto &route = who == alice ? d.chat : d.other;
        const auto account = context_asset_id_from_seed(
            to_json_string(JsonValue::Array{route.channel, route.source}));
        MIRA_CHECK(store.social->activate(who, {1, {route.source}}));
        MIRA_CHECK(store.social->observe_account(environment, {"mira.intake", account.value},
                                                 EventId::generate(), who));
        for (const std::string field : {"team", "city"}) {
            const auto statement = who == alice ? (field == "team" ? "cobalt743" : "trap743")
                                                : (field == "city" ? "oslo743" : "trap743");
            MIRA_CHECK(
                write(make_social_attribute(who, {field, SocialAttributeSource::SelfReported},
                                            statement, EventId::generate(), {now, {}}, now)) == 0);
        }
        for (int i = 1; i <= peers; ++i) {
            const auto at = now - std::chrono::seconds(i);
            const auto statement = std::string(who == alice ? "left743-" : "right743-") +
                                   std::to_string(i) + " " +
                                   std::string(i == peers ? 0 : padding, '"');
            MIRA_CHECK(
                write(make_social_relationship({who, {environment, Id128::generate()}},
                                               {"colleague", SocialAttributeSource::Inferred},
                                               statement, EventId::generate(), {at, {}}, at)) == 0);
        }
    }
    MIRA_CHECK(
        write(make_social_relationship({alice, bob}, {"mentors", SocialAttributeSource::Inferred},
                                       "link743", EventId::generate(), {now, {}}, now)) == 0);
    MIRA_CHECK(store.close());
    return 0;
}

std::vector<std::string> projections(const ModelRequest &request) {
    std::vector<std::string> blocks;
    for (const auto &item : request.input)
        for (const auto &part : item.content)
            if (const auto *text = std::get_if<TextPart>(&part);
                text && (text->text.starts_with("[recalled memory") ||
                         text->text.starts_with("[Mira self]") ||
                         text->text.starts_with("[recalled goal snapshot]")))
                blocks.push_back(text->text);
    return blocks;
}

int competition(Competition mode) {
    PublicDeployment d;
    auto &limits = d.script.profile.capabilities.limits;
    if (mode == Competition::Tokens)
        limits.max_context_tokens = 40000;
    if (mode == Competition::InputSlots)
        limits.max_input_items = 17;
    const int peers = mode == Competition::Count ? 31 : mode == Competition::Bytes ? 15 : 18;
    const auto padding = mode == Competition::Bytes    ? 960U
                         : mode == Competition::Tokens ? 540U
                                                       : 0U;
    const MemoryScope agent{MemoryScopeKind::Agent, "mira", d.config.agent_id.to_string()};
    const auto saved = add_record(agent, MemoryKind::Episode, "archive743 retained743",
                                  MemoryVerification::Observed);
    MIRA_CHECK(seed(d, {saved,
                        add_record(agent, MemoryKind::Preference, "self743",
                                   MemoryVerification::Observed, true),
                        add_record(agent, MemoryKind::Episode, "opening743 stale743",
                                   MemoryVerification::Observed),
                        add_record(agent, MemoryKind::EnvironmentFact, "atlas743 world743",
                                   MemoryVerification::Observed),
                        add_record(agent, MemoryKind::Procedure, "harbor743 method743",
                                   MemoryVerification::Unverified)}));
    MIRA_CHECK(seed_speakers(d, peers, padding) == 0);
    const auto id =
        context_asset_id_from_seed("mira.memory.recall|" + saved.proposed.id.to_string() + "|1");
    auto &out = *d.script.outward;
    out.script = {commitment_tool_call("context_retain", to_json_string(JsonValue::Object{
                                                             {"context_id", id.to_string()}})),
                  text_response("retained"), text_response("opening answer"),
                  text_response("batch answer"), text_response("next answer")};
    auto opened = ManagedConversation::open(d.config);
    MIRA_CHECK(opened && completed(*opened.value(),
                                   opened.value()->receive({{d.mail, "save"}, "archive743", {}},
                                                           wait_limit())));
    MIRA_CHECK(opened.value()->close(wait_limit()));
    const auto previous = out.recorded();
    MIRA_CHECK(previous.size() == 2 && receipt(previous.back()) &&
               !receipt(previous.back())->failed);

    // Hold inference, not intake. Both authenticated accounts and a repeated
    // match now reach the same next turn through open + receive.
    out.blocked = true;
    out.entered = false;
    opened = ManagedConversation::open(d.config);
    MIRA_CHECK(opened);
    auto &service = *opened.value();
    const auto first = service.receive({{d.mail, "start"}, "opening743", {}}, wait_limit());
    MIRA_CHECK(first.acceptance && out.wait_entered());
    const auto left = service.receive({{d.chat, "a"}, "team atlas743", {}}, wait_limit());
    const auto right = service.receive({{d.other, "b"}, "city harbor743", {}}, wait_limit());
    const auto again =
        service.receive({{d.chat, "a2"}, "team atlas743 again743", {}}, wait_limit());
    out.release();
    MIRA_CHECK(completed(service, first) && completed(service, left) && completed(service, right) &&
               completed(service, again));
    MIRA_CHECK(
        completed(service, service.receive({{d.mail, "next"}, "unrelated743", {}}, wait_limit())));
    MIRA_CHECK(service.close(wait_limit()));
    const auto requests = out.recorded();
    MIRA_CHECK(requests.size() == 5 &&
               request_text(requests[2]).find("stale743") != std::string::npos);
    const auto &batch = requests[3];
    const auto text = request_text(batch);
    MIRA_CHECK(text.find("opening743") < text.find("team atlas743") &&
               text.find("team atlas743") < text.find("city harbor743") &&
               text.find("city harbor743") < text.find("again743") &&
               text.find("again743") != std::string::npos);
    MIRA_CHECK(text.find("stale743") == std::string::npos &&
               text.find("trap743") == std::string::npos);
    const auto blocks = projections(batch);
    std::size_t bytes = 0;
    for (const auto &block : blocks)
        bytes += block.size();
    const auto offered = static_cast<std::size_t>(7 + 2 * peers);
    MIRA_CHECK(blocks.size() >= 7 && blocks.size() <= 64 && bytes <= 65536);
    switch (mode) {
    case Competition::Count:
        MIRA_CHECK(blocks.size() == 64 && text.find("left743-29 ") != std::string::npos &&
                   text.find("right743-29 ") == std::string::npos);
        break;
    case Competition::Bytes:
        // Oversized escaped statements cannot block a smaller, lower-ranked hit.
        MIRA_CHECK(blocks.size() < offered && bytes > 63000 &&
                   text.find("right743-14 ") == std::string::npos &&
                   text.find("right743-15 ") != std::string::npos);
        break;
    case Competition::Tokens:
        MIRA_CHECK(blocks.size() < offered && text.find("right743-1 ") != std::string::npos);
        break;
    case Competition::InputSlots:
        MIRA_CHECK(batch.input.size() == limits.max_input_items && blocks.size() < offered);
        break;
    }
    std::size_t index = 0;
    for (const auto *marker :
         {"self743", "retained743", "world743", "cobalt743", "method743", "oslo743", "link743"}) {
        MIRA_CHECK(blocks[index++].find(marker) != std::string::npos);
        MIRA_CHECK(std::ranges::count_if(blocks, [&](const auto &block) {
                       return block.find(marker) != std::string::npos;
                   }) == 1);
    }
    MIRA_CHECK(blocks[3].find(left.acceptance->to_string()) != std::string::npos);
    MIRA_CHECK(blocks[5].find(right.acceptance->to_string()) != std::string::npos);
    MIRA_CHECK(blocks[6].find(left.acceptance->to_string()) != std::string::npos &&
               blocks[6].find("outgoing") != std::string::npos);
    const auto next = projections(requests.back());
    MIRA_CHECK(next.size() == 2 && next[0].find("self743") != std::string::npos &&
               next[1].find("retained743") != std::string::npos);

    // Correlate the exact provider attempt with its admission, not just a hit in storage.
    auto storage = ServiceStorage::open(d.config);
    MIRA_CHECK(storage);
    auto &store = storage.value();
    auto events = store.events->read({agent_role_session(store.runtime_id), {}, 4096});
    MIRA_CHECK(events);
    int matched = 0;
    for (const auto &event : events.value().events) {
        if (event.payload.type != "ModelContextAdmitted")
            continue;
        auto payload = parse_json(event.payload.data);
        MIRA_CHECK(payload && payload.value().find("request_id"));
        if (*payload.value().find("request_id") != JsonValue{batch.request_id.to_string()})
            continue;
        const auto *detail = payload.value().find("detail");
        MIRA_CHECK(detail && detail->find("selection_digest") &&
                   *detail->find("selection_digest") ==
                       JsonValue{batch.prompt_provenance.context_selection_digest.to_string()});
        const auto *dropped = detail->find("dropped_items");
        const auto *estimated = detail->find("estimated_tokens");
        const auto *budget = detail->find("input_budget");
        MIRA_CHECK(dropped && estimated && budget && estimated->as_integer() &&
                   budget->as_integer() && *estimated->as_integer() <= *budget->as_integer());
        const auto trimmed = mode == Competition::Tokens ? offered - blocks.size() : 0;
        MIRA_CHECK(dropped->as_integer() == static_cast<std::int64_t>(trimmed));
        ++matched;
    }
    MIRA_CHECK(matched == 1 && store.close());
    return 0;
}

// A busy decision role drains two internal messages together. Many matching
// definitions for the first must not displace the second input's first goal.
int decision_competition() {
    PublicDeployment d;
    d.script.profile.capabilities.limits.max_input_items = 13;
    const MemoryScope agent{MemoryScopeKind::Agent, "mira", d.config.agent_id.to_string()};
    MIRA_CHECK(seed(d, {add_record(agent, MemoryKind::Preference, "identity749",
                                   MemoryVerification::Observed, true),
                        add_record(agent, MemoryKind::Episode, "piano749 memoryfirst749",
                                   MemoryVerification::Observed),
                        add_record(agent, MemoryKind::Procedure, "flute749 memorysecond749",
                                   MemoryVerification::Unverified)}));
    {
        auto storage = ServiceStorage::open(d.config);
        MIRA_CHECK(storage);
        auto &store = storage.value();
        const GoalOwner owner{store.principal.tenant_id, store.principal.user_id};
        const auto now =
            std::chrono::time_point_cast<std::chrono::milliseconds>(Timestamp::now().wall);
        for (int i = 0; i < 14; ++i) {
            const auto title =
                i ? "piano749 cluster749 " + std::to_string(i) : "flute749 single749";
            MIRA_CHECK(store.goals->create(
                {owner, Id128::generate()},
                {GoalKind::Commitment, title, EventId::generate(), now, now + 1h, now + 2h}));
        }
        MIRA_CHECK(store.close());
    }
    auto &out = *d.script.outward;
    auto &decision = *d.script.decision;
    out.script = {send_message_call("decision", "begin749"), text_response("ready"),
                  send_message_call("decision", "piano749"),
                  send_message_call("decision", "flute749"), text_response("forwarded")};
    decision.blocked = true;
    decision.script = {text_response("before"), text_response("after")};
    auto opened = ManagedConversation::open(d.config);
    MIRA_CHECK(opened);
    auto &service = *opened.value();
    MIRA_CHECK(completed(service, service.receive(d.first, wait_limit())) &&
               decision.wait_entered());
    const auto forwarded = completed(
        service, service.receive({{d.chat, "forward"}, "piano749 flute749", {}}, wait_limit()));
    decision.release();
    MIRA_CHECK(forwarded);
    {
        std::unique_lock lock(decision.mutex);
        MIRA_CHECK(decision.cv.wait_for(lock, 5s, [&] { return decision.requests.size() >= 2; }));
    }
    MIRA_CHECK(service.close(wait_limit()));
    const auto calls = decision.recorded();
    MIRA_CHECK(calls.size() == 2 && calls.back().input.size() == 13);
    const auto blocks = projections(calls.back());
    MIRA_CHECK(blocks.size() >= 5 && blocks.size() < 17);
    MIRA_CHECK(blocks[0].find("identity749") != std::string::npos);
    MIRA_CHECK(blocks[1].find("memoryfirst749") != std::string::npos);
    MIRA_CHECK(blocks[2].starts_with("[recalled goal snapshot]") &&
               blocks[2].find("cluster749") != std::string::npos);
    MIRA_CHECK(blocks[3].find("memorysecond749") != std::string::npos);
    MIRA_CHECK(blocks[4].starts_with("[recalled goal snapshot]") &&
               blocks[4].find("single749") != std::string::npos);
    MIRA_CHECK(!request_contains(out.recorded(), "[recalled goal snapshot]") &&
               d.script.task->recorded().empty());
    return 0;
}

} // namespace

int main() {
    MIRA_CHECK(decision_competition() == 0);
    for (auto mode :
         {Competition::Count, Competition::Bytes, Competition::Tokens, Competition::InputSlots})
        MIRA_CHECK(competition(mode) == 0);
    MIRA_CHECK(managed_entry_recalls_all_agent_kinds() == 0);
    return task_scope_is_available_through_unified_recall();
}
