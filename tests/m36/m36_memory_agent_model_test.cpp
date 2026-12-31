#include "support/m36_support.hpp"
#include "support/test.hpp"
#include <mira/adapters/simulator/simulator_environment.hpp>

namespace {
using namespace mira;
using namespace mira::testing;

int score_only_retry_is_bounded_and_cannot_reselect() {
    MemoryAgentFixture fixture;
    auto profile = std::make_shared<ModelProfile>(
        make_profile(ProtocolDialect::OpenAIResponsesV1, "https://memory.test"));
    const auto selection = text_response(R"({"memories":[
        {"kind":"episode","text":"first row","subject":"","value":"","citations":[0],
         "importance":{"uniqueness":0.8}},
        {"kind":"episode","text":"second row","subject":"","value":"","citations":[0]},
        {"kind":"episode","text":"already scored","subject":"","value":"","citations":[0],
         "importance":{"uniqueness":0,"mira_relevance":0}}]})");
    auto provider = std::make_shared<RecordingProvider>(
        profile, std::vector{
            selection,
            text_response(R"({"scores":[{"row":1,"uniqueness":1,"mira_relevance":1},
                                         {"row":0,"uniqueness":0,"mira_relevance":0.4}]})"),
            selection,
            text_response(R"({"scores":[{"row":1,"uniqueness":1,"mira_relevance":1},
                                         {"row":1,"uniqueness":0,"mira_relevance":0}]})"),
            selection, text_response("unavailable"),
            text_response(R"({"memories":[{"kind":"episode","text":"bad","subject":"","value":"",
                "citations":[0],"importance":{"uniqueness":1.1,"mira_relevance":0}}]})"),
            text_response(R"({"memories":[{"kind":"episode","text":"bad","subject":"","value":"",
                "citations":[0],"importance":{"uniqueness":1,"mira_relevance":0,
                "mira_emotional_state":0.9}}]})")});
    MemoryAgentModelConfig config;
    config.models = std::make_shared<AgentModels>(
        profile, [provider]() -> std::shared_ptr<IModelProvider> { return provider; });
    const auto process = make_model_memory_agent(fixture.executor, config);
    MemoryAgentInput input;
    input.mode = MemoryAgentMode::Record;
    input.work = fixture.binding().work;
    input.events.resize(1);
    input.events.front().payload = {"test_user_message", "source-only"};
    for (int attempt = 0; attempt < 3; ++attempt) {
        auto result = process(input, memory_context(input.work));
        MIRA_CHECK(result && result.value().memories.size() == 3);
        const auto &rows = result.value().memories;
        MIRA_CHECK(rows[0].note.text == "first row" && rows[0].importance.uniqueness == 0.8F);
        MIRA_CHECK(rows[1].note.text == "second row" && rows[1].note.citations.size() == 1 &&
                   rows[1].note.citations.front() == 0);
        MIRA_CHECK(rows[2].importance.complete() && rows[2].importance.aggregate() == 0);
        if (attempt == 0) {
            MIRA_CHECK(rows[0].importance.aggregate() == 0.6F &&
                       rows[1].importance.aggregate() == 1);
        } else {
            MIRA_CHECK(!rows[0].importance.complete() && !rows[1].importance.complete());
        }
    }
    const auto retry = provider->request_text(1);
    MIRA_CHECK(retry.find("first row") != std::string::npos &&
               retry.find("already scored") == std::string::npos &&
               retry.find("source-only") == std::string::npos);
    for (int i = 0; i < 2; ++i) {
        const auto invalid = process(input, memory_context(input.work));
        MIRA_CHECK(!invalid && invalid.error().code == ErrorCode::InvalidModelOutput);
    }
    MIRA_CHECK(provider->requests().size() == 8);
    return 0;
}

int available_importance_dimensions_are_averaged() {
    MemoryImportanceAssessment assessment;
    assessment.uniqueness = 0.9F;
    assessment.mira_relevance = 0.3F;
    MIRA_CHECK(assessment.aggregate() > 0.59F && assessment.aggregate() < 0.61F);
    return 0;
}

int real_memory_loop_runs_with_isolated_identity_and_validates_citations() {
    MemoryAgentFixture fixture;
    auto profile = std::make_shared<ModelProfile>(
        make_profile(ProtocolDialect::OpenAIResponsesV1, "https://memory.test"));
    const auto source_id = EventId::generate();
    const auto second_source_id = EventId::generate();
    auto provider = std::make_shared<RecordingProvider>(
        profile,
        std::vector{
            text_response(
                R"({"summary":[{"text":"volume must remain below 30","citations":[0]}]})"),
            text_response(R"({"memories":[{"kind":"preference","text":"Prefer a brief reply",
                             "subject":"tone","value":"brief","citations":[0,1,0],
                             "importance":{"uniqueness":0.8,"mira_relevance":0.7}},
                             {"kind":"invented_kind","text":"bad","subject":"","value":"",
                              "citations":[0],"importance":{"uniqueness":0.5,"mira_relevance":0.5}},
                             {"kind":"episode","text":"bad","subject":"","value":"","citations":[2],
                              "importance":{"uniqueness":0.5,"mira_relevance":0.5}},
                             {"kind":"episode","text":"Asked for a one-sentence reply",
                              "subject":"","value":"","citations":[1],
                              "importance":{"uniqueness":0.5,"mira_relevance":0.5}}]})"),
            text_response(R"({"memory_ids":[],"queries":[]})"),
            text_response(R"({"memories":[]})"),
            text_response("```json\nThis is a reflected prompt, not a proposal.\n```")});
    MemoryAgentModelConfig config;
    config.models = std::make_shared<AgentModels>(
        profile, [provider]() -> std::shared_ptr<IModelProvider> { return provider; });
    fixture.start(make_model_memory_agent(fixture.executor, config));
    const auto binding = fixture.binding();
    MIRA_CHECK(fixture.service->bind(binding));
    MemoryAgentRequest request;
    request.work_id = binding.work_id;
    request.mode = MemoryAgentMode::Compress;
    request.history = {history_text("never exceed volume 30"), history_text("recent input")};
    auto handle = fixture.service->submit(request, memory_context(binding.work));
    MIRA_CHECK(handle && handle.value().result.wait_for(3s) == std::future_status::ready);
    MIRA_CHECK(handle.value().result.get());
    const auto calls = provider->requests();
    MIRA_CHECK(calls.size() == 1 && calls.front().task_id != binding.work.task_id);
    MIRA_CHECK(calls.front().tools.empty());
    MIRA_CHECK(calls.front().output_contract.mode == OutputMode::StrictJsonSchema);
    MIRA_CHECK(calls.front().prompt_provenance.context_selection_digest != Hash{});
    MIRA_CHECK(provider->request_text(0).find("memory specialist") != std::string::npos);
    // DEC-108: the compress prompt requires speaker attribution so compressed
    // context keeps who said what.
    MIRA_CHECK(provider->request_text(0).find("attribute quoted speech to its speaker") !=
               std::string::npos);
    const auto digest = digest_string("internal event digest").to_string();
    MIRA_CHECK(fixture.events->append(
        {source_id,
         fixture.runtime,
         binding.work.session_id,
         binding.work.task_id,
         {"test_user_message", to_json_string(JsonValue::Object{{"text", "Please be brief"},
                                                                {"event_id", source_id.to_string()},
                                                                {"digest", digest}})}}));
    MIRA_CHECK(fixture.events->append(
        {second_source_id,
         fixture.runtime,
         binding.work.session_id,
         binding.work.task_id,
         {"MiraTaskAgentSettled", to_json_string(JsonValue::Object{
             {"schema_version", 1}, {"task_id", binding.work.task_id.to_string()},
             {"goal", "Reply in one sentence"}, {"outcome", "Completed"}})}}));
    request.mode = MemoryAgentMode::Record;
    request.history.clear();
    request.write_scope = binding.scopes.front();
    auto recording = fixture.service->submit(request, memory_context(binding.work));
    MIRA_CHECK(recording && recording.value().result.wait_for(3s) == std::future_status::ready);
    const auto report = recording.value().result.get();
    MIRA_CHECK(report && !report.value().deterministic_record_only &&
               report.value().rejected_record_rows == 2 &&
               report.value().consolidation.count_of(CandidateDisposition::Applied) == 2);
    MIRA_CHECK(report.value().record_pages.size() == 1);
    const auto &rejected = report.value().record_pages.front().rejected;
    MIRA_CHECK(rejected.size() == 2 && rejected[0].row == 1 &&
               rejected[0].reason == MemoryAgentRecordRejectReason::UnknownKind &&
               rejected[1].row == 2 &&
               rejected[1].reason == MemoryAgentRecordRejectReason::InvalidCitation);
    MemoryQuery claim_query;
    claim_query.scopes = binding.scopes;
    claim_query.claim_key = "tone";
    const auto stored = fixture.memory->query(claim_query);
    MIRA_CHECK(stored && stored.value().records.size() == 1);
    if (stored && stored.value().records.size() == 1) {
        const auto &record = stored.value().records.front();
        MIRA_CHECK(memory_claim_key(record).value == "brief");
        MIRA_CHECK(record.provenance.size() == 2);
        if (record.provenance.size() == 2) {
            MIRA_CHECK(record.provenance[0] == source_id);
            MIRA_CHECK(record.provenance[1] == second_source_id);
        }
        // Only uniqueness and Mira relevance are currently real inputs.
        // 0.8 and 0.7 are therefore averaged to 0.75; no inferred
        // emotional-state component may affect the persisted score.
        MIRA_CHECK(record.importance > 0.74F && record.importance < 0.76F);
    }
    request.mode = MemoryAgentMode::Recall;
    request.write_scope.reset();
    request.query = "one-sentence";
    auto recall = fixture.service->submit(request, memory_context(binding.work));
    MIRA_CHECK(recall && recall.value().result.wait_for(3s) == std::future_status::ready);
    const auto &recalled = recall.value().result.get();
    MIRA_CHECK(recalled && recalled.value().candidates.size() == 1);
    const auto &block = recalled.value().candidates.front();
    MIRA_CHECK(std::get<TextPart>(block.content.front()).text.find(
                   "[unverified] Asked for a one-sentence reply") != std::string::npos);
    const auto prompt = provider->request_text(1);
    MIRA_CHECK(prompt.find(R"("event_time_utc":")") != std::string::npos);
    MIRA_CHECK(prompt.find(R"("goal":"Reply in one sentence")") != std::string::npos &&
               prompt.find(R"("outcome":"Completed")") != std::string::npos &&
               prompt.find(binding.work.task_id.to_string()) == std::string::npos);
    MIRA_CHECK(prompt.find("Please be brief") != std::string::npos &&
               prompt.find("Valid kind names:") != std::string::npos &&
               prompt.find("mira_emotional_state") == std::string::npos &&
               prompt.find(digest) == std::string::npos &&
               prompt.find(source_id.to_string()) == std::string::npos);
    MemoryAgentInput input;
    input.mode = MemoryAgentMode::Record;
    input.work = binding.work;
    // The provider sees source time, not the later time at which Record runs.
    input.events.resize(3);
    const auto midnight = std::chrono::sys_days{std::chrono::year{2026} / 12 / 21};
    input.events[0].timestamp.wall = midnight - 1ns;
    input.events[0].timestamp_origin = EventTimestampOrigin::PersistedWall;
    input.events[1].timestamp.wall = midnight + 123ms;
    input.events[2].timestamp_origin = EventTimestampOrigin::UnavailableLegacy;
    for (std::size_t i = 0; i < input.events.size(); ++i)
        input.events[i].payload = {"test_event", "source-" + std::to_string(i)};
    MIRA_CHECK(make_model_memory_agent(fixture.executor, config)(input, memory_context(binding.work)));
    const auto requests = provider->requests();
    const auto page = parse_json(std::get<TextPart>(requests.back().input.back().content.front()).text);
    MIRA_CHECK(page && page.value().find("events") && page.value().find("events")->is_array());
    const auto &events = *page.value().find("events")->as_array();
    MIRA_CHECK(events.size() == 3);
    const JsonValue times[] = {"2026-12-20T23:59:59.999Z", "2026-12-21T00:00:00.123Z", nullptr};
    for (std::size_t i = 0; i < events.size(); ++i) {
        const auto &event = events[i];
        MIRA_CHECK(event.find("index") && *event.find("index") == JsonValue{i});
        MIRA_CHECK(event.find("data") && *event.find("data") == input.events[i].payload.data);
        MIRA_CHECK(event.find("event_time_utc") && *event.find("event_time_utc") == times[i]);
    }
    input.events.clear();
    const auto invalid =
        make_model_memory_agent(fixture.executor, config)(input, memory_context(binding.work));
    MIRA_CHECK(!invalid && invalid.error().code == ErrorCode::InvalidModelOutput);
    return 0;
}

int main_agent_delegates_and_continues_with_loaded_memory() {
    MemoryAgentFixture fixture;
    fixture.start();
    auto binding = fixture.binding();
    MIRA_CHECK(fixture.service->bind(binding));
    MIRA_CHECK(fixture.seed(binding, "volume=30"));
    auto registry = std::make_shared<BuiltinToolRegistry>();
    const auto tools = fixture.service->tools();
    for (const auto &tool : tools)
        MIRA_CHECK(registry->register_tool(tool.spec, tool.handler));
    auto profile = std::make_shared<ModelProfile>(
        make_profile(ProtocolDialect::OpenAIResponsesV1, "https://frontend.test"));
    binding.work.profile_id = profile->id;
    auto provider = std::make_shared<RecordingProvider>(
        profile,
        std::vector{tool_call_response(tools.front().spec, R"({"mode":"recall","query":"volume"})"),
                    text_response("volume is 30"), text_response("volume is 30")});
    ModelRouter router;
    router.register_profile(profile);
    ModelGateway gateway(fixture.executor, router, nullptr, PriceTable{});
    gateway.register_provider(provider);
    gateway.set_context_supplier(fixture.service->context_supplier());
    ConversationLoopConfig config;
    ConversationLoop loop(gateway, config);
    loop.set_tool_registry(registry);
    loop.set_history_transformer(fixture.service->history_transformer(binding.work.task_id));
    loop.set_continuation_source(fixture.service->continuation_source(binding.work.task_id));
    // The parent runs on the test owner's thread here; its child memory work
    // and SQLite each use managed I/O workers, even with one finite pool slot.
    auto result = loop.run(binding.work, memory_context(binding.work));
    MIRA_CHECK(result && result.value().outcome == ConversationOutcome::Answered);
    MIRA_CHECK(result.value().answer == "volume is 30");
    const auto calls = provider->requests();
    MIRA_CHECK(calls.size() >= 2);
    bool loaded = false;
    for (std::size_t i = 1; i < calls.size(); ++i)
        loaded |= provider->request_text(i).find("volume=30") != std::string::npos;
    MIRA_CHECK(loaded);
    auto foreign = memory_context(binding.work);
    foreign.task = TaskId::generate();
    const auto id =
        parse_json(
            to_json_string(JsonValue::Object{{"operation", OperationId::generate().to_string()}}))
            .value();
    MIRA_CHECK(!tools[1].handler(id, foreign));
    return 0;
}

int forged_sources_and_split_tool_groups_are_rejected() {
    MemoryAgentFixture fixture;
    fixture.start(
        [](const MemoryAgentInput &, const OperationContext &) -> Result<MemoryAgentProposal> {
            MemoryAgentProposal proposal;
            proposal.summary = {{"invented", {99}}};
            return proposal;
        });
    auto binding = fixture.binding();
    MIRA_CHECK(fixture.service->bind(binding));
    MemoryAgentRequest request;
    request.mode = MemoryAgentMode::Compress;
    request.work_id = binding.work_id;
    request.history = {history_text("old"), history_text("latest")};
    auto handle = fixture.service->submit(request, memory_context(binding.work));
    MIRA_CHECK(handle && handle.value().result.wait_for(3s) == std::future_status::ready);
    MIRA_CHECK(!handle.value().result.get());
    ToolProposal call;
    call.provider_call_id.value = "split";
    call.wire_name = "read";
    call.arguments = JsonValue::Object{};
    call.arguments_digest = canonical_json_digest(call.arguments);
    ToolExecutionRecord receipt;
    receipt.provider_call_id = call.provider_call_id;
    receipt.tool_id = ToolId::generate();
    receipt.result = JsonValue::Object{};
    request.history = {make_tool_call_item(call), make_tool_result_item(receipt)};
    MIRA_CHECK(!fixture.service->submit(request, memory_context(binding.work)));
    return 0;
}

int inflight_correction_refreshes_both_loops_without_old_actions() {
    for (const int mode : {0, 1, 2}) {
        const bool device = mode != 0;
        const bool repair = mode == 2;
        MemoryAgentFixture fixture;
        fixture.start();
        auto binding = fixture.binding();
        auto profile = std::make_shared<ModelProfile>(
            make_profile(ProtocolDialect::OpenAIResponsesV1, "https://correction.test"));
        binding.work.profile_id = profile->id;
        MIRA_CHECK(fixture.service->bind(binding));
        auto script = std::vector{
            text_response(device ? R"({"action":"tap","x":0.5,"y":0.5,"reason":"old target"})"
                                 : "old answer"),
            text_response(device ? R"({"action":"done","reason":"fresh target verified"})"
                                 : "new answer")};
        if (repair)
            script.insert(script.begin(), text_response("malformed decision"));
        auto provider = std::make_shared<RecordingProvider>(profile, std::move(script));
        ModelRouter router;
        router.register_profile(profile);
        ModelGateway gateway(fixture.executor, router, nullptr, PriceTable{});
        gateway.register_provider(provider);
        gateway.set_context_supplier(fixture.service->context_supplier());
        auto environment = std::make_shared<adapters::simulator::SimulatorEnvironment>();
        AgentLoop agent(environment, gateway);
        ConversationLoop conversation(gateway);
        const auto downstream =
            device ? std::shared_ptr<IUserInputSink>{std::make_shared<AgentLoopInputSink>(agent)}
                   : std::shared_ptr<IUserInputSink>{
                         std::make_shared<ConversationLoopInputSink>(conversation)};
        auto sink = fixture.service->input_sink(binding.work.task_id, downstream);
        bool delivered = false;
        provider->on_after_response(repair ? 1 : 0, [&] {
            InputEnvelope correction;
            correction.principal = binding.principal;
            correction.input_id = "inflight-correction";
            correction.content = "use the corrected target";
            delivered = sink->deliver(correction, binding.work.task_id).has_value();
        });
        if (device) {
            auto result = agent.run(binding.work, memory_context(binding.work));
            if (!result || result.value().outcome != LoopOutcome::Completed)
                std::cerr << "correction mode " << mode << ": "
                          << (result ? result.value().safe_summary : result.error().safe_message)
                          << " calls=" << provider->requests().size() << '\n';
            MIRA_CHECK(result && result.value().outcome == LoopOutcome::Completed);
        } else {
            auto result = conversation.run(binding.work, memory_context(binding.work));
            MIRA_CHECK(result && result.value().outcome == ConversationOutcome::Answered);
            MIRA_CHECK(result.value().answer == "new answer");
        }
        MIRA_CHECK(delivered && provider->requests().size() == (repair ? 3U : 2U));
        MIRA_CHECK(provider->request_text(repair ? 2 : 1).find("use the corrected target") !=
                   std::string::npos);
        MIRA_CHECK(environment->executed_inputs().empty());
        if (device)
            MIRA_CHECK(environment->observation_count() == 2);
    }
    return 0;
}
int maintenance_respects_erasure_deadline_and_worker_failures() {
    struct Pending final : IMemoryScoreStore {
        MemoryRecord row;
        int commits{};
        Result<MemoryScorePage> pending_scores(RuntimeId, MemoryId,
                                               const OperationContext &) const override {
            return MemoryScorePage{{row}, {}};
        }
        Result<bool> finish_score(const MemoryRecord &, const MemoryImportanceAssessment &,
                                  const OperationContext &) override {
            ++commits;
            return true;
        }
    };
    enum class Mode { Erase, Deadline, Exception, Rejection };
    for (auto mode : {Mode::Erase, Mode::Deadline, Mode::Exception, Mode::Rejection}) {
        MemoryAgentFixture fixture;
        const auto binding = fixture.binding();
        auto store = std::make_shared<Pending>();
        store->row.scope = binding.scopes.front();
        store->row.statement = "pending";
        store->row.importance_assessment.emplace();
        auto profile = std::make_shared<ModelProfile>(
            make_profile(ProtocolDialect::OpenAIResponsesV1, "https://memory.test"));
        auto provider = std::make_shared<RecordingProvider>(
            profile, std::vector{text_response(
                         R"({"scores":[{"row":0,"uniqueness":1,"mira_relevance":1}]})")});
        MemoryAgentConfig config;
        config.score_store = store;
        config.score_model.emplace().models = std::make_shared<AgentModels>(
            profile, [provider]() -> std::shared_ptr<IModelProvider> { return provider; });
        fixture.start({}, config);
        MIRA_CHECK(fixture.service->bind(binding));
        auto context = memory_context(binding.work);
        if (mode == Mode::Rejection) {
            MIRA_CHECK(fixture.memory->close());
            (void)fixture.executor.shutdown(true);
            const auto rejected = fixture.service->retry_pending_scores(context);
            MIRA_CHECK(!rejected && rejected.error().code == ErrorCode::ResourceExhausted);
            MIRA_CHECK(fixture.service->close(0ms));
            continue;
        }
        if (mode == Mode::Deadline)
            context.deadline = std::chrono::steady_clock::now() + 200ms;
        auto gate = std::make_shared<std::promise<void>>();
        auto entered = gate->get_future();
        auto release = std::make_shared<std::promise<void>>();
        provider->on_after_response(0, [gate, release, mode] {
            gate->set_value();
            if (mode == Mode::Exception)
                throw std::runtime_error("private model failure");
            (void)release->get_future().wait_for(3s);
        });
        MIRA_CHECK(fixture.service->retry_pending_scores(context).value() == 1);
        MIRA_CHECK(entered.wait_for(3s) == std::future_status::ready);
        if (mode == Mode::Erase) {
            MIRA_CHECK(fixture.service->retry_pending_scores(context).value() == 0);
            MIRA_CHECK(fixture.service->erase_scope(store->row.scope));
        }
        if (mode == Mode::Deadline)
            std::this_thread::sleep_until(*context.deadline + 5ms);
        release->set_value();
        const auto until = std::chrono::steady_clock::now() + 3s;
        while (fixture.service->reap().value() == 0 && std::chrono::steady_clock::now() < until)
            std::this_thread::sleep_for(5ms);
        const auto failed =
            fixture.events->read_sources({"MiraMemoryScoreRetryFailed", fixture.runtime});
        MIRA_CHECK(failed && failed.value().sources.size() == 1);
        MIRA_CHECK(fixture.service->retry_pending_scores(memory_context(binding.work)).value() ==
                   0);
        MIRA_CHECK(fixture.service->close() && store->commits == 0);
        MIRA_CHECK(provider->requests().size() == 1);
    }
    return 0;
}

} // namespace
int main() {
    if (maintenance_respects_erasure_deadline_and_worker_failures())
        return 1;
    if (score_only_retry_is_bounded_and_cannot_reselect())
        return 1;
    if (available_importance_dimensions_are_averaged())
        return 1;
    if (real_memory_loop_runs_with_isolated_identity_and_validates_citations())
        return 1;
    if (main_agent_delegates_and_continues_with_loaded_memory())
        return 1;
    if (forged_sources_and_split_tool_groups_are_rejected())
        return 1;
    return inflight_correction_refreshes_both_loops_without_old_actions();
}
