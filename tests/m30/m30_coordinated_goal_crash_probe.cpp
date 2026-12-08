#include "m28/m28_support.hpp"
#include "m30_goal_loop_support.hpp"
#include "m30_goal_recovery_probe_support.hpp"

#include <mira/adapters/simulator/simulator_environment.hpp>
#include <mira/coordinated_goal_recovery.hpp>
#include <mira/goal_dispatch_poller.hpp>
#include <mira/state_store.hpp>

#include <atomic>
#include <exception>
#include <filesystem>
#include <iostream>

namespace {
using namespace mira;
using namespace std::chrono_literals;

using mira::testing::hold_boundary;
using mira::testing::kDelivered;
constexpr std::string_view kRecurringResult = "recurring-after-result";
constexpr std::string_view kInitialRedelivery = "initial-redelivery";
constexpr std::string_view kRecurringRedelivery = "recurring-redelivery";
constexpr std::string_view kRecurringUncertainAction = "recurring-uncertain-action";
constexpr std::string_view kRecurringAutomaticRecovery = "recurring-automatic-recovery";

Id128 fixture_id(std::uint8_t discriminator) { return Id128{Id128::Bytes{discriminator}}; }

struct Host final {
    m28::CoordinatorFixture fixture;
    PrincipalContext principal = m28::make_principal();
    std::shared_ptr<adapters::simulator::SimulatorEnvironment> environment =
        std::make_shared<adapters::simulator::SimulatorEnvironment>();
    std::shared_ptr<FileEventStore> events;
    std::shared_ptr<SqliteGoalStore> goals;
    RuntimeId runtime_id;
    SessionId session;
    std::filesystem::path goal_store_path;

    Result<void> open(const std::filesystem::path &root) {
        principal.tenant_id = TenantId{fixture_id(1)};
        principal.user_id = UserId{fixture_id(2)};
        events = std::make_shared<FileEventStore>(root / "events");
        const auto recovered = events->recover({});
        if (!recovered)
            return recovered.error();
        goal_store_path = root / "goals.db";
        auto store = SqliteGoalStore::open(fixture.executor_, {.path = goal_store_path});
        if (!store)
            return store.error();
        goals = std::move(store).value();
        runtime_id = RuntimeId::generate();
        fixture.coordinator_ = std::make_unique<InteractionCoordinator>(
            CoordinatorConfig{}, *fixture.runtime_, fixture.executor_);
        fixture.coordinator_->set_event_store(events, runtime_id);
        if (const auto initialized = fixture.coordinator_->initialize(); !initialized)
            return initialized.error();
        const auto opened = fixture.runtime_->open_session(environment, {principal});
        if (!opened)
            return opened.error();
        const auto applied = opened.value().command.outcome(3s);
        if (!applied)
            return applied.error();
        if (applied.value().status != SettlementStatus::Applied)
            return error("fixture session did not open");
        session = opened.value().id;
        return {};
    }

    static Error error(const char *message) {
        return interaction_error(ErrorCode::InvalidState,
                                 InteractionDomainCode::RuntimeCommandFailed, message);
    }

    GoalKey key() const { return {{principal.tenant_id, principal.user_id}, fixture_id(3)}; }

    template <typename Predicate> bool wait_for(Predicate ready) {
        const auto until = std::chrono::steady_clock::now() + 3s;
        while (!ready() && std::chrono::steady_clock::now() < until)
            fixture.executor_.submit_delayed(5, [] {}).future.get();
        return ready();
    }

    Result<std::unique_ptr<GoalDispatchPoller>> start(GoalDispatchPrincipalProvider authorize,
                                                      CoordinatedGoalDispatchOptions options) {
        return start_coordinated_goal_dispatch(fixture.executor_, goals, key().owner,
                                               *fixture.runtime_, *fixture.coordinator_, session,
                                               events, std::move(authorize), std::move(options));
    }
};

bool double_kill_stage(std::string_view stage) {
    return stage == kInitialRedelivery || stage == kRecurringRedelivery ||
           stage == "continuation-redelivery" || stage == "continuation-with-history";
}

int write_occurrence_boundary(Host &host, const std::filesystem::path &root,
                              std::string_view stage) {
    const auto first = std::chrono::floor<std::chrono::milliseconds>(Timestamp::now().wall) - 1min;
    const auto plan = host.goals->create_plan(
        host.key(), {"Deliver the daily archive", EventId::generate(), first, 24h});
    MIRA_CHECK(plan);
    auto poller = host.start([&](const auto &) { return host.principal; },
                             {.interval = 10ms, .dispatch_recurring = true});
    MIRA_CHECK(poller && host.wait_for([&] { return poller.value()->status().submitted == 1; }));
    MIRA_CHECK(poller.value()->close());
    const GoalOccurrenceKey key{host.key(), 1, first};
    const auto dispatch = host.goals->read_occurrence_dispatch(key);
    MIRA_CHECK(dispatch && dispatch.value() && dispatch.value()->submission);
    MIRA_CHECK(host.goals->read_plan(host.key()).value()->next_at == first + 24h);
    if (stage == kRecurringResult) {
        const auto delivered = mira::testing::write_goal_result(
            host.fixture.executor_, *host.events, host.runtime_id, *dispatch.value()->submission);
        MIRA_CHECK(delivered && delivered.value().achieved >= Durability::ProcessCrash);
    }
    if (stage == kRecurringUncertainAction || stage == kRecurringAutomaticRecovery) {
        MIRA_CHECK(mira::testing::write_goal_action_history(
            host.fixture.executor_, *host.events, host.runtime_id, root,
            *dispatch.value()->submission, ActionId{fixture_id(4)}, true));
    }
    if (stage == kRecurringUncertainAction) {
        const auto closed = host.goals->update_occurrence_recovery(*dispatch.value());
        MIRA_CHECK(closed && closed.value());
    }
    return hold_boundary(root, stage);
}

int write_boundary(Host &host, const std::filesystem::path &root, std::string_view stage) {
    const auto now =
        std::chrono::floor<std::chrono::milliseconds>(std::chrono::system_clock::now());
    MIRA_CHECK(host.goals->create(host.key(), {GoalKind::Commitment,
                                               "Deliver the archive",
                                               EventId::generate(),
                                               now - 2h,
                                               now - 1min,
                                               {}}));
    auto poller = host.start([&](const auto &) { return host.principal; }, {.interval = 10ms});
    MIRA_CHECK(poller && host.wait_for([&] { return poller.value()->status().submitted == 1; }));
    MIRA_CHECK(poller.value()->close());
    const auto dispatch = host.goals->read_dispatch(host.key());
    MIRA_CHECK(dispatch && dispatch.value() && dispatch.value()->submission);
    if (stage == "after-result") {
        const auto delivered = mira::testing::write_goal_result(
            host.fixture.executor_, *host.events, host.runtime_id, *dispatch.value()->submission);
        MIRA_CHECK(delivered && delivered.value().achieved >= Durability::ProcessCrash);
    }
    if (stage == "after-action-start" || stage == "uncertain-action" ||
        stage == "automatic-recovery" ||
        (double_kill_stage(stage) && stage != kInitialRedelivery)) {
        const auto task = *dispatch.value()->submission;
        MIRA_CHECK(mira::testing::write_goal_action_history(
            host.fixture.executor_, *host.events, host.runtime_id, root, task,
            ActionId{fixture_id(4)}, stage != "after-action-start"));
    }
    const auto unfinished = host.goals->reconcile_dispatch_completion(
        dispatch.value()->key, *host.events, make_control_context());
    MIRA_CHECK(unfinished && !unfinished.value());
    return hold_boundary(root, stage);
}

int verify_pending_effects(Host &host, const CoordinatedGoalRecoveryHost &services,
                           const auto &initial, auto verify_recovery) {
    const auto &dispatch = initial.dispatch;
    const auto &task = *dispatch.submission;
    const auto authorize = [&](const auto &) { return host.principal; };
    const auto verify = [&](auto verifier, const GoalDispatchPrincipalProvider &current_principal) {
        return host.fixture.executor_
            .submit_auto([&] {
                auto context = make_control_context();
                context.deadline = context.started_at.monotonic + 3s;
                return verify_recovery(services, host.runtime_id, dispatch.key, current_principal,
                                       verifier, context, RecoveryPolicy{});
            })
            .get();
    };
    const auto refuse = [](const auto &, const auto &) { return false; };
    const auto unconfirmed = verify(refuse, authorize);
    MIRA_CHECK(unconfirmed && unconfirmed.value().dispatch == dispatch);
    MIRA_CHECK(unconfirmed.value().recovery.durable_sequence == initial.recovery.durable_sequence);
    MIRA_CHECK(unconfirmed.value().recovery.checkpoint->recovery_verification_sequence == 0);

    const auto concurrent = verify(
        [&](const auto &, const auto &) -> Result<bool> {
            const auto appended =
                host.events->append({EventId::generate(),
                                     host.runtime_id,
                                     task.session,
                                     task.task,
                                     {"fixture.goal.concurrent.v1", "{}", EventClass::Critical}});
            if (!appended)
                return appended.error();
            return true;
        },
        authorize);
    MIRA_CHECK(!concurrent && concurrent.error().code == ErrorCode::InvalidState);

    const auto accept = [](const auto &, const auto &) { return true; };
    const auto interrupted = verify(accept, [&](const auto &) -> Result<PrincipalContext> {
        EventSliceQuery query;
        query.session_id = task.session;
        query.task_id = task.task;
        query.event_type = "RecoveryObservationRecorded";
        const auto observed = host.events->read_slice(query);
        if (!observed)
            return observed.error();
        auto principal = host.principal;
        if (!observed.value().events.empty())
            principal.grants.clear();
        return principal;
    });
    MIRA_CHECK(!interrupted && interrupted.error().code == ErrorCode::PermissionDenied);
    const auto partial = verify(refuse, authorize);
    MIRA_CHECK(partial && partial.value().recovery.checkpoint);
    const auto &projection = *partial.value().recovery.checkpoint;
    MIRA_CHECK(projection.current_observation && projection.recovery_verification_sequence == 0);
    MIRA_CHECK(projection.verification_pending ==
               initial.recovery.checkpoint->verification_pending);
    MIRA_CHECK(partial.value().recovery.pending_side_effects.size() ==
               initial.recovery.pending_side_effects.size());

    const auto verified = verify(
        [&](const auto &report, const auto &context) -> Result<bool> {
            if (report.dispatch != dispatch || context.operation != dispatch.key.operation)
                return Host::error("fixture verifier lost its dispatch identity");
            if (!report.observation || !report.observation->screen ||
                report.observation->id == projection.current_observation->observation_id)
                return Host::error("fixture verifier did not receive a fresh observation");
            if (context.session != task.session || context.task != task.task ||
                context.task_epoch != initial.recovery.task_epoch)
                return Host::error("fixture verifier lost its task identity");
            if (report.recovery.pending_side_effects.size() !=
                initial.recovery.pending_side_effects.size())
                return Host::error("fixture verifier lost its pending actions");
            if (!report.recovery.pending_side_effects.empty() &&
                report.recovery.pending_side_effects.front().action_id != ActionId{fixture_id(4)})
                return Host::error("fixture verifier lost its pending action identity");
            return true;
        },
        authorize);
    if (!verified)
        std::cerr << verified.error().safe_message << '\n';
    MIRA_CHECK(verified && verified.value().dispatch == dispatch && verified.value().observation);
    const auto &outcome = verified.value().recovery;
    MIRA_CHECK(outcome.checkpoint && outcome.checkpoint->current_observation &&
               outcome.checkpoint->current_observation->observation_id ==
                   verified.value().observation->id);
    MIRA_CHECK(outcome.durable_sequence > partial.value().recovery.durable_sequence &&
               outcome.checkpoint->recovery_verification_sequence == outcome.durable_sequence);
    MIRA_CHECK(!outcome.checkpoint->verification_pending && outcome.pending_side_effects.empty());
    return 0;
}

int continue_and_complete(Host &host, const CoordinatedGoalRecoveryHost &services,
                          const GoalDispatchReceipt &original, SessionSequence witness) {
    const auto authorize = [&](const auto &) { return host.principal; };
    const auto continued = host.fixture.executor_
                               .submit_auto([&] {
                                   auto context = make_control_context();
                                   context.deadline = context.started_at.monotonic + 3s;
                                   return continue_coordinated_goal_recovery(
                                       services, original.key, host.session, authorize, context);
                               })
                               .get();
    if (!continued)
        std::cerr << continued.error().safe_message << '\n';
    MIRA_CHECK(continued && continued.value().dispatch.submission);
    const auto &next = continued.value().dispatch;
    const auto &source = continued.value().source_checkpoint;
    MIRA_CHECK(next.key.goal == original.key.goal && next.key.revision == original.key.revision &&
               next.key.operation != original.key.operation);
    MIRA_CHECK(source.task_id == original.submission->task &&
               source.recovery_verification_sequence == witness);
    MIRA_CHECK(next.submission->session == host.session &&
               next.submission->task != original.submission->task);
    const auto snapshot = host.fixture.runtime_->task_snapshot(next.submission->task);
    MIRA_CHECK(snapshot && snapshot.value().state == TaskState::Idle &&
               snapshot.value().admission_operation == next.key.operation &&
               snapshot.value().user_constraints ==
                   std::vector<std::string>{"Keep the original archive"});
    const auto admission = host.fixture.coordinator_->lookup_task_admission(
        host.principal, next.key.operation, make_control_context());
    MIRA_CHECK(admission && admission.value() && admission.value()->task == next.submission->task);

    const auto completion =
        host.fixture.runtime_->complete_task(next.submission->task, {TaskState::Completed, {}});
    MIRA_CHECK(completion);
    const auto applied = completion.value().outcome(3s);
    MIRA_CHECK(applied && applied.value().status == SettlementStatus::Applied);
    return 0;
}

int fulfill_continuation(Host &host) {
    const auto expected = host.goals->read_dispatch(host.key());
    MIRA_CHECK(expected && expected.value() && expected.value()->submission);
    MIRA_CHECK(host.goals->close());
    host.goals.reset();
    auto reopened = SqliteGoalStore::open(host.fixture.executor_, {.path = host.goal_store_path});
    MIRA_CHECK(reopened);
    host.goals = std::move(reopened).value();
    auto poller = host.start([&](const auto &) { return host.principal; }, {.interval = 10ms});
    MIRA_CHECK(poller && host.wait_for([&] { return poller.value()->status().fulfilled == 1; }));
    MIRA_CHECK(poller.value()->close() && poller.value()->status().submitted == 0);
    const auto dispatch = host.goals->read_dispatch(host.key());
    MIRA_CHECK(dispatch && dispatch.value() == expected.value());
    const auto goal = host.goals->read(host.key());
    MIRA_CHECK(goal && goal.value() && goal.value()->state == GoalState::Fulfilled);
    return 0;
}

int verify_task_history(Host &host, const std::filesystem::path &root,
                        const GoalDispatchReceipt &original, std::string_view stage,
                        bool reopened = false) {
    auto checkpoints =
        SqliteCheckpointStore::open(host.fixture.executor_, {.path = root / "checkpoints.db"});
    MIRA_CHECK(checkpoints);
    const CoordinatedGoalRecoveryHost services{
        *host.goals,     *host.fixture.runtime_, *host.fixture.coordinator_,
        *host.events,    *checkpoints.value(),   *host.environment,
        {.screen = true}};
    const auto evaluate = [&](PrincipalContext principal, bool cancelled = false) {
        return host.fixture.executor_
            .submit_auto([&, principal = std::move(principal), cancelled] {
                auto operation = make_control_context();
                operation.deadline = operation.started_at.monotonic + 3s;
                operation.cancellation_requested = [cancelled] { return cancelled; };
                return evaluate_coordinated_goal_recovery(
                    services, original.key, [&](const auto &) { return principal; }, operation);
            })
            .get();
    };
    const auto cancelled = evaluate(host.principal, true);
    MIRA_CHECK(!cancelled && cancelled.error().code == ErrorCode::Cancelled);
    auto revoked = host.principal;
    revoked.grants.clear();
    const auto denied = evaluate(revoked);
    MIRA_CHECK(!denied && denied.error().code == ErrorCode::PermissionDenied);
    const auto evaluation = evaluate(host.principal);
    MIRA_CHECK(evaluation && evaluation.value().dispatch == original);
    const auto &report = evaluation.value();
    if (reopened) {
        MIRA_CHECK(report.recovery.checkpoint && report.recovery.checkpoint->current_observation);
        const auto &projection = *report.recovery.checkpoint;
        MIRA_CHECK(projection.recovery_verification_sequence == report.recovery.durable_sequence);
        MIRA_CHECK(projection.recovery_verification_sequence >
                   projection.current_observation->sequence);
        MIRA_CHECK(!projection.verification_pending &&
                   report.recovery.pending_side_effects.empty());
        if (const int result = continue_and_complete(host, services, original,
                                                     projection.recovery_verification_sequence);
            result != 0)
            return result;
    } else if (stage == "before-result") {
        MIRA_CHECK(report.recovery.action == RecoveryAction::NoState && !report.observation);
    } else {
        const bool uncertain = stage == "uncertain-action";
        MIRA_CHECK(report.observation && !report.observation->id.is_nil());
        MIRA_CHECK(report.recovery.checkpoint && report.recovery.task_epoch == 3 &&
                   report.recovery.checkpoint->goal_statement == "Deliver the archive");
        MIRA_CHECK(report.recovery.action ==
                   (uncertain ? RecoveryAction::ResumeObserving : RecoveryAction::ResumeVerifying));
        MIRA_CHECK(report.recovery.pending_side_effects.size() == (uncertain ? 1u : 0u));
        if (uncertain)
            MIRA_CHECK(report.recovery.pending_side_effects.front().action_id ==
                       ActionId{fixture_id(4)});
        const auto too_early = host.fixture.executor_
                                   .submit_auto([&] {
                                       auto context = make_control_context();
                                       context.deadline = context.started_at.monotonic + 3s;
                                       return continue_coordinated_goal_recovery(
                                           services, original.key, host.session,
                                           [&](const auto &) { return host.principal; }, context);
                                   })
                                   .get();
        MIRA_CHECK(!too_early && too_early.error().code == ErrorCode::InvalidState);
        if (const int result =
                verify_pending_effects(host, services, report, verify_coordinated_goal_recovery);
            result != 0)
            return result;
    }
    MIRA_CHECK(host.environment->executed_inputs().empty());
    MIRA_CHECK(checkpoints.value()->close());
    return 0;
}

int verify_automatic_recovery(Host &host, const std::filesystem::path &root,
                              const GoalDispatchReceipt &original, bool fail_start,
                              bool successor_has_history) {
    const bool redelivery = original.continuation_source.has_value();
    const auto source_task =
        redelivery ? original.continuation_source->task : original.submission->task;
    const auto source_session =
        redelivery ? original.continuation_source->session : original.submission->session;
    auto checkpoints =
        SqliteCheckpointStore::open(host.fixture.executor_, {.path = root / "checkpoints.db"});
    MIRA_CHECK(checkpoints);
    auto settings = std::make_shared<CoordinatedGoalAutomaticRecovery>();
    settings->runtime = host.runtime_id;
    const std::shared_ptr<SqliteCheckpointStore> checkpoint_store = std::move(checkpoints).value();
    settings->checkpoints = checkpoint_store;
    settings->environment = host.environment;
    settings->verification_components.screen = true;
    std::atomic<bool> satisfied{false};
    std::atomic<std::size_t> observations{0};
    std::size_t started = 0;
    const auto expected_action = ActionId{fixture_id(redelivery ? 5 : 4)};
    settings->verify = [&](const CoordinatedGoalRecoveryReport &report,
                           const OperationContext &context) -> Result<bool> {
        const auto &checkpoint = report.recovery.checkpoint;
        if ((redelivery && !successor_has_history) || report.dispatch != original ||
            context.task != original.submission->task || !report.observation ||
            !report.observation->screen || !checkpoint || !checkpoint->verification_pending ||
            checkpoint->recent_actions.size() != 1 ||
            checkpoint->recent_actions.front().action_id != expected_action ||
            !host.environment->executed_inputs().empty())
            return Host::error("automatic recovery lost the original verification binding");
        const auto &effects = report.recovery.pending_side_effects;
        if (!redelivery && (effects.size() != 1 || effects.front().action_id != expected_action))
            return Host::error("automatic recovery lost the original effect");
        ++observations;
        return satisfied.load();
    };
    settings->start_continuation = [&](const CoordinatedGoalContinuation &continuation,
                                       const OperationContext &context) -> Result<void> {
        ++started;
        const auto &dispatch = continuation.dispatch;
        const auto &source = continuation.source_checkpoint;
        if (!dispatch.submission || dispatch.key.operation == original.key.operation ||
            dispatch.key.goal != original.key.goal ||
            dispatch.key.revision != original.key.revision ||
            dispatch.key.operation != context.operation ||
            dispatch.submission->task != context.task ||
            dispatch.submission->session != context.session || context.session != host.session ||
            source.task_id != source_task || source.session_id != source_session ||
            source.recovery_verification_sequence == 0 ||
            source.goal_statement != "Deliver the archive" || !source.current_observation ||
            dispatch.continuation_source !=
                GoalContinuationSource{source_session, source_task,
                                       source.recovery_verification_sequence} ||
            (redelivery && dispatch.continuation_source != original.continuation_source))
            return Host::error("automatic recovery handoff binding disagrees");
        const auto current = host.goals->read_dispatch(host.key());
        const auto snapshot = host.fixture.runtime_->task_snapshot(context.task);
        if (!current || current.value() != dispatch || !snapshot ||
            snapshot.value().session_id != context.session ||
            snapshot.value().user_constraints !=
                std::vector<std::string>{"Keep the original archive"})
            return Host::error("automatic recovery handoff task is unavailable");
        if (fail_start) {
            if (successor_has_history) {
                const auto body =
                    ActionId{fixture_id(5)}.to_string() + "|" + context.task.to_string() + "|3|1|" +
                    digest_string("successor-action").to_string() + "|ui|archive|screen";
                const auto recorded =
                    host.events->append({EventId::generate(),
                                         host.runtime_id,
                                         context.session,
                                         context.task,
                                         {"ActionDispatchStarted", body, EventClass::Critical}});
                if (!recorded)
                    return recorded.error();
            }
            return Host::error("fixture continuation launch failed");
        }
        if (const auto executed = mira::testing::run_goal_loop(
                host.fixture.executor_, host.environment, host.events, host.runtime_id,
                snapshot.value(), source.goal_statement, context,
                source.current_observation->observation_id);
            !executed)
            return executed.error();
        const auto command =
            host.fixture.runtime_->complete_task(context.task, {TaskState::Completed, {}});
        if (!command)
            return command.error();
        const auto applied = command.value().outcome(3s);
        if (!applied || applied.value().status != SettlementStatus::Applied)
            return Host::error("fixture successor could not complete");
        return {};
    };
    auto poller =
        host.start([&](const auto &) { return host.principal; },
                   {.interval = 10ms,
                    .recover_interrupted = settings,
                    .start_task = [](std::string_view, const OperationContext &) -> Result<bool> {
                        return Host::error("task history was bypassed by initial redelivery");
                    }});
    MIRA_CHECK(poller && host.wait_for([&] { return poller.value()->status().scans >= 2; }));
    MIRA_CHECK(observations == 0);
    const auto before_release = host.goals->read_dispatch(host.key());
    MIRA_CHECK(before_release && before_release.value() == original);
    const auto release = host.fixture.runtime_->release_human_takeover(host.session);
    MIRA_CHECK(release && release.value().outcome(3s));
    if (!redelivery || successor_has_history) {
        MIRA_CHECK(host.wait_for(
            [&] { return observations >= 2 || poller.value()->status().failures != 0; }));
        if (const auto status = poller.value()->status(); status.last_error)
            std::cerr << status.last_error->safe_message << '\n';
        MIRA_CHECK(observations >= 2);
        const auto pending = host.goals->read_dispatch(host.key());
        MIRA_CHECK(pending && pending.value() == original);
        if (redelivery) {
            MIRA_CHECK(poller.value()->close());
            const auto status = poller.value()->status();
            MIRA_CHECK(started == 0 && status.continued == 0 && status.submitted == 0 &&
                       status.fulfilled == 0 && status.failures == 0);
            const auto goal = host.goals->read(host.key());
            MIRA_CHECK(goal && goal.value() && goal.value()->state == GoalState::Pending);
            MIRA_CHECK(host.environment->executed_inputs().empty());
            return 0;
        }
        satisfied = true;
    }
    MIRA_CHECK(host.wait_for([&] {
        const auto status = poller.value()->status();
        return status.fulfilled == 1 || status.failures != 0;
    }));
    MIRA_CHECK(poller.value()->close());
    const auto status = poller.value()->status();
    const auto successor = host.goals->read_dispatch(host.key());
    MIRA_CHECK(successor && successor.value() && successor.value()->submission &&
               successor.value()->submission != original.submission &&
               successor.value()->continuation_source);
    const auto &task = *successor.value()->submission;
    if (fail_start) {
        MIRA_CHECK(started == 1 && status.continued == 0 && status.submitted == 0 &&
                   status.fulfilled == 0 && status.failures == 1 && status.last_error &&
                   status.last_error->safe_message == "fixture continuation launch failed");
        MIRA_CHECK(host.environment->executed_inputs().empty());
        EventSliceQuery query;
        query.session_id = task.session;
        query.task_id = task.task;
        const auto page = host.events->read_slice(query);
        MIRA_CHECK(page && page.value().events.size() == (successor_has_history ? 1U : 0U) &&
                   !page.value().has_more);
        const auto goal = host.goals->read(host.key());
        MIRA_CHECK(goal && goal.value() && goal.value()->state == GoalState::Pending);
        return 0;
    }
    if (status.last_error)
        std::cerr << status.last_error->safe_message << '\n';
    MIRA_CHECK(status.continued == 1 && status.submitted == 0 && status.failures == 0 &&
               status.fulfilled == 1 && started == 1);
    const auto goal = host.goals->read(host.key());
    MIRA_CHECK(goal && goal.value() && goal.value()->state == GoalState::Fulfilled);
    MIRA_CHECK(host.environment->executed_inputs().size() == 1);
    if (redelivery)
        MIRA_CHECK(observations == 0);
    EventSliceQuery query;
    query.session_id = task.session;
    query.task_id = task.task;
    query.limit = 2;
    SessionSequence previous = 0;
    for (const auto type :
         {std::string_view{"UserMessageInjected"}, std::string_view{"ModelRequestPrepared"},
          std::string_view{"ActionDispatchStarted"}, std::string_view{"VerificationResult"},
          std::string_view{"LoopSettled"}, kVerifiedTaskCompletionEvent}) {
        query.event_type = type;
        const auto page = host.events->read_slice(query);
        MIRA_CHECK(page && page.value().events.size() == 1 && !page.value().has_more);
        const auto &event = page.value().events.front();
        MIRA_CHECK(event.runtime_id == host.runtime_id && event.session_sequence > previous);
        previous = event.session_sequence;
    }
    MIRA_CHECK(checkpoint_store->close());
    return 0;
}

int verify_initial_redelivery(Host &host, const std::filesystem::path &root,
                              const GoalDispatchReceipt &original, bool fail_start) {
    MIRA_CHECK(!original.continuation_source);
    const auto task_events = [&](const GoalDispatchSubmission &task, std::string_view type = {}) {
        EventSliceQuery query;
        query.session_id = task.session;
        query.task_id = task.task;
        if (!type.empty())
            query.event_type = type;
        query.limit = 1;
        return host.events->read_slice(query);
    };
    const auto history = task_events(*original.submission);
    MIRA_CHECK(history && history.value().events.empty() && !history.value().has_more);

    auto checkpoints =
        SqliteCheckpointStore::open(host.fixture.executor_, {.path = root / "checkpoints.db"});
    MIRA_CHECK(checkpoints);
    auto recovery = std::make_shared<CoordinatedGoalAutomaticRecovery>();
    recovery->runtime = host.runtime_id;
    recovery->checkpoints = std::move(checkpoints).value();
    recovery->environment = host.environment;
    recovery->verify = [](const auto &, const auto &) -> Result<bool> {
        return Host::error("unstarted dispatch was sent to recovery verification");
    };
    recovery->start_continuation = [](const auto &, const auto &) -> Result<void> {
        return Host::error("unstarted dispatch was sent to the continuation starter");
    };

    std::size_t started = 0;
    CoordinatedGoalDispatchOptions options{.interval = 10ms, .recover_interrupted = recovery};
    options.start_task = [&](std::string_view title,
                             const OperationContext &context) -> Result<bool> {
        ++started;
        const auto current = host.goals->read_dispatch(host.key());
        const auto task = host.fixture.runtime_->task_snapshot(context.task);
        if (!current || !current.value() || !current.value()->submission ||
            current.value()->continuation_source ||
            current.value()->key.revision != original.key.revision ||
            current.value()->prepared_at != original.prepared_at ||
            current.value()->key.operation == original.key.operation ||
            current.value()->submission->task == original.submission->task ||
            current.value()->key.operation != context.operation ||
            current.value()->submission->task != context.task ||
            current.value()->submission->session != context.session ||
            context.session != host.session || !task || task.value().epoch != context.task_epoch ||
            !task.value().user_constraints.empty() || !context.deadline ||
            title != "Deliver the archive" || !host.environment->executed_inputs().empty())
            return Host::error("initial redelivery handoff binding disagrees");
        if (fail_start)
            return Host::error("fixture initial dispatch left unstarted");
        if (const auto executed =
                mira::testing::run_goal_loop(host.fixture.executor_, host.environment, host.events,
                                             host.runtime_id, task.value(), title, context);
            !executed)
            return executed.error();
        const auto command =
            host.fixture.runtime_->complete_task(context.task, {TaskState::Completed, {}});
        if (!command)
            return command.error();
        const auto applied = command.value().outcome(3s);
        if (!applied || applied.value().status != SettlementStatus::Applied)
            return Host::error("fixture initial redelivery could not complete");
        return true;
    };

    auto poller = host.start([&](const auto &) { return host.principal; }, std::move(options));
    MIRA_CHECK(poller && host.wait_for([&] { return poller.value()->status().scans >= 2; }));
    const auto before_release = host.goals->read_dispatch(host.key());
    MIRA_CHECK(before_release && before_release.value() == original);
    const auto release = host.fixture.runtime_->release_human_takeover(host.session);
    MIRA_CHECK(release && release.value().outcome(3s));
    MIRA_CHECK(host.wait_for([&] {
        const auto status = poller.value()->status();
        return status.fulfilled == 1 || status.failures != 0;
    }));
    MIRA_CHECK(poller.value()->close());
    const auto status = poller.value()->status();
    const auto current = host.goals->read_dispatch(host.key());
    const auto goal = host.goals->read(host.key());
    MIRA_CHECK(started == 1 && status.submitted == 0 && status.started == 0 && goal &&
               goal.value() && current && current.value() && current.value()->submission &&
               current.value() != original);
    const auto old_history = task_events(*original.submission);
    MIRA_CHECK(old_history && old_history.value().events.empty() && !old_history.value().has_more);
    if (fail_start) {
        MIRA_CHECK(status.failures == 1 && status.last_error &&
                   status.last_error->safe_message == "fixture initial dispatch left unstarted");
        MIRA_CHECK(status.continued == 0 && status.fulfilled == 0 &&
                   goal.value()->state == GoalState::Pending &&
                   host.environment->executed_inputs().empty());
        const auto new_history = task_events(*current.value()->submission);
        MIRA_CHECK(new_history && new_history.value().events.empty() &&
                   !new_history.value().has_more);
        return 0;
    }
    if (status.last_error)
        std::cerr << status.last_error->safe_message << '\n';
    MIRA_CHECK(status.continued == 1 && status.fulfilled == 1 && status.failures == 0 &&
               goal.value()->state == GoalState::Fulfilled &&
               host.environment->executed_inputs().size() == 1);
    const auto completion = task_events(*current.value()->submission, kVerifiedTaskCompletionEvent);
    MIRA_CHECK(completion && completion.value().events.size() == 1 &&
               !completion.value().has_more &&
               completion.value().events.front().runtime_id == host.runtime_id);
    return 0;
}

int verify_occurrence_redelivery(Host &host, const std::filesystem::path &root, bool fail_start) {
    const auto plan = host.goals->read_plan(host.key());
    MIRA_CHECK(plan && plan.value() && plan.value()->definition && plan.value()->next_at);
    const GoalOccurrenceKey key{host.key(), plan.value()->revision,
                                plan.value()->definition->first_at};
    const auto original = host.goals->read_occurrence_dispatch(key);
    const auto recorded = host.goals->read_occurrence(key);
    MIRA_CHECK(original && original.value() && original.value()->submission && recorded &&
               recorded.value() && *plan.value()->next_at == key.scheduled_at + 24h);
    const auto &old_task = *original.value()->submission;
    MIRA_CHECK(old_task.session != host.session &&
               !host.fixture.runtime_->task_snapshot(old_task.task));
    const auto read_task = [&](const GoalDispatchSubmission &task, std::string_view type = {}) {
        EventSliceQuery query;
        query.session_id = task.session;
        query.task_id = task.task;
        if (!type.empty())
            query.event_type = type;
        query.limit = 1;
        return host.events->read_slice(query);
    };

    auto checkpoints =
        SqliteCheckpointStore::open(host.fixture.executor_, {.path = root / "checkpoints.db"});
    MIRA_CHECK(checkpoints);
    auto recovery = std::make_shared<CoordinatedGoalAutomaticRecovery>();
    recovery->runtime = host.runtime_id;
    recovery->checkpoints = std::move(checkpoints).value();
    recovery->environment = host.environment;
    recovery->verify = [](const auto &, const auto &) -> Result<bool> {
        return Host::error("recurring redelivery attempted one-shot verification");
    };
    recovery->start_continuation = [](const auto &, const auto &) -> Result<void> {
        return Host::error("recurring redelivery attempted one-shot continuation");
    };
    CoordinatedGoalDispatchOptions options{.interval = 10ms,
                                           .page_size = 1,
                                           .dispatch_recurring = true,
                                           .recover_interrupted = recovery};
    std::size_t starts = 0;
    options.start_occurrence = [&](std::string_view title,
                                   const GoalOccurrenceDispatchReceipt &receipt,
                                   const OperationContext &context) -> Result<bool> {
        ++starts;
        const auto binding = host.goals->read_occurrence_dispatch(key);
        const auto task = host.fixture.runtime_->task_snapshot(context.task);
        if (title != "Deliver the daily archive" || !binding || binding.value() != receipt ||
            !receipt.submission || binding.value()->key.operation != context.operation ||
            original.value()->key.operation == context.operation || old_task.task == context.task ||
            binding.value()->prepared_at != original.value()->prepared_at ||
            binding.value()->submission->session != host.session ||
            context.session != host.session || binding.value()->submission->task != context.task ||
            !task || task.value().epoch != context.task_epoch || !context.deadline)
            return Host::error("recurring redelivery handoff binding disagrees");
        if (fail_start)
            return Host::error("fixture recurring dispatch left unstarted");
        const auto executed =
            mira::testing::run_goal_loop(host.fixture.executor_, host.environment, host.events,
                                         host.runtime_id, task.value(), title, context);
        if (!executed)
            return executed.error();
        const auto command =
            host.fixture.runtime_->complete_task(context.task, {TaskState::Completed, {}});
        if (!command)
            return command.error();
        const auto applied = command.value().outcome(3s);
        if (!applied || applied.value().status != SettlementStatus::Applied)
            return Host::error("fixture recurring redelivery could not complete");
        return true;
    };

    const auto takeover = host.fixture.runtime_->request_human_takeover(host.session);
    MIRA_CHECK(takeover && takeover.value().outcome(3s));
    auto poller = host.start([&](const auto &) { return host.principal; }, std::move(options));
    MIRA_CHECK(poller && host.wait_for([&] { return poller.value()->status().scans >= 2; }));
    MIRA_CHECK(host.goals->read_occurrence_dispatch(key).value() == original.value());
    const auto release = host.fixture.runtime_->release_human_takeover(host.session);
    MIRA_CHECK(release && release.value().outcome(3s));
    MIRA_CHECK(host.wait_for([&] {
        const auto status = poller.value()->status();
        if (status.failures != 0)
            return true;
        if (status.continued != 1)
            return false;
        const auto pending = host.goals->pending_occurrence_recoveries(key.plan.owner, 1);
        return pending && pending.value().records.empty();
    }));
    MIRA_CHECK(poller.value()->close());
    const auto status = poller.value()->status();
    const auto current = host.goals->read_occurrence_dispatch(key);
    MIRA_CHECK(starts == 1 && status.submitted == 0 && status.started == 0 && current &&
               current.value() && current.value()->submission &&
               current.value() != original.value());
    MIRA_CHECK(host.goals->read_occurrence(key).value()->recorded_at ==
               recorded.value()->recorded_at);
    MIRA_CHECK(host.goals->read_plan(host.key()).value()->next_at == plan.value()->next_at);
    const auto old_history = read_task(old_task);
    MIRA_CHECK(old_history && old_history.value().events.empty() && !old_history.value().has_more);
    if (fail_start) {
        MIRA_CHECK(status.continued == 0 && status.failures == 1 && status.last_error &&
                   status.last_error->safe_message == "fixture recurring dispatch left unstarted" &&
                   host.environment->executed_inputs().empty());
        const auto history = read_task(*current.value()->submission);
        MIRA_CHECK(history && history.value().events.empty() && !history.value().has_more);
    } else {
        if (status.last_error)
            std::cerr << status.last_error->safe_message << '\n';
        MIRA_CHECK(status.continued == 1 && status.failures == 0 &&
                   host.environment->executed_inputs().size() == 1);
        const auto completed =
            read_task(*current.value()->submission, kVerifiedTaskCompletionEvent);
        MIRA_CHECK(completed && completed.value().events.size() == 1 &&
                   completed.value().events.front().runtime_id == host.runtime_id);
    }
    return 0;
}

int poll_occurrence_continuation(Host &host, const std::filesystem::path &root,
                                 const GoalOccurrenceDispatchReceipt &previous) {
    const auto recorded = host.goals->read_occurrence(previous.key.occurrence);
    const auto plan = host.goals->read_plan(host.key());
    auto checkpoints =
        SqliteCheckpointStore::open(host.fixture.executor_, {.path = root / "checkpoints.db"});
    MIRA_CHECK(recorded && recorded.value() && plan && plan.value() && checkpoints);
    const bool automatic = !previous.continuation_source;
    std::atomic<bool> accept_verification{false};
    std::atomic<unsigned> verification_calls{0};
    auto recovery = std::make_shared<CoordinatedGoalAutomaticRecovery>();
    recovery->runtime = host.runtime_id;
    recovery->checkpoints = std::move(checkpoints).value();
    recovery->environment = host.environment;
    recovery->verify = [](const auto &, const auto &) -> Result<bool> { return false; };
    recovery->start_continuation = [](const auto &, const auto &) -> Result<void> {
        return Host::error("unexpected one-shot continuation");
    };
    if (automatic) {
        recovery->verification_components = {.screen = true};
        recovery->verify_occurrence = [&](const auto &report, const auto &context) -> Result<bool> {
            const auto &effects = report.recovery.pending_side_effects;
            if (report.dispatch != previous || context.operation != previous.key.operation ||
                context.session != previous.submission->session ||
                context.task != previous.submission->task || !report.observation ||
                !report.observation->screen || effects.size() != 1 ||
                effects.front().action_id != ActionId{fixture_id(4)})
                return Host::error("fixture recurring verification lost source binding");
            const bool accepted = accept_verification.load();
            ++verification_calls;
            return accepted;
        };
    }
    recovery->start_occurrence_continuation = [&](const auto &continued,
                                                  const auto &context) -> Result<void> {
        const auto &next = continued.dispatch;
        const auto &source = continued.source_checkpoint;
        const auto witness = previous.continuation_source.value_or(
            GoalContinuationSource{previous.submission->session, previous.submission->task,
                                   source.recovery_verification_sequence});
        const auto saved = host.goals->read_occurrence_dispatch(previous.key.occurrence);
        const auto task = host.fixture.runtime_->task_snapshot(context.task);
        if (!saved || saved.value() != next || next.key.operation == previous.key.operation ||
            next.prepared_at != previous.prepared_at || next.continuation_source != witness ||
            source.task_id != witness.task || source.session_id != witness.session ||
            witness.verification_sequence == 0 ||
            source.recovery_verification_sequence != witness.verification_sequence ||
            !source.current_observation || !task || task.value().id == previous.submission->task ||
            context.session != host.session || context.task_epoch != task.value().epoch ||
            context.operation != next.key.operation ||
            task.value().user_constraints != std::vector<std::string>{"Keep the original archive"})
            return Host::error("fixture occurrence redelivery lost continuation binding");
        const auto executed = mira::testing::run_goal_loop(
            host.fixture.executor_, host.environment, host.events, host.runtime_id, task.value(),
            "Deliver the daily archive", context, source.current_observation->observation_id);
        if (!executed)
            return executed.error();
        const auto complete =
            host.fixture.runtime_->complete_task(context.task, {TaskState::Completed, {}});
        if (!complete)
            return complete.error();
        const auto applied = complete.value().outcome(3s);
        if (!applied || applied.value().status != SettlementStatus::Applied)
            return Host::error("fixture occurrence redelivery could not complete");
        return {};
    };
    const auto takeover = host.fixture.runtime_->request_human_takeover(host.session);
    MIRA_CHECK(takeover && takeover.value().outcome(3s));
    auto poller =
        host.start([&](const auto &) { return host.principal; },
                   {.interval = 10ms, .dispatch_recurring = true, .recover_interrupted = recovery});
    MIRA_CHECK(poller && host.wait_for([&] { return poller.value()->status().scans >= 2; }));
    MIRA_CHECK(host.goals->read_occurrence_dispatch(previous.key.occurrence).value() == previous);
    MIRA_CHECK(verification_calls.load() == 0 && host.environment->executed_inputs().empty());
    const auto release = host.fixture.runtime_->release_human_takeover(host.session);
    MIRA_CHECK(release && release.value().outcome(3s));
    if (automatic) {
        MIRA_CHECK(host.wait_for([&] { return verification_calls.load() > 0; }));
        MIRA_CHECK(poller.value()->status().continued == 0);
        MIRA_CHECK(host.goals->read_occurrence_dispatch(previous.key.occurrence).value() ==
                   previous);
        accept_verification = true;
    }
    MIRA_CHECK(host.wait_for([&] {
        const auto status = poller.value()->status();
        return status.failures != 0 ||
               (status.continued == 1 &&
                host.goals->pending_occurrence_recoveries(host.key().owner, 1)
                    .value()
                    .records.empty());
    }));
    MIRA_CHECK(poller.value()->close());
    const auto status = poller.value()->status();
    if (status.last_error)
        std::cerr << status.last_error->safe_message << '\n';
    MIRA_CHECK(status.failures == 0 && status.continued == 1 && status.submitted == 0 &&
               host.environment->executed_inputs().size() == 1);
    const auto next = host.goals->read_occurrence_dispatch(previous.key.occurrence);
    MIRA_CHECK(next && next.value() && next.value() != previous);
    const auto prior =
        host.goals->read_occurrence_completion(previous.key, *host.events, make_control_context());
    const auto current = host.goals->read_occurrence_completion(next.value()->key, *host.events,
                                                                make_control_context());
    MIRA_CHECK(prior && !prior.value() && current && current.value());
    MIRA_CHECK(host.goals->read_occurrence(previous.key.occurrence).value()->recorded_at ==
               recorded.value()->recorded_at);
    MIRA_CHECK(host.goals->read_plan(host.key()).value()->next_at == plan.value()->next_at);
    return 0;
}

int verify_occurrence_history(Host &host, const std::filesystem::path &root,
                              bool record_before_kill) {
    const auto history = host.goals->list_occurrence_history({host.key()});
    MIRA_CHECK(history && history.value().records.size() == 1);
    const auto &entry = history.value().records.front();
    MIRA_CHECK(entry.dispatch && entry.dispatch->submission);
    const auto dispatch = *entry.dispatch;
    if (!record_before_kill) {
        MIRA_CHECK(dispatch.continuation_source);
        return poll_occurrence_continuation(host, root, dispatch);
    }
    const auto pending = host.goals->pending_occurrence_recoveries(host.key().owner, 1);
    MIRA_CHECK(pending && pending.value().records.empty());
    const auto before = host.goals->read_plan(host.key());
    MIRA_CHECK(before && before.value());
    auto checkpoints =
        SqliteCheckpointStore::open(host.fixture.executor_, {.path = root / "checkpoints.db"});
    MIRA_CHECK(checkpoints);
    const CoordinatedGoalRecoveryHost services{
        *host.goals,     *host.fixture.runtime_, *host.fixture.coordinator_,
        *host.events,    *checkpoints.value(),   *host.environment,
        {.screen = true}};
    const auto evaluate = [&](const GoalOccurrenceDispatchKey &key,
                              const PrincipalContext &principal, bool cancelled = false) {
        return host.fixture.executor_
            .submit_auto([&] {
                auto context = make_control_context();
                context.deadline = context.started_at.monotonic + 3s;
                context.cancellation_requested = [cancelled] { return cancelled; };
                return evaluate_coordinated_occurrence_recovery(
                    services, key, [&](const auto &) { return principal; }, context);
            })
            .get();
    };
    auto stale = dispatch.key;
    stale.operation = OperationId::generate();
    const auto wrong_dispatch = evaluate(stale, host.principal);
    MIRA_CHECK(!wrong_dispatch && wrong_dispatch.error().code == ErrorCode::InvalidState);
    const auto cancelled = evaluate(dispatch.key, host.principal, true);
    MIRA_CHECK(!cancelled && cancelled.error().code == ErrorCode::Cancelled);
    auto revoked = host.principal;
    revoked.grants.clear();
    const auto denied = evaluate(dispatch.key, revoked);
    MIRA_CHECK(!denied && denied.error().code == ErrorCode::PermissionDenied);

    const auto evaluated = evaluate(dispatch.key, host.principal);
    MIRA_CHECK(evaluated && evaluated.value().dispatch == dispatch);
    const auto &report = evaluated.value();
    MIRA_CHECK(report.observation && !report.observation->id.is_nil() &&
               report.observation->session_id == dispatch.submission->session &&
               report.observation->screen);
    MIRA_CHECK(report.recovery.action == RecoveryAction::ResumeObserving &&
               report.recovery.checkpoint && report.recovery.task_epoch == 3);
    const auto try_continue = [&] {
        return host.fixture.executor_
            .submit_auto([&] {
                auto context = make_control_context();
                context.deadline = context.started_at.monotonic + 3s;
                return continue_coordinated_occurrence_recovery(
                    services, dispatch.key, host.session,
                    [&](const auto &) { return host.principal; }, context);
            })
            .get();
    };
    const auto premature = try_continue();
    MIRA_CHECK(!premature && premature.error().code == ErrorCode::InvalidState);
    MIRA_CHECK(report.recovery.pending_side_effects.size() == 1 &&
               report.recovery.pending_side_effects.front().action_id == ActionId{fixture_id(4)});
    const auto second = evaluate(dispatch.key, host.principal);
    MIRA_CHECK(second && second.value().observation &&
               second.value().observation->id != report.observation->id &&
               second.value().recovery.durable_sequence == report.recovery.durable_sequence);
    if (const int result =
            verify_pending_effects(host, services, report, verify_coordinated_occurrence_recovery);
        result != 0)
        return result;
    MIRA_CHECK(host.environment->executed_inputs().empty());
    const auto after = host.goals->read_plan(host.key());
    MIRA_CHECK(after && after.value() && after.value()->next_at == before.value()->next_at);
    const auto current = host.goals->read_occurrence_dispatch(dispatch.key.occurrence);
    MIRA_CHECK(current && current.value() == entry.dispatch);
    const auto continued = try_continue();
    MIRA_CHECK(continued && continued.value().dispatch.continuation_source &&
               continued.value().source_checkpoint.task_id == dispatch.submission->task);
    const auto stale_continuation = try_continue();
    MIRA_CHECK(!stale_continuation && stale_continuation.error().code == ErrorCode::InvalidState);
    const auto unstarted = host.goals->pending_occurrence_recoveries(host.key().owner, 1);
    MIRA_CHECK(unstarted && unstarted.value().records == std::vector{continued.value().dispatch});
    MIRA_CHECK(checkpoints.value()->close());
    return 0;
}

int verify_occurrence_result(Host &host, bool reopened) {
    const auto history = host.goals->list_occurrence_history({host.key()});
    MIRA_CHECK(history && history.value().records.size() == 1);
    const auto &entry = history.value().records.front();
    MIRA_CHECK(entry.dispatch && entry.dispatch->submission);
    const auto &original = *entry.dispatch;
    const auto read_proof = [&] {
        return host.goals->read_occurrence_completion(original.key, *host.events,
                                                      make_control_context());
    };
    const auto before = read_proof();
    MIRA_CHECK(before && before.value().has_value() == reopened);
    std::atomic<bool> accept{reopened};
    CoordinatedGoalDispatchOptions options{.interval = 10ms, .dispatch_recurring = true};
    options.find_occurrence_completion_source =
        [&](const auto &key, const auto &submission,
            const auto &operation) -> Result<std::optional<GoalDispatchCompletionSource>> {
        if (key != original.key || submission != *original.submission ||
            operation.operation != key.operation || operation.task != submission.task ||
            operation.session != submission.session)
            return Host::error("occurrence result lookup changed the source binding");
        return mira::testing::find_goal_result(*host.events, submission);
    };
    options.verify_occurrence_completion_source = [&](const auto &receipt, const auto &event,
                                                      const auto &) -> Result<WallTimePoint> {
        if (!accept || receipt != original || event.payload.type != kDelivered ||
            event.payload.data != "{}")
            return Host::error("occurrence result not confirmed");
        return event.timestamp.wall;
    };
    const auto takeover = host.fixture.runtime_->request_human_takeover(host.session);
    MIRA_CHECK(takeover && takeover.value().outcome(3s));
    auto poller = host.start([&](const auto &) { return host.principal; }, std::move(options));
    MIRA_CHECK(poller);
    if (!reopened) {
        MIRA_CHECK(host.wait_for([&] { return poller.value()->status().failures > 0; }));
        MIRA_CHECK(!read_proof().value());
        accept = true;
    }
    MIRA_CHECK(host.wait_for([&] {
        const auto status = poller.value()->status();
        return reopened ? status.scans >= 2 : status.completed_occurrences == 1;
    }));
    MIRA_CHECK(poller.value()->close());
    const auto status = poller.value()->status();
    MIRA_CHECK(status.completed_occurrences == (reopened ? 0U : 1U) && status.submitted == 0 &&
               status.continued == 0 && host.environment->executed_inputs().empty());
    MIRA_CHECK(read_proof().value() &&
               host.goals->read_occurrence_dispatch(entry.key).value() == original);
    MIRA_CHECK(
        host.goals->pending_occurrence_recoveries(host.key().owner, 1).value().records.empty());
    MIRA_CHECK(host.goals->read_plan(host.key()).value()->next_at == entry.key.scheduled_at + 24h);
    return 0;
}

int verify_recovery(Host &host, const std::filesystem::path &root, std::string_view stage,
                    bool fail_start = false) {
    if (stage == kRecurringResult)
        return verify_occurrence_result(host, false);
    if (stage == kRecurringRedelivery)
        return verify_occurrence_redelivery(host, root, fail_start);
    if (stage == kRecurringUncertainAction)
        return verify_occurrence_history(host, root, fail_start);
    if (stage == kRecurringAutomaticRecovery) {
        const auto history = host.goals->list_occurrence_history({host.key()});
        MIRA_CHECK(history && history.value().records.size() == 1);
        const auto &dispatch = history.value().records.front().dispatch;
        MIRA_CHECK(dispatch && dispatch->submission && !dispatch->continuation_source);
        return poll_occurrence_continuation(host, root, *dispatch);
    }
    const bool has_result = stage == "after-result";
    const auto dispatch = host.goals->read_dispatch(host.key());
    MIRA_CHECK(dispatch && dispatch.value() && dispatch.value()->submission);
    const auto &original = *dispatch.value();
    const auto &task = *original.submission;
    MIRA_CHECK(host.session != task.session && !host.fixture.runtime_->task_snapshot(task.task));
    if (double_kill_stage(stage) && stage != kInitialRedelivery)
        MIRA_CHECK(original.continuation_source.has_value() != fail_start);
    const auto takeover = host.fixture.runtime_->request_human_takeover(host.session);
    MIRA_CHECK(takeover && takeover.value().outcome(3s));
    if (stage == kInitialRedelivery)
        return verify_initial_redelivery(host, root, original, fail_start);
    if (stage == "automatic-recovery" || double_kill_stage(stage))
        return verify_automatic_recovery(host, root, original, fail_start,
                                         stage == "continuation-with-history");
    if (!has_result) {
        if (const int result = verify_task_history(host, root, original, stage); result != 0)
            return result;
    }
    std::atomic<bool> granted{false};
    std::atomic<bool> revoked_during_verify{false};
    std::atomic<std::size_t> lookups{0};
    CoordinatedGoalDispatchOptions options{.interval = 10ms};
    options.find_completion_source = [&](const GoalDispatchKey &key,
                                         const GoalDispatchSubmission &submission,
                                         const OperationContext &context)
        -> Result<std::optional<GoalDispatchCompletionSource>> {
        ++lookups;
        if (key != original.key || submission != task || context.operation != key.operation ||
            context.session != task.session || context.task != task.task)
            return Host::error("fixture recovery changed the dispatch binding");
        return mira::testing::find_goal_result(*host.events, task);
    };
    options.verify_completion_source = [&](const GoalDispatchReceipt &, const EventEnvelope &event,
                                           const OperationContext &) -> Result<WallTimePoint> {
        if (event.payload.type != kDelivered || event.payload.data != "{}")
            return Host::error("fixture event does not confirm delivery");
        if (!revoked_during_verify.exchange(true))
            granted = false;
        return event.timestamp.wall;
    };
    auto poller = host.start(
        [&](const OperationContext &) {
            auto current = host.principal;
            if (!granted.load())
                current.grants.clear();
            return current;
        },
        std::move(options));
    MIRA_CHECK(poller && host.wait_for([&] {
        const auto status = poller.value()->status();
        return status.last_error && status.last_error->code == ErrorCode::PermissionDenied;
    }));
    MIRA_CHECK(lookups == 0);
    granted = true;
    if (has_result) {
        MIRA_CHECK(host.wait_for([&] { return revoked_during_verify && !granted; }));
        const auto denied_before = poller.value()->status().failures;
        MIRA_CHECK(host.wait_for([&] {
            const auto status = poller.value()->status();
            return status.failures > denied_before && status.last_error &&
                   status.last_error->code == ErrorCode::PermissionDenied;
        }));
        const auto no_proof = host.goals->reconcile_dispatch_completion(original.key, *host.events,
                                                                        make_control_context());
        MIRA_CHECK(no_proof && !no_proof.value());
        granted = true;
    }
    MIRA_CHECK(host.wait_for(
        [&] { return has_result ? poller.value()->status().fulfilled == 1 : lookups >= 2; }));
    MIRA_CHECK(poller.value()->close());
    MIRA_CHECK(poller.value()->status().submitted == 0);
    const auto unchanged = host.goals->read_dispatch(host.key());
    MIRA_CHECK(unchanged && unchanged.value() == original);
    const auto goal = host.goals->read(host.key());
    MIRA_CHECK(goal && goal.value());
    MIRA_CHECK(goal.value()->state == (has_result ? GoalState::Fulfilled : GoalState::Pending));
    return 0;
}
} // namespace

int main(int argc, char **argv) try {
    if (argc != 4)
        return 2;
    const std::string_view mode = argv[1];
    const std::filesystem::path root = argv[2];
    const std::string_view stage = argv[3];
    if (stage != "after-result" && stage != "before-result" && stage != "after-action-start" &&
        stage != "uncertain-action" && stage != "automatic-recovery" &&
        stage != kRecurringUncertainAction && stage != kRecurringAutomaticRecovery &&
        stage != kRecurringResult && !double_kill_stage(stage))
        return 2;
    if (mode != "write-kill" && mode != "verify" && mode != "verify-reopened" &&
        mode != "continue-kill")
        return 2;
    if (mode == "continue-kill" && stage != kRecurringUncertainAction && !double_kill_stage(stage))
        return 2;
    if (mode == "verify-reopened" && stage != "after-action-start" && stage != "uncertain-action" &&
        stage != kRecurringResult)
        return 2;
    if (mode == "write-kill")
        std::filesystem::create_directories(root);
    Host host;
    MIRA_CHECK(host.open(root));
    int result = 0;
    if (mode == "write-kill") {
        result = stage == kRecurringRedelivery || stage == kRecurringUncertainAction ||
                         (stage == kRecurringAutomaticRecovery || stage == kRecurringResult)
                     ? write_occurrence_boundary(host, root, stage)
                     : write_boundary(host, root, stage);
    } else if (mode == "continue-kill") {
        result = verify_recovery(host, root, stage, true);
        if (result == 0)
            result = hold_boundary(root, stage);
    } else if (mode == "verify") {
        result = verify_recovery(host, root, stage);
    } else if (stage == kRecurringResult) {
        result = verify_occurrence_result(host, true);
    } else {
        const auto original = host.goals->read_dispatch(host.key());
        MIRA_CHECK(original && original.value() && original.value()->submission);
        result = verify_task_history(host, root, *original.value(), stage, true);
        if (result == 0)
            result = fulfill_continuation(host);
    }
    MIRA_CHECK(host.fixture.coordinator_->close());
    MIRA_CHECK(host.goals->close());
    return result;
} catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
} catch (...) {
    std::cerr << "unexpected coordinated goal probe failure\n";
    return 1;
}
