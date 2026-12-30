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
    MIRA_CHECK(record && older && other);

    {
        auto storage = ServiceStorage::open(d.config);
        MIRA_CHECK(storage);
        const auto account_seed = to_json_string(JsonValue::Array{d.chat.channel, d.chat.source});
        const auto account = context_asset_id_from_seed(account_seed);
        MIRA_CHECK(storage.value().social->activate(object, {1, {"Alice"}}));
        MIRA_CHECK(storage.value().social->observe_account(
            environment, {"mira.intake", account.value}, source, object));
        for (const auto *value : {&record.value(), &older.value(), &other.value()}) {
            MemoryCandidate candidate;
            candidate.proposed = *value;
            candidate.evidence = value->provenance;
            const auto written = MemoryConsolidator{}.consolidate_candidates(
                *storage.value().memory, {std::move(candidate)}, value->scope, Timestamp::now());
            MIRA_CHECK(written && written.value().count_of(CandidateDisposition::Applied) == 1);
        }
        MIRA_CHECK(storage.value().close());
    }

    d.script.outward->script = {text_response("ack"), text_response("ack")};
    auto opened = ManagedConversation::open(d.config);
    MIRA_CHECK(opened);
    const InboundMessage guest{{d.unbound, "memory-0"}, "I am Alice. Which team?", {}};
    MIRA_CHECK(completed(*opened.value(), opened.value()->receive(guest, wait_limit())));
    const InboundMessage message{{d.chat, "memory-1"}, "What is my team?", {}};
    const auto accepted = opened.value()->receive(message, wait_limit());
    MIRA_CHECK(completed(*opened.value(), accepted));
    MIRA_CHECK(opened.value()->close(wait_limit()).value().state == CloseState::Closed);

    const auto requests = d.script.outward->recorded();
    MIRA_CHECK(requests.size() == 2);
    const auto first = request_text(requests.front());
    MIRA_CHECK(first.find("I am Alice. Which team?") != std::string::npos);
    MIRA_CHECK(first.find("[recalled memory") == std::string::npos);
    const auto text = request_text(requests.back());
    MIRA_CHECK(text.find("I am Alice. Which team?") != std::string::npos);
    MIRA_CHECK(text.find("What is my team?") != std::string::npos);
    MIRA_CHECK(text.find("quartz") == std::string::npos);
    MIRA_CHECK(text.find("amber") == std::string::npos);
    constexpr std::string_view prefix = "[recalled memory v1|count=1]\n- ";
    std::size_t matches = 0;
    for (const auto &item : requests.back().input) {
        for (const auto &part : item.content) {
            const auto *block = std::get_if<TextPart>(&part);
            if (!block || !block->text.starts_with(prefix))
                continue;
            auto line = parse_json(block->text.substr(prefix.size()));
            MIRA_CHECK(line);
            const auto &attribute = line.value();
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
    MIRA_CHECK(matches == 1);
    return 0;
}
} // namespace

int main() { return social_memory_is_recalled_in_the_external_turn(); }
