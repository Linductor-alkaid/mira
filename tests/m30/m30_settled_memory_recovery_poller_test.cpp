#include "m30_goal_loop_support.hpp"
#include "m30_support.hpp"
#include "m7/tr2_wiring_support.hpp"
#include "support/harness_support.hpp"

#include <mira/conversation_loop.hpp>
#include <mira/durable_memory_recovery_host.hpp>
#include <mira/goal_commitment_model.hpp>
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
        const auto *observed = body ? body.value().find(fact.claim.key) : nullptr;
        if (observed && observed->is_string() && *observed->as_string() == fact.claim.value)
            return {};
        return make_memory_error(MemoryDomainCode::ScopeDenied, "fixture fact disagrees");
    }
};

class WorldWriteLease final : public IWorldFactRecordingLease {
  public:
    Result<void> validate() override { return {}; }
};

int recovers_record_skill_world_and_commitments_on_one_host() {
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
    SettledRecordRecoveryConfig record{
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
    auto battery = world;
    battery.binding.verified_key = "battery";
    battery.binding.property.property = "battery_status";
    battery.authorize = [&](const OperationContext &operation) -> Result<void> {
        if (operation.session == session)
            return {};
        return make_memory_error(MemoryDomainCode::ScopeDenied, "fixture denied battery read");
    };
    battery.acquire = [&](const WorldFactRecordingBinding &mapping, const WorldFactSource &,
                          const OperationContext &operation)
        -> Result<std::unique_ptr<IWorldFactRecordingLease>> {
        if (mapping.property == battery.binding.property && operation.session == session &&
            operation.task == task && operation.task_epoch == epoch)
            return std::unique_ptr<IWorldFactRecordingLease>{std::make_unique<WorldWriteLease>()};
        return make_memory_error(MemoryDomainCode::ScopeDenied, "fixture denied battery write");
    };
    std::atomic<std::size_t> battery_processed{0};
    battery.observe = [&](const Result<WorldFactRecordingPage> &page) {
        if (page)
            battery_processed += page.value().outcomes.size();
    };
    const GoalOwner goal_owner{principal.tenant_id, principal.user_id};
    SqliteGoalStoreOptions goal_options;
    goal_options.path = storage.root / "goals.db";
    std::atomic<unsigned> due_scan_attempts{0};
    auto opened_goals = SqliteGoalStore::open(storage.executor, goal_options);
    MIRA_CHECK(opened_goals);
    auto goals = std::shared_ptr<SqliteGoalStore>{std::move(opened_goals).value()};
    auto profile = std::make_shared<const ModelProfile>(
        make_profile(ProtocolDialect::OpenAIResponsesV1, "https://recovery.test"));
    constexpr auto quote = "I will check the network now";
    constexpr auto recurring_quote = "I will check the battery now and every day";
    std::atomic<bool> commitment_allowed{false};
    std::atomic<unsigned> classifications{0};
    GoalCommitmentModelConfig model;
    model.model = *profile;
    model.create_provider =
        [&](const OperationContext &) -> Result<std::unique_ptr<IModelProvider>> {
        ++classifications;
        return std::unique_ptr<IModelProvider>{std::make_unique<RecordingProvider>(
            profile,
            std::vector{text_response(
                R"({"one_time":[{"quote":"I will check the network now","due":{"utc":"","after_seconds":0}}],"recurring":[{"quote":"I will check the battery now and every day","first":{"utc":"","after_seconds":0},"interval_seconds":86400}]})")})};
    };
    const GoalCommitmentHostRecoveryConfig commitment{
        .binding = {{}, goal_owner},
        .authorize =
            [&](const auto &target, const OperationContext &operation) {
                return target.owner == goal_owner && target.runtime == storage.runtime &&
                       operation.session == session &&
                       (operation.task.is_nil() || (commitment_allowed && operation.task == task &&
                                                    operation.task_epoch == epoch));
            },
        .classify = make_model_goal_commitment_classifier(storage.executor, std::move(model)),
        .options = {.interval = 10ms}};
    const auto start = [&](WorldFactHostRecoveryConfig world_config,
                           GoalCommitmentHostRecoveryConfig commitment_config,
                           std::vector<WorldFactHostRecoveryConfig> additional_world = {}) {
        return DurableMemoryRecoveryHost::start(storage.executor, host.coordinator, workflow,
                                                *storage.events, *storage.memory, skills, *goals,
                                                {record, skill, std::move(world_config),
                                                 std::move(commitment_config),
                                                 std::move(additional_world)});
    };
    auto invalid_world = world;
    invalid_world.session = {};
    const auto pending = storage.executor.get_timer_status_summary().pending_count;
    const auto rejected = start(std::move(invalid_world), commitment);
    MIRA_CHECK(!rejected && rejected.error().code == ErrorCode::InvalidArgument &&
               storage.executor.get_timer_status_summary().pending_count == pending);
    auto discovered_world = world;
    discovered_world.session = {};
    discovered_world.discover_sessions = true;
    const auto overlapping = start(discovered_world, commitment, {world});
    MIRA_CHECK(!overlapping && overlapping.error().code == ErrorCode::InvalidArgument &&
               storage.executor.get_timer_status_summary().pending_count == pending);
    auto invalid_battery = battery;
    invalid_battery.options.interval = 0ms;
    const auto rejected_additional = start(discovered_world, commitment, {invalid_battery});
    MIRA_CHECK(!rejected_additional &&
               rejected_additional.error().code == ErrorCode::InvalidArgument &&
               storage.executor.get_timer_status_summary().pending_count == pending);
    auto invalid_commitment = commitment;
    invalid_commitment.classify = {};
    const auto rejected_commitment = start(discovered_world, std::move(invalid_commitment));
    MIRA_CHECK(!rejected_commitment &&
               rejected_commitment.error().code == ErrorCode::InvalidArgument &&
               storage.executor.get_timer_status_summary().pending_count == pending);
    auto simulator = std::make_shared<adapters::simulator::SimulatorEnvironment>();
    const auto autonomous = host.runtime.open_session(simulator, {principal});
    MIRA_CHECK(autonomous && autonomous.value().command.outcome(3s));
    const auto dispatch_session = autonomous.value().id;
    MIRA_CHECK(dispatch_session != session);
    std::atomic<bool> dispatch_allowed{false};
    CoordinatedGoalDispatchOptions dispatch_options;
    dispatch_options.interval = 10ms;
    dispatch_options.dispatch_recurring = true;
    const auto invalid = [](const char *message) {
        return interaction_error(ErrorCode::InvalidState, InteractionDomainCode::Unknown, message);
    };
    const auto launch = [&](std::string_view title,
                            const OperationContext &context) -> Result<bool> {
        const auto snapshot = host.runtime.task_snapshot(context.task);
        if (!snapshot || context.session != dispatch_session || context.task == task ||
            context.task_epoch != snapshot.value().epoch)
            return invalid("fixture launch context disagrees with the Runtime task");
        const auto executed = run_goal_loop(storage.executor, simulator, storage.events,
                                            storage.runtime, snapshot.value(), title, context);
        if (!executed)
            return executed.error();
        const auto completed = host.runtime.complete_task(context.task, {TaskState::Completed, {}});
        if (!completed)
            return completed.error();
        const auto outcome = completed.value().outcome(3s);
        if (!outcome)
            return outcome.error();
        if (outcome.value().status != SettlementStatus::Applied)
            return invalid("fixture launch did not settle the Runtime task");
        return true;
    };
    dispatch_options.start_task = [&](std::string_view title,
                                      const OperationContext &context) -> Result<bool> {
        const auto page = goals->list({goal_owner, {}, 4, {}});
        if (!page || page.value().records.size() != 1 || title != quote)
            return invalid("fixture did not dispatch the recorded commitment");
        const auto receipt = goals->read_dispatch(page.value().records.front().key);
        if (!receipt || !receipt.value() || !receipt.value()->submission ||
            receipt.value()->key.operation != context.operation ||
            receipt.value()->submission->task != context.task ||
            receipt.value()->submission->session != context.session)
            return invalid("fixture launched without the expected durable dispatch receipt");
        return launch(title, context);
    };
    dispatch_options.start_occurrence = [&](std::string_view title,
                                            const GoalOccurrenceDispatchReceipt &receipt,
                                            const OperationContext &context) -> Result<bool> {
        const auto &slot = receipt.key.occurrence;
        const auto saved = goals->read_occurrence_dispatch(slot);
        const auto plan = goals->read_plan(slot.plan);
        if (title != recurring_quote || slot.plan.owner != goal_owner || !saved ||
            saved.value() != receipt || !receipt.submission || receipt.continuation_source ||
            receipt.key.operation != context.operation ||
            receipt.submission->task != context.task ||
            receipt.submission->session != context.session || !plan || !plan.value() ||
            !plan.value()->definition || plan.value()->revision != slot.plan_revision ||
            plan.value()->definition->first_at != slot.scheduled_at ||
            plan.value()->next_at != slot.scheduled_at + 24h)
            return invalid("fixture launched without the expected durable occurrence receipt");
        return launch(title, context);
    };
    const DurableGoalDispatchConfig dispatch{
        .runtime = host.runtime,
        .session = dispatch_session,
        .authorize = [&](const OperationContext &) -> Result<PrincipalContext> {
            if (dispatch_allowed)
                return PrincipalContext{principal};
            return interaction_error(ErrorCode::PermissionDenied,
                                     InteractionDomainCode::PermissionDenied,
                                     "fixture withheld standing dispatch authorization");
        },
        .options = std::move(dispatch_options)};
    const auto start_with_dispatch = [&](GoalCommitmentHostRecoveryConfig commitment_config,
                                         DurableGoalDispatchConfig dispatch_config) {
        return DurableMemoryRecoveryHost::start_with_dispatch(
            storage.executor, host.coordinator, workflow, storage.events, *storage.memory, skills,
            goals, {record, skill, discovered_world, std::move(commitment_config), {battery}},
            std::move(dispatch_config));
    };
    auto invalid_dispatch = dispatch;
    invalid_dispatch.session = {};
    const auto rejected_dispatch = start_with_dispatch(commitment, std::move(invalid_dispatch));
    MIRA_CHECK(!rejected_dispatch && rejected_dispatch.error().code == ErrorCode::InvalidArgument &&
               storage.executor.get_timer_status_summary().pending_count == pending);
    auto recovery = start_with_dispatch(commitment, dispatch);
    MIRA_CHECK(recovery && recovery.value()->status().dispatch);

    auto operation = make_control_context();
    operation.session = session;
    operation.task = task;
    operation.task_epoch = epoch;
    operation.deadline = operation.started_at.monotonic + 5s;
    ModelRouter router;
    router.register_profile(profile);
    ModelGateway gateway(storage.executor, router, nullptr, PriceTable{});
    gateway.register_provider(std::make_shared<RecordingProvider>(
        profile, std::vector{text_response(std::string(quote) + ". " + recurring_quote + '.')}));
    ConversationLoop conversation(gateway);
    conversation.set_event_store(storage.events, storage.runtime, session);
    const auto answer =
        conversation.run({task, session, epoch, input.content, profile->id}, operation);
    MIRA_CHECK(answer && answer.value().outcome == ConversationOutcome::Answered);
    const auto publish = [&](const std::string &key, const std::string &value) {
        return storage.executor
            .submit_auto([&]() -> Result<AppendReceipt> {
                const auto event = EventId::generate();
                const auto observed = canonical_json_string(
                    JsonValue::Object{{"observation_id", ObservationId::generate().to_string()},
                                      {"observed_at", wall_nanos(operation.started_at)},
                                      {"task_epoch", static_cast<std::int64_t>(epoch)},
                                      {"environment_epoch", 1},
                                      {key, value}});
                auto saved = storage.events->append(
                    {event, storage.runtime, session, task, {"ObservationRecorded", observed}});
                if (!saved)
                    return saved.error();
                const VerifiedFactClaim claim{EventId::generate(),
                                              task,
                                              epoch,
                                              1,
                                              key,
                                              value,
                                              event,
                                              digest_string(observed),
                                              "fixture.observation",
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
    };
    const auto written = publish(binding.verified_key, "ready");
    const auto battery_written = publish(battery.binding.verified_key, "charged");
    MIRA_CHECK(written && battery_written);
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
        return status.memory.record.completed_batches > 0 && skill_written &&
               status.memory.world.failures > 0 && status.commitment.last_error &&
               status.commitment.last_error->code == ErrorCode::PermissionDenied;
    }));
    MIRA_CHECK(classifications == 0);
    const WorldFactQuery query{binding.world_scope, binding.property, {}, {}};
    const auto before = storage.memory->lookup_world_fact(query);
    MIRA_CHECK(before && before.value().state == WorldFactState::Missing);
    const WorldFactQuery battery_query{
        battery.binding.world_scope, battery.binding.property, {}, {}};
    MIRA_CHECK(wait_until(storage.executor, [&] {
        const auto found = storage.memory->lookup_world_fact(battery_query);
        const auto state = recovery.value()->status().memory.additional_world;
        return found && found.value().record && battery_processed == 1 &&
               found.value().record->provenance == std::vector{battery_written.value().event_id} &&
               state.size() == 1 && state.front().running && state.front().failures == 0;
    }));
    world_allowed = true;
    MIRA_CHECK(wait_until(storage.executor, [&] {
        const auto found = storage.memory->lookup_world_fact(query);
        return found && found.value().record &&
               found.value().record->provenance == std::vector{written.value().event_id};
    }));
    const auto denied_goals = goals->list({goal_owner, {}, 4, {}});
    MIRA_CHECK(denied_goals && denied_goals.value().records.empty() && classifications == 0);
    commitment_allowed = true;
    const auto read_goals = [&] { return goals->list({goal_owner, {}, 4, {}}); };
    const auto read_due = [&] {
        return goals->due_plans(
            {goal_owner,
             std::chrono::floor<std::chrono::milliseconds>(Timestamp::now().wall),
             4,
             {}});
    };
    MIRA_CHECK(wait_until(storage.executor, [&] {
        const auto page = read_goals();
        const auto due = read_due();
        const auto state = recovery.value()->status().dispatch;
        return page && page.value().records.size() == 1 && due && due.value().records.size() == 1 &&
               state->last_error && state->last_error->code == ErrorCode::PermissionDenied;
    }));
    const auto key = read_goals().value().records.front().key;
    const auto undispatched = goals->read_dispatch(key);
    MIRA_CHECK(undispatched && !undispatched.value() && simulator->executed_inputs().empty());
    const auto due = read_due().value().records.front();
    const GoalOccurrenceKey slot{due.key, due.revision, *due.next_at};
    const auto unprepared = goals->read_occurrence_dispatch(slot);
    MIRA_CHECK(unprepared && !unprepared.value());
    dispatch_allowed = true;
    const bool fulfilled = wait_until(storage.executor, [&] {
        const auto status = recovery.value()->status().dispatch;
        return status->fulfilled == 1 && status->started == 2;
    });
    if (!fulfilled) {
        const auto state = recovery.value()->status().dispatch;
        if (state->last_error)
            std::cerr << state->last_error->safe_message << '\n';
    }
    MIRA_CHECK(fulfilled);
    MIRA_CHECK(recovery.value()->close());
    const auto status = recovery.value()->status();
    MIRA_CHECK(!status.memory.record.running && !status.memory.skill.running &&
               !status.memory.world.running && status.memory.additional_world.size() == 1 &&
               !status.memory.additional_world.front().running && !status.commitment.running &&
               status.dispatch && !status.dispatch->running && status.dispatch->submitted == 2 &&
               status.dispatch->started == 2 && status.dispatch->fulfilled == 1);
    MIRA_CHECK(simulator->executed_inputs().size() == 2);
    MIRA_CHECK(recovery.value()->close());
    const auto committed_goals = read_goals();
    MIRA_CHECK(committed_goals && committed_goals.value().records.size() == 1 &&
               classifications == 1);
    const auto &goal = committed_goals.value().records.front();
    MIRA_CHECK(goal.definition && goal.definition->title == quote &&
               goal.definition->due_at == goal.definition->created_at &&
               goal.state == GoalState::Fulfilled);
    const auto occurrence_history = goals->list_occurrence_history({slot.plan});
    MIRA_CHECK(occurrence_history && occurrence_history.value().records.size() == 1);
    const auto &entry = occurrence_history.value().records.front();
    MIRA_CHECK(entry.dispatch && entry.dispatch->submission &&
               entry.dispatch->key.occurrence == slot);
    const auto read_completion = [&] {
        return goals->read_occurrence_completion(entry.dispatch->key, *storage.events,
                                                 make_control_context());
    };
    const auto occurrence_completion = read_completion();
    MIRA_CHECK(occurrence_completion && occurrence_completion.value());
    recovery.value().reset();
    MIRA_CHECK(goals->close());
    goals.reset();
    opened_goals = SqliteGoalStore::open_authorized(
        storage.executor, goal_options, [&](const GoalStoreAccess &access) {
            switch (access.operation) {
            case GoalStoreOperation::ReadDispatchDue:
            case GoalStoreOperation::ReadDue:
            case GoalStoreOperation::ReadPendingFulfillments:
                ++due_scan_attempts;
                return false;
            default:
                return true;
            }
        });
    MIRA_CHECK(opened_goals);
    goals = std::move(opened_goals).value();
    const GoalDispatchOwnerQuery owner_query{.as_of = slot.scheduled_at,
                                             .recover_recurring_only = true};
    const auto discovered = goals->dispatch_owners(owner_query);
    MIRA_CHECK(discovered && discovered.value().owners == std::vector{goal_owner});
    std::atomic<bool> revisited{false};
    auto resumed_commitment = commitment;
    resumed_commitment.observe = [&](const Result<GoalCommitmentPage> &page) {
        if (page && page.value().committed_through > 0 && page.value().goals.empty() &&
            page.value().recurring.empty())
            revisited = true;
    };
    // Record and admission reconciliation both try-lock the coordinator. Give
    // reconciliation the first turn on reopen, then verify Record resumes.
    std::atomic<bool> resume_record{false};
    std::atomic<bool> record_revisited{false};
    record.authorize = [&](const OperationContext &) -> std::optional<PrincipalContext> {
        if (!resume_record)
            return std::nullopt;
        return principal;
    };
    record.observe = [&](const SettledMemoryRecoveryReport &page) {
        if (!page.scan_error)
            record_revisited = true;
    };
    auto recovery_dispatch = dispatch;
    recovery_dispatch.options = {.interval = 10ms, .recover_recurring_only = true};
    auto reopened =
        start_with_dispatch(std::move(resumed_commitment), std::move(recovery_dispatch));
    MIRA_CHECK(reopened && wait_until(storage.executor, [&] {
                   const auto state = reopened.value()->status();
                   return revisited.load() && state.dispatch->completed_occurrences == 1 &&
                          state.memory.additional_world.front().scans > 0;
               }));
    resume_record = true;
    MIRA_CHECK(wait_until(storage.executor, [&] { return record_revisited.load(); }));
    MIRA_CHECK(reopened.value()->close() && classifications == 1 && battery_processed == 1);
    const auto recovered = reopened.value()->status().dispatch;
    if (recovered && recovered->last_error)
        std::cerr << recovered->last_error->safe_message << '\n';
    MIRA_CHECK(recovered && recovered->submitted == 0 && recovered->failures == 0);
    MIRA_CHECK(due_scan_attempts == 0 && simulator->executed_inputs().size() == 2);
    const auto drained = goals->dispatch_owners(owner_query);
    MIRA_CHECK(drained && drained.value().owners.empty() && due_scan_attempts == 0);
    const auto resumed_goals = read_goals();
    MIRA_CHECK(resumed_goals && resumed_goals.value().records.size() == 1 &&
               resumed_goals.value().records.front().key == goal.key &&
               resumed_goals.value().records.front().state == GoalState::Fulfilled);
    const auto resumed_plan = goals->read_plan(slot.plan);
    MIRA_CHECK(resumed_plan && resumed_plan.value() &&
               resumed_plan.value()->next_at == slot.scheduled_at + 24h);
    const auto resumed_completion = read_completion();
    MIRA_CHECK(resumed_completion && resumed_completion.value() &&
               resumed_completion.value()->event == occurrence_completion.value()->event &&
               resumed_completion.value()->completed_at ==
                   occurrence_completion.value()->completed_at);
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
    if (const auto result = recovers_record_skill_world_and_commitments_on_one_host(); result != 0)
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
