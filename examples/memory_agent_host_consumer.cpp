#include <mira/adapters/simulator/simulator_environment.hpp>
#include <mira/agent_persona.hpp>
#include <mira/interaction_coordinator.hpp>
#include <mira/memory_agent.hpp>
#include <mira/memory_recording_report.hpp>
#include <mira/sqlite_memory_store.hpp>

#include <kairo/executor.hpp>

#include <algorithm>
#include <filesystem>
#include <future>
#include <iostream>

namespace {
using namespace mira;
using namespace std::chrono_literals;

class InspectingProvider final : public IModelProvider {
  public:
    InspectingProvider() {
        profile_.id = ModelProfileId::generate();
        profile_.display_name = "offline-memory-host";
        profile_.endpoint_origin = "https://offline-memory.invalid";
        profile_.api_prefix = "/v1";
        profile_.model_selector = "offline-memory-fixture";
        profile_.capabilities.text = {true, CapabilityEvidence::FixtureVerified, "offline only"};
        profile_.default_data_policy.store = false;
    }
    InspectingProvider(ModelProfile profile, std::string answer)
        : profile_(std::move(profile)), answer_(std::move(answer)) {}
    const ModelProfile &profile() const override { return profile_; }
    Result<ModelResponse> infer(const ModelRequest &request, const OperationContext &,
                                const ProviderInferOptions &) override {
        requests.push_back(request);
        ModelResponse response;
        response.contract_version = request.contract_version;
        response.request_id = request.request_id;
        response.operation_id = request.operation_id;
        response.profile_id = profile_.id;
        response.status = ModelCompletionStatus::Completed;
        MessageOutput message;
        OutputTextPart answer;
        answer.text = answer_;
        message.content.emplace_back(std::move(answer));
        response.output.emplace_back(std::move(message));
        response.usage.quality = UsageQuality::ProviderReported;
        response.usage.input_tokens = 16;
        response.usage.output_tokens = 4;
        return response;
    }
    std::vector<ModelRequest> requests;

  private:
    ModelProfile profile_;
    std::string answer_ = "offline request inspected";
};

OperationContext context_for(const AgentLoopSpec &spec) {
    auto context = make_control_context();
    context.task = spec.task_id;
    context.session = spec.session_id;
    context.task_epoch = spec.task_epoch;
    context.deadline = std::chrono::steady_clock::now() + 5s;
    return context;
}
std::string text(const ModelRequest &request) {
    std::string result;
    for (const auto &item : request.input)
        for (const auto &part : item.content)
            if (const auto *value = std::get_if<TextPart>(&part))
                result += value->text + "\n";
    return result;
}

bool run(kairo::Executor &executor, const std::filesystem::path &root) {
    auto events = std::make_shared<FileEventStore>(root / "events");
    SqliteMemoryStoreOptions options;
    options.path = root / "memory.db";
    auto opened = SqliteMemoryStore::open(executor, options);
    if (!opened)
        return false;
    auto memory = std::shared_ptr<SqliteMemoryStore>{std::move(opened).value()};
    const auto runtime_id = RuntimeId::generate();
    MemoryAgentConfig memory_config;
    memory_config.artifacts = std::make_shared<FileArtifactStore>(root / "artifacts");
    memory_config.max_records = 20;
    memory_config.recall_groups = {
        {{MemoryKind::Episode}, 4, 4096},
        {{MemoryKind::EnvironmentFact, MemoryKind::ApplicationFact}, 6, 8192},
        {{MemoryKind::Procedure, MemoryKind::SkillHint, MemoryKind::RecoveryLesson}, 6, 8192},
        {{MemoryKind::Preference}, 4, 4096},
    };
    MiraRuntime runtime;
    if (!runtime.initialize())
        return false;
    struct RuntimeOwner final {
        MiraRuntime &runtime;
        ~RuntimeOwner() {
            if (auto shutdown = runtime.request_shutdown(); shutdown)
                (void)shutdown.value().outcome(5s);
            (void)runtime.finish_shutdown();
        }
    } owner{runtime};
    auto service = std::make_shared<MemoryAgentService>(executor, memory, events, runtime_id,
                                                        MemoryAgentProcessor{}, memory_config);
    InteractionCoordinator coordinator({}, runtime, executor);
    coordinator.set_event_store(events, runtime_id);
    auto environment = std::make_shared<adapters::simulator::SimulatorEnvironment>();
    coordinator.set_environment_provider([environment]() -> Result<std::shared_ptr<IEnvironment>> {
        return std::shared_ptr<IEnvironment>{environment};
    });
    coordinator.set_route_resolver(
        [](const InputEnvelope &, const PrincipalState &) -> std::optional<RouteSuggestion> {
            RouteSuggestion suggestion;
            suggestion.intent = RouteIntent::NewTask;
            return suggestion;
        });
    if (!coordinator.set_memory_service(service) || !coordinator.initialize())
        return false;
    PrincipalContext principal;
    principal.tenant_id = TenantId::generate();
    principal.user_id = UserId::generate();
    principal.host_id = HostInstanceId::generate();
    principal.identity_version = 1;
    principal.auth_strength = AuthenticationStrength::Strong;
    CapabilityGrant grant;
    grant.capability = "mira.interaction.input";
    grant.source = GrantSource::Host;
    grant.version = 1;
    principal.grants.push_back(grant);
    grant.capability = "mira.memory.manage";
    principal.grants.push_back(grant);
    const auto input = [&](std::string id, std::string content) {
        InputEnvelope envelope;
        envelope.principal = principal;
        envelope.input_id = std::move(id);
        envelope.content = std::move(content);
        return envelope;
    };
    auto first = coordinator.submit_input(input("first", "plan volume adjustment"));
    auto second = coordinator.submit_input(input("second", "inspect network configuration"));
    if (!first || !second || !first.value().task_id || !second.value().task_id ||
        first.value().task_id == second.value().task_id) {
        std::cerr << "memory host: input routing failed\n";
        return false;
    }
    auto provider = std::make_shared<InspectingProvider>();
    std::vector<MemoryWorkBinding> bindings;
    for (const auto &disposition : {first.value(), second.value()}) {
        const auto snapshot = runtime.task_snapshot(*disposition.task_id);
        if (!snapshot)
            return false;
        MemoryWorkBinding binding;
        binding.principal = principal;
        binding.work = {*disposition.task_id, *disposition.session_id, snapshot.value().epoch,
                        disposition.input_id == "first" ? "plan volume adjustment"
                                                        : "inspect network configuration",
                        provider->profile().id};
        binding.scopes = {memory_session_scope(principal, binding.work.session_id)};
        bindings.push_back(std::move(binding));
    }
    ModelRouter router;
    router.register_profile(std::make_shared<const ModelProfile>(provider->profile()));
    std::optional<MemoryUseReceipt> pending_use;
    ModelGateway gateway(executor, router, nullptr, PriceTable{});
    gateway.register_provider(provider);
    gateway.set_context_supplier(service->context_supplier());
    // This serial sample has one handoff slot per call. Commit outside Gateway.
    gateway.set_memory_use_sink([&](const MemoryUseReceipt &receipt) -> Result<void> {
        if (pending_use) {
            Error error;
            error.code = ErrorCode::ResourceExhausted;
            error.safe_message = "memory use slot is full";
            return error;
        }
        pending_use = receipt;
        return {};
    });
    const auto record_use = [&](const MemoryUseReceipt &receipt, const AgentLoopSpec &work) {
        return executor
            .submit_auto([&] {
                return coordinator.record_admitted_memory_use(principal, receipt,
                                                              context_for(work));
            })
            .get();
    };
    AgentPersonaCatalog personas;
    const AgentPersonaKey persona_key{principal.tenant_id, Id128::generate()};
    if (!personas.activate(persona_key, {1, "Use the initial host persona."}))
        return false;
    gateway.set_persona_supplier([&](const OperationContext &operation)
                                     -> Result<std::optional<AgentPersonaBinding>> {
        const auto bound = std::find_if(bindings.begin(), bindings.end(), [&](const auto &work) {
            return work.work.task_id == operation.task && work.work.session_id == operation.session;
        });
        if (bound == bindings.end())
            return std::optional<AgentPersonaBinding>{};
        auto revision = personas.read(persona_key);
        if (!revision)
            return revision.error();
        return std::optional{
            AgentPersonaBinding{std::move(revision).value(),
                                [&runtime, task = operation.task, epoch = operation.task_epoch] {
                                    const auto snapshot = runtime.task_snapshot(task);
                                    return snapshot && snapshot.value().epoch == epoch &&
                                           !is_terminal(snapshot.value().state);
                                }}};
    });
    ConversationLoop first_loop(gateway), second_loop(gateway);
    first_loop.set_event_store(events, runtime_id, bindings[0].work.session_id);
    second_loop.set_event_store(events, runtime_id, bindings[1].work.session_id);
    first_loop.set_history_transformer(service->history_transformer(bindings[0].work.task_id));
    second_loop.set_history_transformer(service->history_transformer(bindings[1].work.task_id));
    if (!coordinator.register_sink(bindings[0].work.task_id,
                                   std::make_shared<ConversationLoopInputSink>(first_loop)) ||
        !coordinator.register_sink(bindings[1].work.task_id,
                                   std::make_shared<ConversationLoopInputSink>(second_loop))) {
        std::cerr << "memory host: sink registration failed\n";
        return false;
    }
    const auto await_recall = [&](TaskId task) {
        const auto status = coordinator.memory_status(principal, task);
        return status && !status.value().error && status.value().job &&
               status.value().job->result.wait_for(5s) == std::future_status::ready &&
               status.value().job->result.get();
    };
    // Verified host facts feed the existing pipeline, then scoped recall.
    MemoryRecordingReport recording;
    for (std::size_t i = 0; i < bindings.size(); ++i) {
        const auto &binding = bindings[i];
        if (!await_recall(binding.work.task_id))
            return false;
        AppendRequest fact;
        fact.event_id = EventId::generate();
        fact.runtime_id = runtime_id;
        fact.session_id = binding.work.session_id;
        fact.task_id = binding.work.task_id;
        fact.payload = {"TaskFactVerified",
                        i == 0 ? R"({"key":"volume","value":"30"})"
                               : R"({"key":"network","value":"offline"})",
                        EventClass::State};
        if (!events->append(fact))
            return false;
        MemoryAgentRequest request;
        request.task = binding.work.task_id;
        request.mode = MemoryAgentMode::Record;
        request.write_scope = binding.scopes.front();
        auto recorded = service->submit(request, context_for(binding.work));
        if (!recorded) {
            std::cerr << "memory host: record submission failed: " << recorded.error().safe_message
                      << '\n';
            return false;
        }
        recording.collect(recorded.value().result.get());
        const auto &attempt = recording.attempts().back();
        if (attempt.error || attempt.counts.applied != 1) {
            std::cerr << "memory host: recording failed\n";
            return false;
        }
        request.mode = MemoryAgentMode::Recall;
        request.query = i == 0 ? "volume" : "network";
        auto recalled = service->submit(request, context_for(binding.work));
        if (!recalled || !recalled.value().result.get()) {
            std::cerr << "memory host: recall failed\n";
            return false;
        }
    }
    ModelRequest before;
    before.task_id = bindings[0].work.task_id;
    before.task_epoch = bindings[0].work.task_epoch;
    auto old = service->context_supplier()(before, context_for(bindings[0].work));
    coordinator.set_route_resolver(
        [task = bindings[0].work.task_id](
            const InputEnvelope &, const PrincipalState &) -> std::optional<RouteSuggestion> {
            RouteSuggestion suggestion;
            suggestion.intent = RouteIntent::SupplementTask;
            suggestion.task_id = task;
            return suggestion;
        });
    auto correction = coordinator.submit_input(input("correction", "target volume must be 20"));
    if (!old || !correction || correction.value().task_id != bindings[0].work.task_id ||
        old.value().current()) {
        std::cerr << "memory host: correction fence failed\n";
        return false;
    }
    if (!await_recall(bindings[0].work.task_id))
        return false;
    auto answer1 = first_loop.run(bindings[0].work, context_for(bindings[0].work));
    if (pending_use && !record_use(*pending_use, bindings[0].work))
        return false;
    pending_use.reset();
    if (!personas.activate(persona_key, {2, "Use the updated host persona."}))
        return false;
    auto answer2 = second_loop.run(bindings[1].work, context_for(bindings[1].work));
    if (!answer1 || !answer2 || answer1.value().outcome != ConversationOutcome::Answered ||
        answer2.value().outcome != ConversationOutcome::Answered ||
        provider->requests.size() != 2) {
        std::cerr << "memory host: loop failed: "
                  << (answer1 ? answer1.value().safe_summary : answer1.error().safe_message) << "; "
                  << (answer2 ? answer2.value().safe_summary : answer2.error().safe_message)
                  << '\n';
        return false;
    }
    if (!pending_use || pending_use->task != bindings[1].work.task_id ||
        pending_use->records.size() != 1) {
        std::cerr << "memory host: missing usage receipt\n";
        return false;
    }
    const auto stored = record_use(*pending_use, bindings[1].work);
    const auto &used = pending_use->records.front();
    const auto usage = memory->memory_usage(bindings[1].scopes.front(), used.record, used.version);
    if (!stored || stored.value().recorded != 1 || !usage || !usage.value() ||
        usage.value()->use_count != 1 || usage.value()->last_used != pending_use->used_at) {
        std::cerr << "memory host: usage projection failed\n";
        return false;
    }
    const bool correct =
        text(provider->requests[0]).find("target volume must be 20") != std::string::npos &&
        text(provider->requests[0]).find("initial host persona") != std::string::npos &&
        text(provider->requests[1]).find("network=offline") != std::string::npos &&
        text(provider->requests[1]).find("updated host persona") != std::string::npos &&
        text(provider->requests[1]).find("target volume") == std::string::npos &&
        environment->executed_inputs().empty();
    if (!correct) {
        std::cerr << "memory host: scoped request inspection failed\n";
        return false;
    }
    pending_use.reset();

    const auto start = [&](std::string id, std::string content,
                           ConversationLoop &loop) -> Result<InputDisposition> {
        auto envelope = input(std::move(id), std::move(content));
        envelope.requested_intent = RouteIntent::NewTask;
        auto disposition = coordinator.submit_input(envelope);
        if (!disposition)
            return disposition.error();
        if (disposition.value().stage != InputStage::Routed || !disposition.value().task_id ||
            !disposition.value().session_id)
            return interaction_error(ErrorCode::InvalidState, InteractionDomainCode::RouteRejected,
                                     "memory host: preference input was not routed");
        const auto registered = coordinator.register_sink(
            *disposition.value().task_id, std::make_shared<ConversationLoopInputSink>(loop));
        if (!registered)
            return registered.error();
        return disposition;
    };
    const auto spec_for = [&](const InputDisposition &disposition) -> Result<AgentLoopSpec> {
        const auto snapshot = runtime.task_snapshot(*disposition.task_id);
        if (!snapshot)
            return snapshot.error();
        return AgentLoopSpec{*disposition.task_id, *disposition.session_id, snapshot.value().epoch,
                             "discuss communication preferences", provider->profile().id};
    };
    constexpr auto report_text = "日常沟通我用中文最顺手。";
    ConversationLoop report_loop(gateway);
    const auto report = start("reported-language", report_text, report_loop);
    if (!report)
        return false;
    const auto report_spec = spec_for(report.value());
    if (!report_spec || !await_recall(report_spec.value().task_id))
        return false;

    MemoryAgentModelConfig interpreter;
    interpreter.model = provider->profile();
    interpreter.model.id = ModelProfileId::generate();
    interpreter.model.capabilities.strict_json_schema = {true, CapabilityEvidence::FixtureVerified,
                                                         "offline only"};
    interpreter.max_output_tokens = 128;
    interpreter.create_provider =
        [profile = interpreter.model](
            const OperationContext &) -> Result<std::unique_ptr<IModelProvider>> {
        return std::unique_ptr<IModelProvider>{std::make_unique<InspectingProvider>(
            profile, R"({"field":"answer.language","value":"中文","previous_value":""})")};
    };
    const auto proposal =
        executor
            .submit_auto([&]() -> Result<PreferenceProposal> {
                const auto context = context_for(report_spec.value());
                auto prepared = coordinator.prepare_memory_intent_with_model(
                    principal, report.value().ingress_id, report_text, context, interpreter);
                if (!prepared)
                    return prepared.error();
                if (!prepared.value() ||
                    !std::holds_alternative<PreferenceIntentRequest>(*prepared.value()))
                    return interaction_error(ErrorCode::InvalidState,
                                             InteractionDomainCode::InputInvalid,
                                             "memory host: model did not prepare a preference");
                return coordinator.submit_preference_intent(
                    principal, std::get<PreferenceIntentRequest>(*prepared.value()), context);
            })
            .get();
    const auto scope = memory_user_scope(principal);
    constexpr auto key = "answer.language";
    const auto before_review = memory->find_current_claim(
        scope, MemoryKind::Preference, key, *context_for(report_spec.value()).deadline);
    if (!proposal || proposal.value().state != PreferenceProposalState::Pending ||
        proposal.value().statement != "answer.language=中文" || !before_review ||
        before_review.value()) {
        std::cerr << "memory host: preference proposal boundary failed: "
                  << (!proposal        ? proposal.error().safe_message
                      : !before_review ? before_review.error().safe_message
                                       : "unexpected proposal or record state")
                  << '\n';
        return false;
    }
    // The authorized reviewer is separate from the interpreter. This offline example approves it.
    const auto reviewed =
        executor
            .submit_auto([&] {
                return service->decide_preference(
                    principal, proposal.value().id, proposal.value().digest,
                    ConfirmationDecision::Approve, context_for(report_spec.value()));
            })
            .get();
    if (!reviewed || !reviewed.value().applied)
        return false;

    constexpr auto requirement = "For this turn answer in English and explain the answer language.";
    ConversationLoop preference_loop(gateway);
    const auto later = start("language-for-this-turn", requirement, preference_loop);
    if (!later || later.value().task_id == report.value().task_id ||
        later.value().session_id == report.value().session_id)
        return false;
    const auto later_spec = spec_for(later.value());
    if (!later_spec)
        return false;
    if (!await_recall(later_spec.value().task_id))
        return false;
    const auto reply = preference_loop.run(later_spec.value(), context_for(later_spec.value()));
    if (!reply || reply.value().outcome != ConversationOutcome::Answered ||
        provider->requests.size() != 3 || !pending_use)
        return false;
    const auto &request = provider->requests.back();
    const auto advisory = std::ranges::find_if(request.input, [](const ModelInputItem &item) {
        return item.provenance.source == "mira.context.retrieved-memory.v1";
    });
    const auto &applied = *reviewed.value().applied;
    const std::vector<MemoryUseReference> expected{
        {memory_erasure_scope_digest(scope), applied.record, applied.new_version}};
    if (advisory == request.input.end() || advisory->role != ModelRole::User ||
        advisory->authority != Sensitivity::Public || advisory->content.empty() ||
        pending_use->task != later_spec.value().task_id || pending_use->records != expected ||
        pending_use->attempt != request.request_id ||
        pending_use->selection_digest != request.prompt_provenance.context_selection_digest)
        return false;
    const auto *reference = std::get_if<TextPart>(&advisory->content.front());
    const auto persisted = record_use(*pending_use, later_spec.value());
    const auto preference_value = executor
                                      .submit_auto([&] {
                                          return coordinator.read_memory_value(
                                              principal, scope, applied.record, applied.new_version,
                                              context_for(later_spec.value()));
                                      })
                                      .get();
    const bool preference_ok =
        reference && reference->text.find(R"("use":"advisory")") != std::string::npos &&
        reference->text.find(R"("applies_to":"current-user")") != std::string::npos &&
        reference->text.find("answer.language=中文") != std::string::npos &&
        text(request).find(requirement) != std::string::npos &&
        text(request).find(report_text) == std::string::npos && persisted &&
        persisted.value().recorded == 1 && preference_value && preference_value.value() &&
        preference_value.value()->usage.use_count == 1 &&
        preference_value.value()->usage.last_used == pending_use->used_at &&
        environment->executed_inputs().empty();
    const auto coordinator_closed = coordinator.close();
    const auto service_closed = service->close();
    if (!preference_ok)
        std::cerr << "memory host: advisory preference admission failed\n";
    return coordinator_closed && service_closed && preference_ok;
}
} // namespace

int main() {
    kairo::Executor executor;
    kairo::ExecutorConfig config;
    config.min_threads = 2;
    config.max_threads = 2;
    if (!executor.initialize(config))
        return 1;
    const auto root = std::filesystem::temp_directory_path() /
                      ("mira-memory-host-" + Id128::generate().to_string());
    bool passed = false;
    try {
        std::filesystem::create_directories(root);
        passed = run(executor, root);
    } catch (...) {
        std::cerr << "memory host: unexpected failure\n";
    }
    if (executor.shutdown(true) != kairo::ShutdownResult::Completed)
        passed = false;
    std::error_code ignored;
    std::filesystem::remove_all(root, ignored);
    std::cout << (passed ? "memory host: scoped recall and reviewed preference admission OK\n"
                         : "memory host failed\n");
    return passed ? 0 : 1;
}
