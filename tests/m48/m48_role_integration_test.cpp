#include "m30/m30_goal_store_fixture.hpp"
#include "role_fixture.hpp"
#include "service_storage.hpp"
#include <kairo/executor.hpp>

#include <cstring>
#include <fstream>

namespace {
// The only scripted boundary is inference. Evidence, citation validation, storage,
// recovery, retrieval and the next business model request all use runtime wiring.
struct DeploymentScript final {
    ModelProfile profile =
        mira::testing::make_profile(ProtocolDialect::OpenAIResponsesV1, "https://deployment.test");
    std::shared_ptr<SubagentProbe> outward = std::make_shared<SubagentProbe>();
    std::shared_ptr<SubagentProbe> decision = std::make_shared<SubagentProbe>();
    std::shared_ptr<SubagentProbe> task = std::make_shared<SubagentProbe>();
    RoleProvider roles{profile, outward, decision};
    SubagentProbeProvider tasks{profile, task};
    std::string memory_reply;
    std::atomic<int> created{}, inferred{}, memory_calls{};
};

class DeploymentProvider final : public IModelProvider {
  public:
    explicit DeploymentProvider(DeploymentScript &script) : script_(script) { ++script.created; }
    const ModelProfile &profile() const override { return script_.profile; }
    Result<ModelResponse> infer(const ModelRequest &request, const OperationContext &context,
                                const ProviderInferOptions &options) override {
        ++script_.inferred;
        if (request.input.empty() ||
            !request.input.front().provenance.source.starts_with("mira.memory-agent.system.")) {
            const auto text = request_text(request);
            if (text.find("Mira: outward agent.") != std::string::npos ||
                text.find("Mira: decision agent.") != std::string::npos)
                return script_.roles.infer(request, context, options);
            return script_.tasks.infer(request, context, options);
        }
        if (!request.tools.empty() || request.output_contract.mode != OutputMode::StrictJsonSchema)
            return make_model_error(ModelDomainCode::CapabilityMismatch, "bad memory request");
        ++script_.memory_calls;
        const auto reply = [&](std::string text) {
            auto response = text_response(std::move(text));
            response.request_id = request.request_id;
            response.operation_id = request.operation_id;
            response.profile_id = request.profile_id;
            return response;
        };
        if (!script_.memory_reply.empty())
            return reply(script_.memory_reply);
        for (const auto &item : request.input) {
            for (const auto &part : item.content) {
                const auto *text = std::get_if<TextPart>(&part);
                if (!text)
                    continue;
                const auto payload = parse_json(text->text);
                const auto *events = payload ? payload.value().find("events") : nullptr;
                if (!events || !events->as_array())
                    continue;
                for (const auto &event : *events->as_array()) {
                    const auto *type = event.find("type");
                    const auto *data = event.find("data");
                    if (!type || *type != JsonValue{"MiraTaskAgentSettled"} || !data ||
                        !data->find("goal") || *data->find("goal") != JsonValue{"quartzproject"})
                        continue;
                    return reply(
                        R"({"memories":[{"kind":"episode","text":"quartzproject cobaltmarker","subject":"","value":"","citations":[)" +
                        to_json_string(*event.find("index")) +
                        R"(],"importance":{"uniqueness":0.9,"mira_relevance":0.8}}]})");
                }
            }
        }
        return reply(R"({"memories":[]})");
    }

  private:
    DeploymentScript &script_;
};

bool wait_for_events(const IEventStore &events, RuntimeId runtime, std::string type, int count) {
    const auto until = std::chrono::steady_clock::now() + 5s;
    do {
        auto sources = events.read_sources({type, runtime});
        int seen = 0;
        if (sources)
            for (const auto &source : sources.value().sources) {
                auto page = events.read({source.session, {}, 4096});
                if (page)
                    for (const auto &event : page.value().events)
                        if (event.payload.type == type && ++seen >= count)
                            return true;
            }
        std::this_thread::sleep_for(10ms);
    } while (std::chrono::steady_clock::now() < until);
    return false;
}

struct Deployment final {
    mira::testing::RuntimeExecutor owner{1};
    ServiceConfig config{.executor = owner.executor,
                         .data_directory = std::filesystem::temp_directory_path() /
                                           ("mira-m46-" + Id128::generate().to_string()),
                         .agent_id = Id128::generate(),
                         .routes = {},
                         .channel = {},
                         .environment = {},
                         .models = {{"main", {}, {}}},
                         .outward = {"main"},
                         .decision = {"main"},
                         .task = {"main"},
                         .memory = {"main"},
                         .tools = {},
                         .memory_bytes = 16 * 1024 * 1024,
                         .changed = {}};
    ~Deployment() {
        std::error_code ignored;
        std::filesystem::remove_all(config.data_directory, ignored);
    }
};

int storage_open_and_failure_recovery() {
    Deployment deployment;
    auto &config = deployment.config;
    const auto root = config.data_directory / config.agent_id.to_string();
    const auto unavailable = ManagedConversation::open(config);
    MIRA_CHECK(!unavailable && unavailable.error().code == ErrorCode::UnsupportedCapability);
    MIRA_CHECK(!std::filesystem::exists(config.data_directory));
    auto invalid = config;
    invalid.memory_bytes = 0;
    MIRA_CHECK(!ServiceStorage::open(invalid));
    invalid.memory_bytes = config.memory_bytes;
    invalid.agent_id = {};
    MIRA_CHECK(!ServiceStorage::open(invalid));
    MIRA_CHECK(!std::filesystem::exists(config.data_directory));

    std::filesystem::create_directories(root / "artifacts");
    std::ofstream(root / "artifacts" / "objects") << "not a directory";
    MIRA_CHECK(!ServiceStorage::open(config));
    std::filesystem::remove(root / "artifacts" / "objects");
    std::ofstream(root / "events") << "not a directory";
    MIRA_CHECK(!ServiceStorage::open(config));
    std::filesystem::remove(root / "events");
    std::filesystem::create_directory(root / "events");
    const auto log = root / "events" / "events.log";
    std::ofstream{log}.close();
    std::filesystem::resize_file(log, config.memory_bytes + 1);
    auto oversized = ServiceStorage::open(config);
    MIRA_CHECK(!oversized && oversized.error().code == ErrorCode::ResourceExhausted);
    MIRA_CHECK(std::filesystem::file_size(log) == config.memory_bytes + 1);
    std::filesystem::remove(log);

    ArtifactDescriptor descriptor;
    const std::string content = "persisted task evidence";
    {
        auto opened = ServiceStorage::open(config);
        MIRA_CHECK(opened);
        auto &storage = opened.value();
        auto task = storage.task_config();
        const auto capacity = storage.memory->capacity_snapshot();
        MIRA_CHECK(capacity && capacity.value().limit_bytes == config.memory_bytes);
        MIRA_CHECK(task.events == storage.role_config().events);
        MIRA_CHECK(task.events == storage.memory_config().events);
        auto writer = task.artifacts->begin({});
        MIRA_CHECK(writer && writer.value().write(content.data(), content.size()));
        auto committed = task.artifacts->commit(writer.value());
        MIRA_CHECK(committed);
        descriptor = committed.value();
        MIRA_CHECK(storage.close());
    }
    {
        auto other = config;
        other.agent_id = Id128::generate();
        auto opened = ServiceStorage::open(other);
        MIRA_CHECK(opened && !opened.value().task_config().artifacts->open(descriptor));
        MIRA_CHECK(opened.value().close());
    }
    config.routes.push_back({"another", "channel", "destination"});
    auto reopened = ServiceStorage::open(config);
    MIRA_CHECK(reopened);
    auto reader = reopened.value().task_config().artifacts->open(descriptor);
    MIRA_CHECK(reader && reader.value().size() == content.size());
    MIRA_CHECK(std::memcmp(reader.value().bytes().data(), content.data(), content.size()) == 0);
    MIRA_CHECK(!ServiceStorage::open(config));
    MIRA_CHECK(reopened.value().close());
    auto next = ServiceStorage::open(config);
    MIRA_CHECK(next && next.value().close());

    (void)config.executor.shutdown(true);
    auto stopped = ServiceStorage::open(config);
    MIRA_CHECK(!stopped && stopped.error().code == ErrorCode::InvalidState);
    SqliteGoalStoreOptions goals;
    goals.path = root / "goals.db";
    auto rejected_goals = SqliteGoalStore::open(config.executor, goals);
    MIRA_CHECK(!rejected_goals && rejected_goals.error().code == ErrorCode::Unavailable);
    SqliteMemoryStoreOptions memory;
    memory.path = root / "memory.db";
    auto rejected_memory = SqliteMemoryStore::open(config.executor, memory);
    MIRA_CHECK(!rejected_memory && rejected_memory.error().code == ErrorCode::Unavailable);
    return 0;
}

void use_storage(RoleFixture &fixture, const ServiceStorage &storage) {
    fixture.principal = storage.principal;
    fixture.roles = storage.role_config();
    fixture.tasks = storage.task_config();
}

int deployment_model_factory_failures() {
    Deployment deployment;
    DeploymentScript script;
    auto &config = deployment.config;
    auto opened = ServiceStorage::open(config);
    MIRA_CHECK(opened);
    const auto assemble = [&] { return ServiceAgents::assemble(config, opened.value()); };
    MIRA_CHECK(!assemble());
    config.models.front().create = [] { return std::shared_ptr<IModelProvider>{}; };
    MIRA_CHECK(!assemble());
    config.models.front().create = []() -> Result<std::shared_ptr<IModelProvider>> {
        throw std::runtime_error("private details");
    };
    auto failed = assemble();
    MIRA_CHECK(!failed && failed.error().safe_message == "model factory failed");
    config.models.front().create =
        mira::testing::scripted_provider(std::make_shared<DeploymentProvider>(script));
    MIRA_CHECK(!assemble());
    config.models.front().create = [&]() -> std::shared_ptr<IModelProvider> {
        return std::make_shared<DeploymentProvider>(script);
    };
    script.profile.capabilities.strict_json_schema.supported = false;
    MIRA_CHECK(!assemble());
    script.profile.capabilities.strict_json_schema.supported = true;
    auto ready = assemble();
    MIRA_CHECK(ready && !script.inferred);
    auto processor = make_model_memory_agent(config.executor, *ready.value().memory.model);
    script.profile.model_selector += "-changed";
    MemoryAgentInput input;
    input.mode = MemoryAgentMode::Record;
    auto changed = processor(input, OperationContext{});
    MIRA_CHECK(!changed && changed.error().domain_code ==
                               static_cast<std::int32_t>(ModelDomainCode::CapabilityMismatch));
    MIRA_CHECK(!script.inferred);
    return 0;
}

ModelEntry scripted_entry(std::string key, DeploymentScript &script) {
    return {key, key + " description", [&script]() -> std::shared_ptr<IModelProvider> {
                return std::make_shared<DeploymentProvider>(script);
            }};
}

int autonomous_role_models() {
    Deployment deployment;
    auto &config = deployment.config;
    DeploymentScript chat, social, planner, worker, expert, notebook, archive;
    chat.profile.capabilities.strict_json_schema.supported = false;
    notebook.profile.capabilities.function_tools.supported = false;
    archive.profile.capabilities.function_tools.supported = false;
    config.models = {scripted_entry("chat", chat),      scripted_entry("social", social),
                     scripted_entry("plan", planner),   scripted_entry("worker", worker),
                     scripted_entry("expert", expert),  scripted_entry("notebook", notebook),
                     scripted_entry("archive", archive)};
    config.outward = {"chat", true, {"social"}};
    config.decision = {"plan"};
    config.task = {"worker", true, {"expert"}};
    config.memory = {"notebook", true, {"archive"}};
    config.environment = std::make_shared<adapters::simulator::SimulatorEnvironment>();
    chat.outward->resolve_tool_names = social.outward->resolve_tool_names = true;
    planner.decision->resolve_tool_names = expert.task->resolve_tool_names = true;
    chat.outward->script = {commitment_tool_call("list_models", "{}"),
                            commitment_tool_call("select_model", R"({"model":"social"})")};
    social.outward->script = {send_message_call("decision", "choose workers"), text_response("ok")};
    planner.decision->script = {
        commitment_tool_call("create_task", R"({"goal":"special work","model":"expert"})"),
        create_task_call("normal work"), text_response("created")};
    expert.task->blocked = true;
    expert.task->script = {commitment_tool_call("select_model", R"({"model":"worker"})")};
    const auto done = text_response(R"({"action":"done","reason":"done"})");
    worker.task->script = {done, done};
    notebook.memory_reply = R"({"memories":[],"next_model":"archive"})";
    archive.memory_reply = R"({"memories":[],"next_model":""})";
    auto opened = ServiceStorage::open(config);
    MIRA_CHECK(opened);
    auto &storage = opened.value();
    {
        auto invalid = config;
        invalid.task.initial = "chat";
        MIRA_CHECK(!ServiceAgents::assemble(invalid, storage));
        invalid.task.initial = "worker";
        invalid.memory.candidates = {"missing"};
        MIRA_CHECK(!ServiceAgents::assemble(invalid, storage));
        auto agents = ServiceAgents::assemble(config, storage);
        MIRA_CHECK(agents);
        auto process = make_model_memory_agent(config.executor, *agents.value().memory.model);
        MemoryAgentInput record;
        record.mode = MemoryAgentMode::Record;
        MIRA_CHECK(process(record, {}));
        MIRA_CHECK(process(record, {}));
        MIRA_CHECK(notebook.inferred == 1 && archive.inferred == 1);
        auto runtime = std::make_unique<MiraRuntime>(config.executor, storage.runtime_id);
        MIRA_CHECK(runtime->initialize(config.environment, 3s, storage.principal));
        agents.value().tasks.verifier_factory =
            [](const TaskSnapshot &) -> std::shared_ptr<ILoopVerifier> {
            return std::make_shared<ModelDoneVerifier>();
        };
        MIRA_CHECK(std::move(agents).value().configure(*runtime));
        MIRA_CHECK(runtime->accept_external_agent_message({"external", "persistentmarker"}));
        const bool started = expert.task->wait_entered();
        const bool parallel = worker.task->wait_entered();
        expert.task->release();
        MIRA_CHECK(started && parallel);
        MIRA_CHECK(wait_for_events(*storage.events, storage.runtime_id, "MiraTaskAgentSettled", 2));
        MIRA_CHECK(
            wait_for_events(*storage.events, storage.runtime_id, "MiraAgentRoleLoopSettled", 2));
        MIRA_CHECK(runtime->finish_shutdown().clean);
    }
    MIRA_CHECK(storage.close());
    const auto before = chat.outward->recorded();
    const auto after = social.outward->recorded();
    MIRA_CHECK(before.size() == 2 && after.size() == 2);
    MIRA_CHECK(before.front().task_id == after.front().task_id);
    MIRA_CHECK(request_text(after.front()).find("persistentmarker") != std::string::npos);
    bool listed = false, selected = false;
    for (const auto &item : after.front().input)
        for (const auto &part : item.content)
            if (const auto *tool = std::get_if<ToolResultPart>(&part)) {
                if (tool->result.find("models")) {
                    const auto values = to_json_string(tool->result);
                    MIRA_CHECK(values.find("social description") != std::string::npos);
                    MIRA_CHECK(values.find("expert") == std::string::npos);
                    listed = true;
                }
                selected |= tool->result.find("next_model") != nullptr;
            }
    MIRA_CHECK(listed && selected);
    const auto decisions = planner.decision->recorded();
    MIRA_CHECK(decisions.size() == 3);
    for (const auto &tool : decisions.front().tools)
        MIRA_CHECK(tool.wire_name != "select_model" && tool.wire_name != "list_models");
    const auto assigned = expert.task->recorded();
    const auto normal = worker.task->recorded();
    MIRA_CHECK(assigned.size() == 1 && normal.size() == 2);
    MIRA_CHECK(assigned.front().task_id != normal.front().task_id);
    MIRA_CHECK(assigned.front().task_id == normal.back().task_id);
    MIRA_CHECK(request_text(normal.back()).find("special work") != std::string::npos);
    // Stable host keys survive fresh provider IDs. Withdrawal resets only that role.
    social.profile.id = ModelProfileId::generate();
    config.task = {"expert", true, {"worker"}};
    auto reopened = ServiceStorage::open(config);
    MIRA_CHECK(reopened);
    auto restored = ServiceAgents::assemble(config, reopened.value());
    MIRA_CHECK(restored &&
               restored.value().roles.loop.outward->current().profile->id == social.profile.id);
    MIRA_CHECK(restored.value().roles.loop.decision->current().key == "plan");
    MIRA_CHECK(restored.value().memory.model->models->current().key == "archive");
    MIRA_CHECK(restored.value().tasks.models->current().key == "expert");
    auto resumed = restored.value().tasks.models->for_task(
        assigned.front().task_id, "expert", reopened.value().events, reopened.value().runtime_id);
    MIRA_CHECK(resumed && resumed.value()->current().key == "worker");
    auto invalid = config;
    invalid.outward.candidates.clear();
    invalid.memory.initial = "missing";
    MIRA_CHECK(!ServiceAgents::assemble(invalid, reopened.value()));
    auto unchanged = ServiceAgents::assemble(config, reopened.value());
    MIRA_CHECK(unchanged && unchanged.value().roles.loop.outward->current().key == "social");
    config.outward.candidates.clear();
    auto withdrawn = ServiceAgents::assemble(config, reopened.value());
    MIRA_CHECK(withdrawn && withdrawn.value().roles.loop.outward->current().key == "chat");
    MIRA_CHECK(withdrawn.value().memory.model->models->current().key == "archive");
    config.outward.candidates.push_back("social");
    auto offered = ServiceAgents::assemble(config, reopened.value());
    MIRA_CHECK(offered && offered.value().roles.loop.outward->current().key == "chat");
    config.outward = {"plan", true, {"chat", "social"}};
    auto new_default = ServiceAgents::assemble(config, reopened.value());
    MIRA_CHECK(new_default && new_default.value().roles.loop.outward->current().key == "plan");
    return 0;
}

int unattended_record_and_business_recall_after_reopen() {
    Deployment deployment;
    auto &config = deployment.config;
    DeploymentScript script;
    config.environment = std::make_shared<adapters::simulator::SimulatorEnvironment>();
    config.models.front().create = [&]() -> std::shared_ptr<IModelProvider> {
        return std::make_shared<DeploymentProvider>(script);
    };
    const auto configure = [&](MiraRuntime &runtime,
                               const ServiceStorage &storage) -> Result<void> {
        if (auto ready = runtime.initialize(config.environment, 3s, storage.principal); !ready)
            return ready.error();
        auto agents = ServiceAgents::assemble(config, storage);
        if (!agents)
            return agents.error();
        agents.value().roles.loop.memory_time_window = 1ms;
        agents.value().roles.loop.memory_time_scan_interval = 50ms;
        agents.value().tasks.verifier_factory =
            [](const TaskSnapshot &) -> std::shared_ptr<ILoopVerifier> {
            return std::make_shared<ModelDoneVerifier>();
        };
        return std::move(agents).value().configure(runtime);
    };
    // Seed unfinished work with memory deliberately offline, then use the service binding.
    std::weak_ptr<ILoopVerifier> previous_verifier;
    {
        auto opened = ServiceStorage::open(config);
        MIRA_CHECK(opened);
        auto &storage = opened.value();
        RoleFixture first({}, storage.runtime_id, &config.executor);
        use_storage(first, storage);
        first.verifier = std::make_shared<ModelDoneVerifier>();
        previous_verifier = first.verifier;
        first.outward->script = {send_message_call("decision", "create work"),
                                 text_response("sent")};
        first.decision->script = {create_task_call("quartzproject"), text_response("created")};
        MIRA_CHECK(first.configure(true));
        MIRA_CHECK(first.runtime->accept_external_agent_message({"start", "begin"}));
        MIRA_CHECK(wait_for_events(*storage.events, storage.runtime_id, "MiraTaskAgentSettled", 1));
        MIRA_CHECK(
            wait_for_events(*storage.events, storage.runtime_id, "MiraAgentRoleLoopSettled", 2));
        MIRA_CHECK(first.runtime->request_shutdown());
        MIRA_CHECK(!first.runtime->accept_external_agent_message({"late", "closed"}));
        MIRA_CHECK(first.runtime->finish_shutdown().clean);
        first.runtime.reset();
        MIRA_CHECK(storage.close());
    }
    MIRA_CHECK(previous_verifier.expired());
    MIRA_CHECK(config.executor.get_completion_status().is_running);
    {
        auto opened = ServiceStorage::open(config);
        MIRA_CHECK(opened);
        auto &storage = opened.value();
        auto restart = std::make_unique<MiraRuntime>(config.executor, storage.runtime_id);
        MIRA_CHECK(configure(*restart, storage));
        MIRA_CHECK(wait_for_events(*storage.events, storage.runtime_id,
                                   "MiraAgentRoleMemoryTimeWindowRecorded", 2));
        MIRA_CHECK(restart->finish_shutdown().clean);
        restart.reset();
        MIRA_CHECK(storage.close());
        MIRA_CHECK(script.memory_calls > 0 && script.memory_calls == script.inferred);
    }
    const auto recorded = script.memory_calls.load();
    auto opened = ServiceStorage::open(config);
    MIRA_CHECK(opened);
    auto &storage = opened.value();
    auto next = std::make_unique<MiraRuntime>(config.executor, storage.runtime_id);
    script.outward->resolve_tool_names = script.decision->resolve_tool_names = true;
    script.outward->script = {send_message_call("decision", "quartzproject"),
                              text_response("sent")};
    script.decision->script = {create_task_call("quartzproject"), text_response("created")};
    script.task->script = {text_response(R"({"action":"done","reason":"task verified"})")};
    MIRA_CHECK(configure(*next, storage));
    std::this_thread::sleep_for(200ms);
    MIRA_CHECK(script.memory_calls == recorded);
    MIRA_CHECK(next->accept_external_agent_message({"resume", "quartzproject"}));
    MIRA_CHECK(wait_for_events(*storage.events, storage.runtime_id, "MiraTaskAgentSettled", 2));
    MIRA_CHECK(wait_for_events(*storage.events, storage.runtime_id, "MiraAgentRoleLoopSettled", 4));
    MIRA_CHECK(next->finish_shutdown().clean);
    next.reset();
    MIRA_CHECK(storage.close());
    // Two startup profile reads; each actual inference gets its own provider.
    MIRA_CHECK(script.created == script.inferred + 2);
    for (const auto &probe : {script.outward, script.decision, script.task}) {
        const auto requests = probe->recorded();
        MIRA_CHECK(!requests.empty() && requests.front().profile_id == script.profile.id);
        const auto text = request_text(requests.front());
        MIRA_CHECK(text.find("cobaltmarker") != std::string::npos);
        MIRA_CHECK(text.find("unverified") != std::string::npos);
    }
    return 0;
}

int deployment_commitment_reopens_without_duplicate_wake() {
    Deployment deployment;
    auto &config = deployment.config;
    {
        auto opened = ServiceStorage::open(config);
        MIRA_CHECK(opened);
        auto &storage = opened.value();
        const GoalOwner owner{storage.principal.tenant_id, storage.principal.user_id};
        const auto now = std::chrono::time_point_cast<std::chrono::milliseconds>(
            std::chrono::system_clock::now());
        const auto definition = [&](std::string title) {
            return GoalDefinition{GoalKind::Commitment, std::move(title),
                                  EventId::generate(),  now - 1h,
                                  now - 1min,           now + 1h};
        };
        MIRA_CHECK(
            storage.goals->create({owner, Id128::generate()}, definition("deployment reminder")));
        MIRA_CHECK(storage.goals->create({{owner.tenant, UserId::generate()}, Id128::generate()},
                                         definition("other deployment")));
        MIRA_CHECK(storage.close());
    }
    for (bool reopened : {false, true}) {
        auto opened = ServiceStorage::open(config);
        MIRA_CHECK(opened);
        auto &storage = opened.value();
        RoleFixture fixture({}, storage.runtime_id, &config.executor);
        use_storage(fixture, storage);
        fixture.decision->script = {commitment_tool_call("commitment_list", "{}"),
                                    text_response("leave it pending")};
        MIRA_CHECK(fixture.configure());
        if (!reopened)
            MIRA_CHECK(wait_for_events(*storage.events, storage.runtime_id,
                                       "MiraAgentRoleLoopSettled", 1));
        else
            std::this_thread::sleep_for(100ms);
        MIRA_CHECK(fixture.runtime->finish_shutdown().clean);
        fixture.runtime.reset();
        const auto sources =
            storage.events->read_sources({"MiraAgentMessageDelivered", storage.runtime_id});
        MIRA_CHECK(sources && sources.value().sources.size() == 1);
        const auto page = storage.events->read({sources.value().sources.front().session, {}, 4096});
        MIRA_CHECK(page && std::count_if(page.value().events.begin(), page.value().events.end(),
                                         [](const auto &event) {
                                             return event.payload.type ==
                                                    "MiraAgentMessageDelivered";
                                         }) == 1);
        MIRA_CHECK(storage.close());
        MIRA_CHECK(fixture.outward->recorded().empty());
        const auto requests = fixture.decision->recorded();
        MIRA_CHECK(requests.size() == (reopened ? 0 : 2));
        if (!reopened) {
            const auto text = request_text(requests.back());
            MIRA_CHECK(text.find("deployment reminder") != std::string::npos);
            MIRA_CHECK(text.find("other deployment") == std::string::npos);
        }
    }
    return 0;
}

int decision_may_create_work_on_due_or_self_wake() {
    for (bool defer : {false, true}) {
        mira::testing::GoalFixture goals(8, 8);
        MIRA_CHECK(goals.reopen());
        const GoalKey key{goals.owner, Id128::generate()};
        MIRA_CHECK(
            goals.store->create(key, {GoalKind::Commitment, "check status", EventId::generate(),
                                      goals.now - 1h, goals.now - 1min, goals.now + 1h}));
        RoleFixture fixture({}, {}, &goals.executor);
        fixture.principal.tenant_id = goals.owner.tenant;
        fixture.principal.user_id = goals.owner.user;
        fixture.roles.commitments = SqliteCommitmentService::for_deployment(*goals.store);
        if (defer) {
            fixture.decision->script = {
                send_message_call_at("self", "revisit", Timestamp::now().wall + 300ms),
                text_response("consider later")};
        }
        fixture.decision->script.push_back(create_task_call("check status"));
        fixture.decision->script.push_back(text_response("created"));
        MIRA_CHECK(fixture.configure(true));
        MIRA_CHECK(fixture.roles_log->wait("MiraTaskAgentSettled"));
        MIRA_CHECK(fixture.runtime->finish_shutdown().clean);
        MIRA_CHECK(fixture.task->recorded().size() == 1 && fixture.outward->recorded().empty());
        MIRA_CHECK(fixture.roles_log->count("MiraAgentMessageDelivered") == (defer ? 2 : 1));
        MIRA_CHECK(goals.store->read(key).value()->state == GoalState::Pending);
    }
    return 0;
}

int two_due_occurrences_wake_only_decision() {
    mira::testing::GoalFixture goals(8, 8);
    MIRA_CHECK(goals.reopen());
    const GoalKey key{goals.owner, Id128::generate()};
    const auto first = goals.now - 1h - 1s;
    MIRA_CHECK(goals.store->create_plan(key, {"hourly", EventId::generate(), first, 1h}));
    const auto runtime = RuntimeId::generate();
    auto events = std::make_shared<SubagentTestLog>();
    for (bool reopened : {false, true}) {
        MIRA_CHECK(goals.reopen());
        RoleFixture fixture(events, runtime, &goals.executor);
        fixture.principal.tenant_id = goals.owner.tenant;
        fixture.principal.user_id = goals.owner.user;
        fixture.roles.commitments = SqliteCommitmentService::for_deployment(*goals.store);
        fixture.decision->script = {text_response("no work"), text_response("still no work")};
        MIRA_CHECK(fixture.configure(true));
        MIRA_CHECK(events->wait("MiraAgentMessageDelivered", 2));
        MIRA_CHECK(events->wait("MiraAgentRoleLoopSettled"));
        for (int i = 0; i < 300; ++i) {
            const auto plan = goals.store->read_plan(key);
            MIRA_CHECK(plan && plan.value());
            if (plan.value()->next_at == first + 2h)
                break;
            std::this_thread::sleep_for(10ms);
        }
        MIRA_CHECK(fixture.runtime->finish_shutdown().clean);
        MIRA_CHECK(events->count("MiraAgentMessageDelivered") == 2);
        MIRA_CHECK(fixture.outward->recorded().empty() && fixture.task->recorded().empty());
        MIRA_CHECK(fixture.decision->recorded().empty() == reopened);
        MIRA_CHECK(goals.store->read_plan(key).value()->next_at == first + 2h);
        for (auto at : {first, first + 1h}) {
            const GoalOccurrenceKey occurrence{key, 1, at};
            MIRA_CHECK(goals.store->read_occurrence(occurrence).value());
            MIRA_CHECK(!goals.store->read_occurrence_dispatch(occurrence).value());
        }
    }
    return 0;
}

class TapVerifier final : public ILoopVerifier {
  public:
    explicit TapVerifier(const adapters::simulator::SimulatorEnvironment &env) : env_(env) {}
    Assessment verify(const Observation &fresh, const DecisionCandidate &,
                      const JournaledActionResult *operation) override {
        if (fresh.id.is_nil() || fresh.id == last)
            return {Verdict::Invalid};
        last = fresh.id;
        const auto inputs = env_.executed_inputs();
        const bool tapped = inputs.size() == 1;
        if (!operation)
            return {tapped ? Verdict::Satisfied : Verdict::NotSatisfied};
        matched = tapped && !operation->action_id.is_nil() &&
                  inputs.front().action_id == operation->action_id &&
                  inputs.front().observed_epoch == fresh.environment_epoch;
        // A satisfied goal cannot independently establish this action's effect.
        if (!confirm)
            return {Verdict::Satisfied, false};
        return {Verdict::NotSatisfied, matched};
    }
    const adapters::simulator::SimulatorEnvironment &env_;
    ObservationId last;
    bool confirm = true;
    bool matched = false;
};

int task_effect_and_goal_are_independent() {
    for (bool confirm : {false, true}) {
        Deployment deployment;
        auto &config = deployment.config;
        DeploymentScript script;
        config.models = {scripted_entry("main", script)};
        auto environment = std::make_shared<adapters::simulator::SimulatorEnvironment>();
        config.environment = environment;
        auto verifier = std::make_shared<TapVerifier>(*environment);
        verifier->confirm = confirm;
        script.outward->resolve_tool_names = script.decision->resolve_tool_names = true;
        script.outward->script = {send_message_call("decision", "start work"), text_response("ok")};
        script.decision->script = {create_task_call(), text_response("created")};
        script.task->script = {
            text_response(R"({"action":"done","reason":"premature"})"),
            text_response(R"({"action":"tap","x":0.4,"y":0.6,"reason":"first"})"),
            text_response(R"({"action":"done","reason":"checked"})")};
        SessionId session;
        {
            auto opened = ServiceStorage::open(config);
            MIRA_CHECK(opened);
            auto &storage = opened.value();
            auto agents = ServiceAgents::assemble(config, storage);
            MIRA_CHECK(agents);
            agents.value().tasks.verifier_factory =
                [verifier](const TaskSnapshot &) -> std::shared_ptr<ILoopVerifier> {
                return verifier;
            };
            MiraRuntime runtime(config.executor, storage.runtime_id);
            auto initialized = runtime.initialize(config.environment, 3s, storage.principal);
            MIRA_CHECK(initialized);
            session = initialized.value();
            MIRA_CHECK(std::move(agents).value().configure(runtime));
            MIRA_CHECK(runtime.accept_external_agent_message({"external", "start"}));
            MIRA_CHECK(
                wait_for_events(*storage.events, storage.runtime_id, "MiraTaskAgentSettled", 1));
            MIRA_CHECK(runtime.finish_shutdown().clean);
        }
        const auto inputs = environment->executed_inputs();
        MIRA_CHECK(verifier->matched && inputs.size() == 1);
        MIRA_CHECK(script.task->recorded().size() == (confirm ? 3 : 2));
        const auto id = inputs.front().action_id.to_string();
        auto reopened = ServiceStorage::open(config);
        MIRA_CHECK(reopened);
        auto page = reopened.value().events->read({session, {}, 4096});
        MIRA_CHECK(page);
        std::vector<std::string> history;
        std::string settlement;
        for (const auto &event : page.value().events) {
            const auto &[type, data, classification] = event.payload;
            if (type == "ActionPrepared" || type == "ActionDispatchStarted" ||
                type == "ActionReceipt" || type == "VerificationResult") {
                MIRA_CHECK(data.find(id) != std::string::npos);
                history.push_back(type);
            }
            if (type == "TaskStageSettled")
                history.push_back(type);
            if (type == "MiraTaskAgentSettled")
                settlement = data;
        }
        std::vector<std::string> expected{"ActionPrepared", "ActionDispatchStarted",
                                          "ActionReceipt"};
        if (confirm) {
            expected.push_back("VerificationResult");
            expected.push_back("TaskStageSettled");
        }
        MIRA_CHECK(history == expected);
        MIRA_CHECK(settlement.find("settlement_error") == std::string::npos);
        MIRA_CHECK(settlement.find(confirm ? "Completed" : "Failed") != std::string::npos);
    }
    return 0;
}

int task_input_withdrawn_before_execution() {
    for (bool cancel : {false, true}) {
        bool withdrawn = false;
        std::string settlement;
        RoleFixture fixture;
        fixture.roles_log->acknowledge_durability = true;
        fixture.roles_log->on_append = [&](const AppendRequest &event) {
            if (event.payload.type == "MiraTaskAgentSettled")
                settlement = event.payload.data;
            if (event.payload.type != "ActionDispatchStarted")
                return;
            if (cancel) {
                auto command = fixture.runtime->cancel_task(*event.task_id);
                if (command) {
                    auto result = command.value().outcome(3s);
                    withdrawn = result && result.value().status == SettlementStatus::Applied;
                }
            } else {
                fixture.environment->invalidate_epoch("display changed before execution");
                withdrawn = true;
            }
        };
        fixture.outward->script = {send_message_call("decision", "start work"),
                                   text_response("ok")};
        fixture.decision->script = {create_task_call(), text_response("created")};
        fixture.task->script = {
            text_response(R"({"action":"tap","x":0.4,"y":0.6,"reason":"first"})"),
            text_response(R"({"action":"fail","reason":"display changed"})")};
        MIRA_CHECK(fixture.configure(true));
        MIRA_CHECK(fixture.runtime->accept_external_agent_message({"external", "start"}));
        MIRA_CHECK(fixture.roles_log->wait("MiraTaskAgentSettled"));
        MIRA_CHECK(fixture.runtime->finish_shutdown().clean);
        MIRA_CHECK(withdrawn && fixture.environment->executed_inputs().empty());
        MIRA_CHECK(settlement.find("settlement_error") == std::string::npos);
        MIRA_CHECK(settlement.find(cancel ? "Cancelled" : "Failed") != std::string::npos);
        MIRA_CHECK(fixture.roles_log->count("ActionReceipt") == (cancel ? 0 : 1));
        MIRA_CHECK(fixture.roles_log->count("VerificationResult") == 0);
        MIRA_CHECK(fixture.task->recorded().size() == (cancel ? 1 : 2));
    }
    return 0;
}

int stage_records_before_task_completion() {
    mira::testing::MemoryAgentFixture memory;
    std::atomic<int> stages{}, completions{};
    RoleFixture fixture({}, {}, &memory.executor);
    fixture.principal = memory.principal;
    fixture.outward->script = {send_message_call("decision", "start work"), text_response("ok"),
                               text_response("update received")};
    fixture.decision->script = {create_task_call(), text_response("created")};
    fixture.task->script = {send_message_call("outward", "task update"),
                            text_response(R"({"action":"done","reason":"task finished"})")};
    fixture.roles_log->on_append = [&](const AppendRequest &request) {
        if (request.payload.type == "TaskStageSettled") {
            const std::lock_guard lock(fixture.task->mutex);
            fixture.task->blocked = true;
        }
    };
    MIRA_CHECK(fixture.configure(true));
    MemoryAgentRuntimeConfig config;
    config.memory = memory.memory;
    config.events = fixture.roles_log;
    config.processor = [&](const MemoryAgentInput &input,
                           const OperationContext &) -> Result<MemoryAgentProposal> {
        for (const auto &event : input.events) {
            if (event.payload.type == "TaskStageSettled")
                ++stages;
            if (event.payload.type == "MiraTaskAgentSettled")
                ++completions;
        }
        return MemoryAgentProposal{};
    };
    MIRA_CHECK(fixture.runtime->configure_memory_agent_service(std::move(config)));
    MIRA_CHECK(fixture.runtime->accept_external_agent_message({"stage", "begin"}));
    MIRA_CHECK(fixture.roles_log->wait("TaskStageSettled"));
    const auto wait = [](const std::atomic<int> &count) {
        const auto until = std::chrono::steady_clock::now() + 3s;
        while (!count && std::chrono::steady_clock::now() < until)
            std::this_thread::sleep_for(10ms);
        return count.load();
    };
    MIRA_CHECK(wait(stages) == 1);
    MIRA_CHECK(fixture.roles_log->count("MiraTaskAgentSettled") == 0);
    fixture.task->release();
    MIRA_CHECK(wait(completions) == 1);
    MIRA_CHECK(fixture.runtime->finish_shutdown().clean);
    MIRA_CHECK(stages == 1 && completions == 1);
    return 0;
}

int executor_rejection_is_visible_before_inference() {
    kairo::Executor executor;
    MIRA_CHECK(executor.initialize(kairo::ExecutorConfig{}));
    mira::testing::ConversationFixture model;
    auto events = std::make_shared<SubagentTestLog>();
    auto probe = std::make_shared<SubagentProbe>();
    AgentRoleRuntimeConfig roles(events);
    roles.loop.outward = roles.loop.decision = std::make_shared<AgentModels>(
        model.profile_, mira::testing::scripted_provider(
                            std::make_shared<SubagentProbeProvider>(*model.profile_, probe)));
    roles.loop.tools = model.registry_;
    auto role = std::make_shared<AgentRoleRuntime>(executor, RuntimeId::generate(),
                                                   std::move(roles), PrincipalContext{});
    MIRA_CHECK(role->initialize());
    (void)executor.shutdown(true);
    auto rejected = role->accept_external({"reject", "hello"});
    MIRA_CHECK(!rejected && rejected.error().code == ErrorCode::ResourceExhausted);
    MIRA_CHECK(events->count("MiraAgentRoleLoopRejected") == 1);
    MIRA_CHECK(probe->recorded().empty());
    MIRA_CHECK(role->close(1s));
    return 0;
}

int late_publication_does_not_resume_cancelled_inference() {
    std::promise<void> started, resume;
    auto release = resume.get_future().share();
    std::atomic<int> calls{};
    RoleFixture fixture;
    fixture.outward->script = {publish_external_call("specific target", "one message"),
                               text_response("not to be inferred")};
    const auto publisher = [&](const ExternalPublicationRequest &,
                               const OperationContext &) -> Result<JsonValue> {
        if (++calls == 1)
            started.set_value();
        (void)release.wait_for(3s);
        return JsonValue{JsonValue::Object{{"state", "delivered"}}};
    };
    MIRA_CHECK(fixture.configure(false, {}, {}, {}, publisher));
    MIRA_CHECK(fixture.runtime->accept_external_agent_message({"external", "start"}));
    MIRA_CHECK(started.get_future().wait_for(3s) == std::future_status::ready);
    MIRA_CHECK(fixture.runtime->cancel_agent_role_turns());
    resume.set_value();
    MIRA_CHECK(fixture.roles_log->wait("MiraAgentRoleLoopSettled"));
    MIRA_CHECK(fixture.runtime->finish_shutdown().clean);
    MIRA_CHECK(calls == 1 && fixture.outward->recorded().size() == 1);
    MIRA_CHECK(fixture.roles_log->count("MiraAgentRoleCheckpoint") == 0);
    MIRA_CHECK(fixture.roles_log->count("ToolExecuted") == 1);
    return 0;
}

} // namespace

int main() {
    MIRA_CHECK(storage_open_and_failure_recovery() == 0);
    MIRA_CHECK(deployment_model_factory_failures() == 0);
    MIRA_CHECK(autonomous_role_models() == 0);
    MIRA_CHECK(task_effect_and_goal_are_independent() == 0);
    MIRA_CHECK(task_input_withdrawn_before_execution() == 0);
    MIRA_CHECK(two_due_occurrences_wake_only_decision() == 0);
    MIRA_CHECK(decision_may_create_work_on_due_or_self_wake() == 0);
    MIRA_CHECK(executor_rejection_is_visible_before_inference() == 0);
    MIRA_CHECK(late_publication_does_not_resume_cancelled_inference() == 0);
    MIRA_CHECK(stage_records_before_task_completion() == 0);
    MIRA_CHECK(unattended_record_and_business_recall_after_reopen() == 0);
    MIRA_CHECK(deployment_commitment_reopens_without_duplicate_wake() == 0);
    return 0;
}
