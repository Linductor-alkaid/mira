#include "m30_support.hpp"
#include "m7/tr2_wiring_support.hpp"

#include <mira/memory_recovery_host.hpp>
#include <mira/verified_fact.hpp>

#include <atomic>
#include <cstdlib>
#include <exception>
#include <future>
#include <stdexcept>
#include <thread>

using namespace mira;
using namespace mira::testing;

namespace {

template <typename Predicate> bool wait_until(kairo::Executor &executor, Predicate ready) {
    const auto until = std::chrono::steady_clock::now() + 4s;
    while (!ready() && std::chrono::steady_clock::now() < until) {
        auto paused = executor.submit_delayed(5, [] {});
        paused.future.get();
    }
    return ready();
}

class RecoveryHost final {
  public:
    explicit RecoveryHost(MemoryAgentFixture &storage, MemoryAgentProcessor processor = {},
                          std::shared_ptr<IEnvironment> environment = {})
        : coordinator({}, runtime, storage.executor) {
        MemoryAgentConfig config;
        config.durable_record_pages = true;
        config.artifacts = std::make_shared<FileArtifactStore>(storage.root / "artifacts");
        service =
            std::make_shared<MemoryAgentService>(storage.executor, storage.memory, storage.events,
                                                 storage.runtime, std::move(processor), config);
        if (!runtime.initialize())
            std::abort();
        coordinator.set_event_store(storage.events, storage.runtime);
        coordinator.set_recovery_stores(config.artifacts,
                                        std::make_shared<MemoryCheckpointStore>());
        coordinator.set_environment_provider(
            [environment = std::move(environment)]() -> Result<std::shared_ptr<IEnvironment>> {
                if (environment)
                    return environment;
                return std::shared_ptr<IEnvironment>{std::make_shared<test::FakeEnvironment>()};
            });
        if (!coordinator.set_memory_service(service) || !coordinator.initialize())
            std::abort();
    }

    ~RecoveryHost() {
        (void)coordinator.close();
        (void)service->close();
        if (const auto shutdown = runtime.request_shutdown(); shutdown)
            (void)shutdown.value().outcome(5s);
        (void)runtime.finish_shutdown();
    }

    MiraRuntime runtime;
    std::shared_ptr<MemoryAgentService> service;
    InteractionCoordinator coordinator;
};

class NativeObservationLease final : public IVerifiedFactLease {
  public:
    Result<void> validate(const PublishedTaskFact &fact, const EventEnvelope &observation,
                          const OperationContext &) override {
        const auto body = parse_json(observation.payload.data);
        const auto *ready = body ? body.value().find("network") : nullptr;
        if (ready && ready->is_string() && *ready->as_string() == fact.claim.value)
            return {};
        return make_memory_error(MemoryDomainCode::ScopeDenied, "fixture fact disagrees");
    }
};

class WorldWriteLease final : public IWorldFactRecordingLease {
  public:
    Result<void> validate() override { return {}; }
};

int recovers_record_skill_and_world_on_one_host() {
    constexpr std::string_view skill_name = "fixture.recovery_host";
    constexpr std::string_view hint = "Check the network before comparing results";
    MemoryAgentFixture storage(4);
    auto environment = std::make_shared<test::FakeEnvironment>();
    RecoveryHost host(storage, {}, environment);
    const auto principal = m28::make_principal();
    InputEnvelope input;
    input.principal = principal;
    input.input_id = "shared-recovery";
    input.content = "verify the network";
    input.requested_intent = RouteIntent::NewTask;
    const auto routed = host.coordinator.submit_input(input);
    MIRA_CHECK(routed && routed.value().session_id && routed.value().task_id);
    const auto session = *routed.value().session_id;
    const auto task = *routed.value().task_id;
    MIRA_CHECK(host.coordinator.register_sink(task, std::make_shared<m28::RecordingSink>()));
    const auto recall = host.coordinator.memory_status(principal, task);
    MIRA_CHECK(recall && recall.value().job && recall.value().job->result.get());
    const auto task_state = host.runtime.task_snapshot(task);
    MIRA_CHECK(task_state);
    const auto epoch = task_state.value().epoch;
    const auto scope = memory_session_scope(principal, session);

    FixtureTool tool;
    const auto registry = registry_with(tool);
    const auto view = registry->exposed_tools();
    const auto definition = make_lookup_definition(kWorkflowAlpha, {1, 0}, "shared recovery");
    const auto references = extract_or_abort(definition, view);
    const auto history =
        single_version_history(kWorkflowAlpha, definition, WorkflowValidationResult::DryRunPassed);
    const auto descriptor =
        make_skill_descriptor(definition, references, view, std::string(skill_name), {1, 0, 0});
    SkillPublicationRegistry skills;
    MIRA_CHECK(descriptor &&
               skills.publish_skill(descriptor.value(), definition, references, view, history));
    WorkflowRuntime workflow(storage.executor, host.runtime, session, environment,
                             {.nav_cost_profile = {}, .durable_skill_hint_sources = true});
    workflow.set_event_store(storage.events);
    workflow.set_tool_registry(registry);
    MIRA_CHECK(workflow.set_learning_context(storage.memory, scope));
    MIRA_CHECK(workflow.publish_validated(definition, "fixture", "shared recovery"));
    const auto registrations = workflow.skill_tool_registrations(skills);
    MIRA_CHECK(registrations.size() == 1);

    const WorldFactRecordingBinding binding{
        storage.runtime,
        {MemoryScopeKind::Environment, "shared-environment", principal.tenant_id.to_string()},
        "network",
        world_environment_scope(principal.tenant_id, Id128::generate()).value(),
        {Id128::generate(), "network_status"}};
    std::atomic<bool> world_allowed{false};
    std::atomic<bool> skill_written{false};
    std::optional<MemoryId> skill_record;
    const SettledRecordRecoveryConfig record{
        .owner = principal,
        .authorize = [&](const OperationContext &) { return std::optional{principal}; },
        .options = {.interval = 10ms}};
    const SkillHintHostRecoveryConfig skill{
        .authorize =
            [&](const OperationContext &) -> Result<std::optional<SkillHintRecoveryAccess>> {
            return std::optional{SkillHintRecoveryAccess{
                [&](const auto &target, const auto &source) {
                    return target == scope && source.session == session;
                },
                [&](const auto &source, const auto &target, std::string_view name) {
                    return target == scope && source.session == session && name == skill_name;
                }}};
        },
        .provide = [&](const auto &, const auto &) { return std::optional{std::string(hint)}; },
        .observe =
            [&](const SkillHintRecoveryReport &report) {
                for (const auto &outcome : report.outcomes)
                    if (outcome.page)
                        for (const auto &item : outcome.page->outcomes)
                            if (item.report && item.report->consolidation.count_of(
                                                   CandidateDisposition::Applied) == 1) {
                                skill_record = item.report->record;
                                skill_written = true;
                            }
            },
        .options = {.interval = 10ms}};
    const WorldFactHostRecoveryConfig world{
        .session = session,
        .binding = binding,
        .authorize = [&](const OperationContext &operation) -> Result<void> {
            if (world_allowed && operation.session == session)
                return {};
            return make_memory_error(MemoryDomainCode::ScopeDenied, "fixture denied world read");
        },
        .acquire = [&](const WorldFactRecordingBinding &, const WorldFactSource &,
                       const OperationContext &operation)
            -> Result<std::unique_ptr<IWorldFactRecordingLease>> {
            if (world_allowed && operation.session == session && operation.task == task &&
                operation.task_epoch == epoch)
                return std::unique_ptr<IWorldFactRecordingLease>{
                    std::make_unique<WorldWriteLease>()};
            return make_memory_error(MemoryDomainCode::ScopeDenied, "fixture denied world write");
        },
        .options = {.interval = 10ms}};
    const auto start = [&](WorldFactHostRecoveryConfig config) {
        return MemoryRecoveryHost::start(storage.executor, host.coordinator, workflow,
                                         *storage.events, *storage.memory, skills, record, skill,
                                         std::move(config));
    };
    auto invalid_world = world;
    invalid_world.session = {};
    const auto pending = storage.executor.get_timer_status_summary().pending_count;
    const auto rejected = start(std::move(invalid_world));
    MIRA_CHECK(!rejected && rejected.error().code == ErrorCode::InvalidArgument &&
               storage.executor.get_timer_status_summary().pending_count == pending);
    auto discovered_world = world;
    discovered_world.session = {};
    discovered_world.discover_sessions = true;
    auto recovery = start(std::move(discovered_world));
    MIRA_CHECK(recovery);

    auto operation = make_control_context();
    operation.session = session;
    operation.task = task;
    operation.task_epoch = epoch;
    operation.deadline = operation.started_at.monotonic + 5s;
    const auto written =
        storage.executor
            .submit_auto([&]() -> Result<AppendReceipt> {
                const auto event = EventId::generate();
                const auto observed = canonical_json_string(
                    JsonValue::Object{{"observation_id", ObservationId::generate().to_string()},
                                      {"observed_at", wall_nanos(operation.started_at)},
                                      {"task_epoch", static_cast<std::int64_t>(epoch)},
                                      {"environment_epoch", 1},
                                      {"network", "ready"}});
                auto saved = storage.events->append(
                    {event, storage.runtime, session, task, {"ObservationRecorded", observed}});
                if (!saved)
                    return saved.error();
                const VerifiedFactClaim claim{EventId::generate(),
                                              task,
                                              epoch,
                                              1,
                                              binding.verified_key,
                                              "ready",
                                              event,
                                              digest_string(observed),
                                              "fixture.network",
                                              operation.started_at.wall,
                                              operation.started_at.wall + 1h};
                return VerifiedFactPublisher{
                    storage.runtime, session, binding.verified_scope, storage.events,
                    [](const auto &, const auto &,
                       const auto &) -> Result<std::unique_ptr<IVerifiedFactLease>> {
                        return std::unique_ptr<IVerifiedFactLease>{
                            std::make_unique<NativeObservationLease>()};
                    }}
                    .publish(claim, operation);
            })
            .get();
    MIRA_CHECK(written);
    const auto used = storage.executor
                          .submit_auto([&] {
                              return registrations.front().handler(
                                  json_or_abort(R"({"key":"network"})"), plain_context());
                          })
                          .get();
    MIRA_CHECK(used && tool.dispatches == 1);
    MemoryWorkBinding record_evidence;
    record_evidence.work.session_id = session;
    record_evidence.work.task_id = task;
    MIRA_CHECK(storage.fact(record_evidence, "connectivity", "ready"));
    const auto completed = host.runtime.complete_task(task, {TaskState::Completed, {}});
    MIRA_CHECK(completed && completed.value().outcome(3s));

    MIRA_CHECK(wait_until(storage.executor, [&] {
        const auto status = recovery.value()->status();
        return status.record.completed_batches > 0 && skill_written && status.world.failures > 0;
    }));
    const WorldFactQuery query{binding.world_scope, binding.property, {}, {}};
    const auto before = storage.memory->lookup_world_fact(query);
    MIRA_CHECK(before && before.value().state == WorldFactState::Missing);
    world_allowed = true;
    MIRA_CHECK(wait_until(storage.executor, [&] {
        const auto found = storage.memory->lookup_world_fact(query);
        return found && found.value().record &&
               found.value().record->provenance == std::vector{written.value().event_id};
    }));
    MIRA_CHECK(recovery.value()->close());
    const auto status = recovery.value()->status();
    MIRA_CHECK(!status.record.running && !status.skill.running && !status.world.running);
    MIRA_CHECK(recovery.value()->close());
    MIRA_CHECK(skill_record);
    const auto persisted_hint = storage.memory->get(*skill_record, scope);
    MIRA_CHECK(persisted_hint && persisted_hint.value());
    MemoryQuery record_query;
    record_query.scopes = {scope};
    const auto records = storage.memory->query(record_query);
    MIRA_CHECK(records && std::ranges::any_of(records.value().records, [](const MemoryRecord &row) {
                   return row.statement == "connectivity=ready";
               }));
    MIRA_CHECK(workflow.shutdown().clean);
    return 0;
}

int projects_live_terminal_records_with_current_authorization() {
    MemoryAgentFixture storage(2);
    RecoveryHost host(storage);
    const auto principal = m28::make_principal();
    const auto complete = [&](std::string id, std::string fact) -> Result<InputDisposition> {
        InputEnvelope input;
        input.principal = principal;
        input.input_id = std::move(id);
        input.content = "verify the network";
        input.requested_intent = RouteIntent::NewTask;
        auto routed = host.coordinator.submit_input(input);
        const auto failed = [] {
            return interaction_error(ErrorCode::Internal, InteractionDomainCode::Unknown,
                                     "test input did not reach terminal state");
        };
        if (!routed || !routed.value().task_id || !routed.value().session_id)
            return failed();
        const auto task = *routed.value().task_id;
        if (!host.coordinator.register_sink(task, std::make_shared<m28::RecordingSink>()))
            return failed();
        const auto recall = host.coordinator.memory_status(principal, task);
        if (!recall || !recall.value().job || !recall.value().job->result.get())
            return failed();
        MemoryWorkBinding binding;
        binding.work.task_id = task;
        binding.work.session_id = *routed.value().session_id;
        if (!storage.fact(binding, std::move(fact), "ready"))
            return failed();
        const auto command = host.runtime.complete_task(task, {TaskState::Completed, {}});
        if (!command)
            return failed();
        const auto completed = command.value().outcome(3s);
        if (!completed || completed.value().status != SettlementStatus::Applied ||
            !storage.fact(binding, "late", "outside"))
            return failed();
        return routed;
    };
    const auto kept = complete("live-kept", "network");
    const auto erased = complete("live-erased", "erased");
    MIRA_CHECK(kept && erased);
    const auto kept_scope = memory_session_scope(principal, *kept.value().session_id);
    const auto erased_scope = memory_session_scope(principal, *erased.value().session_id);
    MIRA_CHECK(host.service->erase_scope(erased_scope));
    auto operation = make_control_context();
    operation.deadline = operation.started_at.monotonic + 3s;
    const auto before = host.coordinator.pending_settled_memory(principal, 0, 1, operation);
    MIRA_CHECK(before && before.value().entries.empty());

    std::atomic<bool> authorized{false};
    auto poller = SettledMemoryRecoveryPoller::start(
        storage.executor, host.coordinator, principal,
        [&](const OperationContext &) -> Result<std::optional<PrincipalContext>> {
            auto current = principal;
            if (!authorized.load())
                current.grants.clear();
            return std::optional{std::move(current)};
        },
        {}, {.interval = 10ms, .scan_timeout = 2s, .batch_limit = 1});
    MIRA_CHECK(poller &&
               wait_until(storage.executor, [&] { return poller.value()->status().failures > 0; }));
    const auto rejected = poller.value()->status();
    MIRA_CHECK(rejected.submitted == 0 && rejected.last_error &&
               rejected.last_error->code == ErrorCode::PermissionDenied);
    const auto held = host.coordinator.input_record("live-kept");
    MIRA_CHECK(held && held.value().stage == InputStage::Routed && !held.value().settled_memory);
    authorized.store(true);
    MIRA_CHECK(wait_until(storage.executor, [&] {
        const auto receipt = host.coordinator.input_record("live-erased");
        return receipt && receipt.value().settled_memory &&
               poller.value()->status().completed_batches == 1;
    }));
    MIRA_CHECK(poller.value()->close());
    const auto status = poller.value()->status();
    MIRA_CHECK(status.submitted == 1 && status.completed_batches == 1 && status.in_flight == 0);
    const auto receipt = host.coordinator.input_record("live-kept");
    MIRA_CHECK(receipt && receipt.value().settled_memory &&
               receipt.value().stage == InputStage::TaskSettled);
    const auto late = host.coordinator.record_settlement("live-kept", TaskState::Completed);
    MIRA_CHECK(late && late.value().stage == InputStage::TaskSettled);
    const auto unchanged = host.coordinator.input_record("live-kept");
    MIRA_CHECK(unchanged && unchanged.value().updated_sequence == receipt.value().updated_sequence);
    MemoryQuery query;
    query.scopes = {kept_scope, erased_scope};
    const auto recorded = storage.memory->query(query);
    MIRA_CHECK(recorded && recorded.value().records.size() == 1 &&
               recorded.value().records.front().statement == "network=ready" &&
               recorded.value().records.front().version == 1);
    return 0;
}

int resumes_from_periodic_polls_with_current_authorization() {
    MemoryAgentFixture storage(2);
    const auto principal = m28::make_principal();
    MemoryWorkBinding binding;
    binding.principal = principal;
    {
        RecoveryHost host(storage,
                          [](const MemoryAgentInput &input,
                             const OperationContext &) -> Result<MemoryAgentProposal> {
                              if (input.mode == MemoryAgentMode::Record)
                                  return interaction_error(ErrorCode::Unavailable,
                                                           InteractionDomainCode::Unknown,
                                                           "test Record paused before restart");
                              return MemoryAgentProposal{};
                          });
        InputEnvelope input;
        input.principal = principal;
        input.input_id = "periodic-recovery";
        input.content = "observe network";
        input.requested_intent = RouteIntent::NewTask;
        const auto routed = host.coordinator.submit_input(input);
        MIRA_CHECK(routed && routed.value().task_id && routed.value().session_id);
        const auto task = *routed.value().task_id;
        const auto session = *routed.value().session_id;
        binding.work.task_id = task;
        binding.work.session_id = session;
        binding.scopes = {memory_session_scope(principal, session)};
        MIRA_CHECK(host.coordinator.register_sink(task, std::make_shared<m28::RecordingSink>()));
        const auto recall = host.coordinator.memory_status(principal, task);
        MIRA_CHECK(recall && recall.value().job && recall.value().job->result.get());
        MIRA_CHECK(storage.fact(binding, "network", "ready"));
        const auto completed =
            host.runtime.complete_task(task, {TaskState::Completed, std::nullopt});
        MIRA_CHECK(completed && completed.value().outcome(3s));
        MIRA_CHECK(host.coordinator.record_settlement(input.input_id, TaskState::Completed));
        const auto ledger = host.coordinator.input_record(input.input_id);
        MIRA_CHECK(ledger && ledger.value().settled_memory);
        const auto status = host.coordinator.memory_status(principal, task);
        MIRA_CHECK(status && (status.value().job || status.value().error));
        const auto result = status.value().job ? status.value().job->result.get()
                                               : Result<MemoryAgentResult>{*status.value().error};
        MIRA_CHECK(!result && result.error().code == ErrorCode::Unavailable);
    }
    MIRA_CHECK(storage.memory->close());
    SqliteMemoryStoreOptions options;
    options.path = storage.root / "memory.db";
    auto memory = SqliteMemoryStore::open(storage.executor, options);
    MIRA_CHECK(memory);
    storage.memory = std::shared_ptr<SqliteMemoryStore>{std::move(memory).value()};
    storage.events = std::make_shared<FileEventStore>(storage.root / "events");
    storage.runtime = RuntimeId::generate();
    RecoveryHost reopened(storage);

    enum class Authorization { Missing, Revoked, Current };
    std::atomic<Authorization> authorization{Authorization::Missing};
    std::atomic<bool> observed_submission{false};
    auto poller = SettledMemoryRecoveryPoller::start(
        storage.executor, reopened.coordinator, principal,
        [&](const OperationContext &) -> Result<std::optional<PrincipalContext>> {
            const auto current = authorization.load();
            if (current == Authorization::Missing)
                return std::optional<PrincipalContext>{};
            auto credential = principal;
            if (current == Authorization::Revoked)
                credential.grants.clear();
            return std::optional{std::move(credential)};
        },
        [&](const SettledMemoryRecoveryReport &report) {
            if (!report.submissions.empty() && !observed_submission.exchange(true))
                throw std::runtime_error("test report observer failure");
        },
        {.interval = 5ms, .scan_timeout = 2s, .batch_limit = 1});
    MIRA_CHECK(poller && poller.value()->status().running);
    MIRA_CHECK(wait_until(storage.executor,
                          [&] { return poller.value()->status().authorization_unavailable > 0; }));
    MIRA_CHECK(poller.value()->status().submitted == 0);
    authorization.store(Authorization::Revoked);
    MIRA_CHECK(wait_until(storage.executor, [&] { return poller.value()->status().failures > 0; }));
    const auto denied = poller.value()->status();
    MIRA_CHECK(denied.submitted == 0 && denied.last_error &&
               denied.last_error->code == ErrorCode::PermissionDenied);
    authorization.store(Authorization::Current);
    MIRA_CHECK(wait_until(storage.executor,
                          [&] { return poller.value()->status().completed_batches == 1; }));
    const auto completed = poller.value()->status();
    MIRA_CHECK(completed.submitted == 1 && completed.in_flight == 0 && observed_submission.load() &&
               completed.failures > denied.failures && completed.last_error &&
               completed.last_error->code == ErrorCode::Internal);
    MIRA_CHECK(wait_until(storage.executor,
                          [&] { return poller.value()->status().scans >= completed.scans + 2; }));
    MIRA_CHECK(poller.value()->close());
    const auto stopped = poller.value()->status();
    MIRA_CHECK(!stopped.running && stopped.submitted == 1 && stopped.completed_batches == 1);
    MIRA_CHECK(!reopened.runtime.task_snapshot(binding.work.task_id));
    MemoryQuery query;
    query.scopes = binding.scopes;
    const auto found = storage.memory->query(query);
    MIRA_CHECK(found && found.value().records.size() == 1 &&
               found.value().records.front().statement == "network=ready" &&
               found.value().records.front().version == 1);
    return 0;
}

int overlaps_are_skipped_and_close_drains_the_active_scan() {
    InteractionMemoryFixture host({}, {}, false, 2);
    std::promise<void> entered, release;
    auto active = entered.get_future();
    auto allowed = release.get_future();
    std::atomic<std::size_t> calls{0};
    std::atomic<bool> cancelled{false};
    std::atomic<bool> self_close_rejected{false};
    SettledMemoryRecoveryPoller *self = nullptr;
    auto poller = SettledMemoryRecoveryPoller::start(
        host.storage.executor, *host.coordinator, host.principal,
        [&](const OperationContext &context) -> Result<std::optional<PrincipalContext>> {
            if (++calls == 1) {
                entered.set_value();
                if (allowed.wait_for(3s) == std::future_status::ready) {
                    cancelled.store(context.cancelled());
                    const auto reentrant = self->close();
                    self_close_rejected.store(!reentrant &&
                                              reentrant.error().code == ErrorCode::InvalidState);
                }
            }
            return std::optional<PrincipalContext>{};
        },
        {}, {.interval = 5ms, .scan_timeout = 2s, .batch_limit = 1});
    MIRA_CHECK(poller && active.wait_for(3s) == std::future_status::ready);
    MIRA_CHECK(wait_until(host.storage.executor,
                          [&] { return poller.value()->status().skipped_overlaps > 0; }));
    const auto timed_out = poller.value()->close(0ms);
    MIRA_CHECK(!timed_out && timed_out.error().code == ErrorCode::DeadlineExceeded &&
               !poller.value()->status().running);
    self = poller.value().get();
    release.set_value();
    MIRA_CHECK(poller.value()->close() && poller.value()->close());
    MIRA_CHECK(calls.load() == 1 && cancelled.load() && self_close_rejected.load());
    return 0;
}

int executor_rejection_and_shutdown_are_observable() {
    InteractionMemoryFixture host;
    kairo::Executor executor;
    const auto provider = [](const OperationContext &) -> Result<std::optional<PrincipalContext>> {
        return std::optional<PrincipalContext>{};
    };
    const auto inactive =
        SettledMemoryRecoveryPoller::start(executor, *host.coordinator, host.principal, provider);
    MIRA_CHECK(!inactive && inactive.error().code == ErrorCode::InvalidState);
    kairo::ExecutorConfig config;
    config.min_threads = 1;
    config.max_threads = 1;
    MIRA_CHECK(executor.initialize(config));
    executor.set_timer_thread_factory_for_test([](std::function<void()>) -> std::thread {
        throw std::runtime_error("injected timer thread creation failure");
    });
    const auto rejected =
        SettledMemoryRecoveryPoller::start(executor, *host.coordinator, host.principal, provider);
    MIRA_CHECK(!rejected && rejected.error().code == ErrorCode::ResourceExhausted);

    executor.set_timer_thread_factory_for_test(nullptr);
    auto poller = SettledMemoryRecoveryPoller::start(
        executor, *host.coordinator, host.principal, provider, {},
        {.interval = 5ms, .scan_timeout = 2s, .batch_limit = 1});
    MIRA_CHECK(poller && poller.value()->status().running);
    MIRA_CHECK(wait_until(host.storage.executor,
                          [&] { return poller.value()->status().authorization_unavailable > 0; }));
    MIRA_CHECK(executor.shutdown(true) == kairo::ShutdownResult::Completed);
    MIRA_CHECK(!poller.value()->status().running && poller.value()->close());
    const auto stopped =
        SettledMemoryRecoveryPoller::start(executor, *host.coordinator, host.principal, provider);
    MIRA_CHECK(!stopped && stopped.error().code == ErrorCode::InvalidState);
    return 0;
}

int recovery_yields_the_shared_worker_to_foreground_input() {
    MemoryAgentFixture storage;
    RecoveryHost host(storage);
    const auto principal = m28::make_principal();
    SettledMemoryRecovery recovery(host.coordinator, principal, 1);
    std::promise<void> entered, release;
    auto inside_route = entered.get_future();
    auto allow_route = release.get_future();
    host.coordinator.set_route_resolver(
        [&](const InputEnvelope &, const PrincipalState &) -> std::optional<RouteSuggestion> {
            entered.set_value();
            if (allow_route.wait_for(5s) != std::future_status::ready)
                throw std::runtime_error("test did not release foreground routing");
            RouteSuggestion route;
            route.intent = RouteIntent::NewTask;
            return route;
        });

    kairo::Executor foreground;
    kairo::ExecutorConfig config;
    config.min_threads = 1;
    config.max_threads = 1;
    MIRA_CHECK(foreground.initialize(config));
    auto input = foreground.submit_auto([&] {
        InputEnvelope envelope;
        envelope.principal = principal;
        envelope.input_id = "input-contending-with-recovery";
        envelope.content = "inspect the network";
        return host.coordinator.submit_input(envelope);
    });
    MIRA_CHECK(inside_route.wait_for(3s) == std::future_status::ready);
    const auto advance = [&] {
        auto operation = make_control_context();
        operation.deadline = std::chrono::steady_clock::now() + 3s;
        return recovery.advance(principal, operation);
    };
    auto scan = storage.executor.submit_auto(advance);
    const bool yielded = scan.wait_for(2s) == std::future_status::ready;
    release.set_value();
    const auto blocked = scan.get();
    const auto routed = input.get();
    MIRA_CHECK(yielded && !blocked && blocked.error().code == ErrorCode::Unavailable &&
               blocked.error().retryable);
    MIRA_CHECK(routed && routed.value().stage == InputStage::Routed && routed.value().task_id);
    const auto next = storage.executor.submit_auto(advance).get();
    MIRA_CHECK(next && !next.value().scan_error && next.value().submissions.empty());
    MIRA_CHECK(foreground.shutdown(true) == kairo::ShutdownResult::Completed);
    return 0;
}

} // namespace

int main() try {
    if (const auto result = recovers_record_skill_and_world_on_one_host(); result != 0)
        return result;
    if (const auto result = projects_live_terminal_records_with_current_authorization();
        result != 0)
        return result;
    if (const auto result = resumes_from_periodic_polls_with_current_authorization(); result != 0)
        return result;
    if (const auto result = overlaps_are_skipped_and_close_drains_the_active_scan(); result != 0)
        return result;
    if (const auto result = executor_rejection_and_shutdown_are_observable(); result != 0)
        return result;
    return recovery_yields_the_shared_worker_to_foreground_input();
} catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
} catch (...) {
    std::cerr << "memory recovery poller test raised an unknown exception\n";
    return 1;
}
