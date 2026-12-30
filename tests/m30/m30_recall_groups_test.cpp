#include "m28/m28_support.hpp"
#include "support/m36_support.hpp"

#include <string_view>

namespace {
using namespace mira;
using namespace mira::testing;

bool seed(IMemory &store, const MemoryScope &scope, MemoryKind kind, std::string statement) {
    MemoryCandidate candidate;
    candidate.proposed.id = MemoryId::generate();
    candidate.proposed.scope = scope;
    candidate.proposed.kind = kind;
    candidate.proposed.statement = std::move(statement);
    candidate.proposed.provenance = {EventId::generate()};
    candidate.proposed.verification = MemoryVerification::Verified;
    candidate.proposed.confidence = 0.9F;
    candidate.evidence = candidate.proposed.provenance;
    auto result = MemoryConsolidator{}.consolidate_candidates(store, {std::move(candidate)}, scope,
                                                              Timestamp::now());
    return result && result.value().count_of(CandidateDisposition::Applied) == 1;
}

int recall_groups_keep_independent_limits_and_scope() {
    MemoryAgentConfig config;
    config.max_records = 6;
    config.max_result_bytes = 612;
    config.recall_groups = {
        {{MemoryKind::Episode}, 1, 256},
        {{MemoryKind::EnvironmentFact}, 3, 100},
        {{MemoryKind::SkillHint}, 2, 256},
    };
    MemoryAgentFixture fixture;
    fixture.start(
        [](const MemoryAgentInput &input, const OperationContext &) -> Result<MemoryAgentProposal> {
            MemoryAgentProposal proposal;
            if (input.mode == MemoryAgentMode::Recall && !input.records.empty())
                proposal.queries = {"retry", "volume"};
            return proposal;
        },
        config);
    const auto binding = fixture.binding("volume");
    MIRA_CHECK(fixture.service->bind(binding));
    const auto &scope = binding.scopes.front();
    auto &store = *fixture.memory;
    MIRA_CHECK(seed(store, scope, MemoryKind::Episode, R"({"outcome":"volume settled"})"));
    MIRA_CHECK(seed(store, scope, MemoryKind::Episode, R"({"outcome":"retry settled"})"));
    MIRA_CHECK(seed(store, scope, MemoryKind::EnvironmentFact,
                    "volume=aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"));
    MIRA_CHECK(seed(store, scope, MemoryKind::EnvironmentFact,
                    "retry=bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb"));
    MIRA_CHECK(seed(store, scope, MemoryKind::SkillHint, "volume adjust hint"));
    MIRA_CHECK(seed(store, scope, MemoryKind::Preference, "tone=volume tone"));

    auto foreign = scope;
    foreign.tenant_id = TenantId::generate().to_string();
    MIRA_CHECK(seed(store, foreign, MemoryKind::EnvironmentFact, "volume=private"));

    MemoryAgentRequest request;
    request.mode = MemoryAgentMode::Recall;
    request.work_id = binding.work_id;
    request.query = "volume";
    const auto job = fixture.service->submit(request, memory_context(binding.work));
    MIRA_CHECK(job && job.value().result.wait_for(3s) == std::future_status::ready);
    const auto result = job.value().result.get();
    MIRA_CHECK(result && result.value().degraded && result.value().candidates.size() == 3);
    const auto &candidates = result.value().candidates;
    const auto &episode = std::get<TextPart>(candidates[0].content.front()).text;
    const auto &environment = std::get<TextPart>(candidates[1].content.front()).text;
    const auto &skill = std::get<TextPart>(candidates[2].content.front()).text;
    MIRA_CHECK(episode.find("volume settled") != std::string::npos);
    MIRA_CHECK(episode.find("retry") == std::string::npos);
    MIRA_CHECK(environment.find("volume=aaaa") != std::string::npos);
    MIRA_CHECK(environment.find("retry") == std::string::npos);
    MIRA_CHECK(environment.find("private") == std::string::npos);
    MIRA_CHECK(environment.find("tone") == std::string::npos);
    MIRA_CHECK(skill.find("volume adjust hint") != std::string::npos);
    MIRA_CHECK(skill.starts_with("[recalled memory v1|count=1]"));
    for (std::size_t index = 0; index < candidates.size(); ++index) {
        MIRA_CHECK(candidates[index].validate());
        MIRA_CHECK(candidates[index].sequence == index);
        MIRA_CHECK(std::get<TextPart>(candidates[index].content.front()).text.size() <=
                   config.recall_groups[index].max_bytes);
    }
    MIRA_CHECK(candidates[0].id != candidates[1].id && candidates[1].id != candidates[2].id);
    auto snapshot = fixture.service->context_supplier()(memory_request(binding.work),
                                                     memory_context(binding.work));
    MIRA_CHECK(snapshot && snapshot.value().current() && snapshot.value().candidates.size() == 3);
    MIRA_CHECK(fixture.service->invalidate_scope(scope));
    MIRA_CHECK(!snapshot.value().current());

    request = {};
    request.mode = MemoryAgentMode::Recall;
    request.work_id = binding.work_id;
    request.query = "unmatchedword";
    auto empty = fixture.service->submit(request, memory_context(binding.work));
    MIRA_CHECK(empty && empty.value().result.wait_for(3s) == std::future_status::ready);
    MIRA_CHECK(empty.value().result.get() && empty.value().result.get().value().candidates.empty());
    return 0;
}

int invalid_group_layouts_fail_before_work() {
    MemoryAgentFixture fixture;
    for (auto groups : std::vector<std::vector<MemoryRecallGroup>>{
             {{{}, 1, 64}},
             {{{MemoryKind::Episode}, 0, 64}},
             {{{MemoryKind::Episode}, 1, 63}},
             {{{MemoryKind::Episode}, 1, 64}, {{MemoryKind::Episode}, 1, 64}},
             {{{static_cast<MemoryKind>(255)}, 1, 64}},
             {{{MemoryKind::Episode}, 16, 64}, {{MemoryKind::SkillHint}, 1, 64}},
             {{{MemoryKind::Episode}, 1, 32768}, {{MemoryKind::SkillHint}, 1, 64}},
         }) {
        MemoryAgentConfig config;
        config.recall_groups = std::move(groups);
        MemoryAgentService service(fixture.executor, fixture.memory, fixture.events,
                                   fixture.runtime, {}, config);
        const auto initialized = service.initialize();
        MIRA_CHECK(!initialized && initialized.error().code == ErrorCode::InvalidArgument);
    }
    return 0;
}

int deployer_identity_does_not_supply_preferences() {
    MemoryAgentFixture fixture;
    MemoryAgentConfig config;
    config.recall_groups = {{{MemoryKind::Preference}, 4, 4096}};
    fixture.start({}, config);
    // The fixture installs an artifact store. It must not add an approval tool.
    const auto tools = fixture.service->tools();
    MIRA_CHECK(tools.size() == 3 && tools[0].spec.wire_name == "memory_start" &&
               tools[1].spec.wire_name == "memory_result" &&
               tools[2].spec.wire_name == "memory_cancel");
    auto binding = fixture.binding("volume");
    const auto user = memory_user_scope(binding.principal);
    binding.scopes.push_back(user);
    MIRA_CHECK(fixture.service->bind(binding));
    MemoryMutation mutation;
    mutation.id = MutationId::generate();
    mutation.scope = user;
    mutation.proposed.scope = user;
    mutation.proposed.id = MemoryId::generate();
    mutation.proposed.kind = MemoryKind::Preference;
    mutation.proposed.statement = "volume=deployer";
    mutation.proposed.provenance = {EventId::generate()};
    mutation.evidence = mutation.proposed.provenance;
    mutation.proposed.verification = MemoryVerification::HumanConfirmed;
    const auto denied = fixture.memory->apply(mutation);
    MIRA_CHECK(!denied &&
               denied.error().domain_code == static_cast<int>(MemoryDomainCode::ScopeDenied));
    MIRA_CHECK(seed(*fixture.memory, binding.scopes.front(), MemoryKind::Preference, "tone=quiet"));
    MemoryAgentRequest request;
    request.work_id = binding.work_id;
    const auto job = fixture.service->submit(request, memory_context(binding.work));
    MIRA_CHECK(job && job.value().result.wait_for(3s) == std::future_status::ready);
    const auto &result = job.value().result.get();
    MIRA_CHECK(result && result.value().candidates.empty() &&
               result.value().memory_candidates.empty());
    return 0;
}

int tagged_preferences_distinguish_authorized_scopes() {
    MemoryAgentFixture fixture;
    fixture.start();
    auto binding = fixture.binding("volume");
    const auto session = binding.scopes.front();
    const auto authorized = memory_application_scope(binding.principal, "test.app");
    binding.scopes = {session, authorized};
    MIRA_CHECK(fixture.service->bind(binding));
    auto &store = *fixture.memory;
    const std::string quoted = "volume=\"normal\"\nonly during a demo";
    MIRA_CHECK(seed(store, session, MemoryKind::Preference, quoted));
    MIRA_CHECK(seed(store, authorized, MemoryKind::Preference, "volume=40 for this app"));
    MemoryAgentRequest request;
    request.work_id = binding.work_id;
    const auto job = fixture.service->submit(request, memory_context(binding.work));
    MIRA_CHECK(job && job.value().result.wait_for(3s) == std::future_status::ready);
    const auto &result = job.value().result.get();
    MIRA_CHECK(result && result.value().candidates.size() == 1);
    const auto &block = std::get<TextPart>(result.value().candidates.front().content.front()).text;
    MIRA_CHECK(block.starts_with("[recalled memory v1|count=2]"));
    MIRA_CHECK(block.find("current-user") == std::string::npos);
    MIRA_CHECK(block.find(R"("applies_to":"current-session","scope":"session","scope_slot":0)") !=
               std::string::npos);
    MIRA_CHECK(block.find(R"("applies_to":"authorized-scope","scope":"application","scope_slot":1)") !=
               std::string::npos);
    constexpr std::string_view escaped_statement =
        R"("verification":"verified","statement":"volume=\"normal\"\nonly during a demo")";
    MIRA_CHECK(block.find(escaped_statement) != std::string::npos);
    MIRA_CHECK(block.find(quoted) == std::string::npos);
    MIRA_CHECK(block.find(binding.principal.tenant_id.to_string()) == std::string::npos);
    MIRA_CHECK(block.find(binding.principal.user_id.to_string()) == std::string::npos);
    MIRA_CHECK(block.find(authorized.subject_id) == std::string::npos);
    return 0;
}

int an_oversized_preference_leaves_other_memories_available() {
    for (const bool grouped : {false, true}) {
        MemoryAgentFixture fixture;
        MemoryAgentConfig config;
        config.max_records = 2;
        config.max_result_bytes = 180;
        if (grouped)
            config.recall_groups = {{{MemoryKind::Preference}, 1, 80},
                                    {{MemoryKind::EnvironmentFact}, 1, 100}};
        fixture.start({}, config);
        const auto binding = fixture.binding("volume");
        MIRA_CHECK(fixture.service->bind(binding));
        const auto &scope = binding.scopes.front();
        MIRA_CHECK(seed(*fixture.memory, scope, MemoryKind::Preference, "volume=quiet"));
        MIRA_CHECK(seed(*fixture.memory, scope, MemoryKind::EnvironmentFact, "volume=limit"));
        MemoryAgentRequest request;
        request.work_id = binding.work_id;
        const auto job = fixture.service->submit(request, memory_context(binding.work));
        MIRA_CHECK(job && job.value().result.wait_for(3s) == std::future_status::ready);
        const auto &result = job.value().result.get();
        MIRA_CHECK(result && result.value().degraded && result.value().candidates.size() == 1);
        const auto &block =
            std::get<TextPart>(result.value().candidates.front().content.front()).text;
        MIRA_CHECK(block == "[recalled memory v1|count=1]\n- volume=limit");
    }
    return 0;
}
} // namespace

int main() {
    if (auto result = recall_groups_keep_independent_limits_and_scope(); result != 0)
        return result;
    if (auto result = deployer_identity_does_not_supply_preferences(); result != 0)
        return result;
    if (auto result = tagged_preferences_distinguish_authorized_scopes(); result != 0)
        return result;
    if (auto result = an_oversized_preference_leaves_other_memories_available(); result != 0)
        return result;
    return invalid_group_layouts_fail_before_work();
}
