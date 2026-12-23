#include "m30_goal_dispatch_support.hpp"
#include "m30_goal_loop_support.hpp"
#include "support/subagent_test_support.hpp"

#include <mira/goal_dispatch_poller.hpp>

#include <atomic>
#include <exception>
#include <future>
#include <iostream>
#include <map>
#include <stdexcept>

namespace {
using namespace mira;
using namespace std::chrono_literals;
using mira::testing::FulfillmentFixture;
using mira::testing::now_ms;

Error test_launch_error(const char *reason) {
    return interaction_error(ErrorCode::InvalidState, InteractionDomainCode::RuntimeCommandFailed,
                             reason);
}

int task_role_receives_immediate_and_scheduled_work() {
    FulfillmentFixture fixture;
    auto &runtime = *fixture.host.runtime_;
    auto &executor = fixture.host.executor_;
    const auto immediate = fixture.submit("role-handoff");
    MIRA_CHECK(immediate && immediate.value().task_id && immediate.value().session_id);
    const auto session = *immediate.value().session_id;
    const GoalKey goal{fixture.owner, Id128::generate()};
    const GoalKey plan{fixture.owner, Id128::generate()};
    const auto now = now_ms();
    const GoalOccurrenceKey occurrence{plan, 1, now - 1min};
    MIRA_CHECK(fixture.goals->create(goal, {GoalKind::Commitment,
                                            "Check the manifest",
                                            EventId::generate(),
                                            now - 2h,
                                            now - 1min,
                                            {}}));
    MIRA_CHECK(fixture.goals->create_plan(
        plan, {"Review recurring report", EventId::generate(), occurrence.scheduled_at, 24h}));

    ModelRouter router;
    auto profile = std::make_shared<ModelProfile>(
        mira::testing::make_profile(ProtocolDialect::OpenAIResponsesV1, "https://api.test"));
    router.register_profile(profile);
    ModelGateway gateway(executor, std::move(router), nullptr, PriceTable{});
    auto probe = std::make_shared<mira::testing::SubagentProbe>();
    probe->blocked = true;
    gateway.register_provider(
        std::make_shared<mira::testing::SubagentProbeProvider>(*profile, probe));
    auto artifacts = std::make_shared<MemoryArtifactStore>();
    std::vector<std::unique_ptr<SubagentCoordinator>> owners;
    std::vector<std::shared_future<Result<ConversationLoopResult>>> results;
    const auto start = [&](TaskId id) -> Result<bool> {
        const auto task = runtime.task_snapshot(id);
        if (!task)
            return task.error();
        auto owner = std::make_unique<SubagentCoordinator>(executor, task.value(), fixture.events,
                                                           artifacts, fixture.runtime_id);
        auto started = owner->start_parent(runtime, gateway, profile->id, nullptr);
        if (!started)
            return started.error();
        owners.push_back(std::move(owner));
        results.push_back(started.value());
        return true;
    };
    MIRA_CHECK(start(*immediate.value().task_id));
    // Neither the callback title nor the scan cancellation/deadline is task input.
    auto poller = start_coordinated_goal_dispatch(
        executor, fixture.goals, fixture.owner, runtime, *fixture.host.coordinator_, session,
        fixture.events, [&](const auto &) { return fixture.principal; },
        {.interval = 10ms,
         .dispatch_recurring = true,
         .start_task = [&](std::string_view, const OperationContext &scan) {
             return start(scan.task);
         }});
    MIRA_CHECK(poller && fixture.wait_for([&] { return poller.value()->status().started == 2; }));
    MIRA_CHECK(poller.value()->close());
    poller.value().reset();
    probe->release();
    MIRA_CHECK(results.size() == 3);
    for (auto &result : results) {
        MIRA_CHECK(result.wait_for(3s) == std::future_status::ready);
        MIRA_CHECK(result.get() && result.get().value().outcome == ConversationOutcome::Answered);
    }
    for (auto &owner : owners)
        MIRA_CHECK(owner->close());
    const auto due = fixture.goals->read_dispatch(goal).value();
    const auto recurring = fixture.goals->read_occurrence_dispatch(occurrence).value();
    MIRA_CHECK(due && due->submission && recurring && recurring->submission);
    std::map<TaskId, std::string> expected{
        {*immediate.value().task_id, "Review the archive"},
        {due->submission->task, "Check the manifest"},
        {recurring->submission->task, "Review recurring report"}};
    for (const auto &request : probe->recorded()) {
        MIRA_CHECK(expected.contains(request.task_id) && request.task_epoch == 0);
        MIRA_CHECK(request.input.front().provenance.source == "mira.task.system.v1");
        const auto &text = std::get<TextPart>(request.input.at(1).content.front()).text;
        MIRA_CHECK(text == "Request: " + expected.at(request.task_id));
        const auto task = runtime.task_snapshot(request.task_id);
        MIRA_CHECK(task && task.value().state == TaskState::Observing &&
                   !task.value().terminal_outcome);
        expected.erase(request.task_id);
    }
    MIRA_CHECK(expected.empty() && fixture.goals->read(goal).value()->state == GoalState::Pending);
    return 0;
}

int coordinated_poller_starts_durable_submissions() {
    FulfillmentFixture fixture;
    auto &runtime = *fixture.host.runtime_;
    auto environment = std::make_shared<adapters::simulator::SimulatorEnvironment>();
    const auto session = runtime.open_session(environment, {fixture.principal});
    MIRA_CHECK(session && session.value().command.outcome(3s));
    const GoalKey goal{fixture.owner, Id128::generate()};
    const GoalKey plan{fixture.owner, Id128::generate()};
    const GoalKey rejected{fixture.owner, Id128::generate()};
    const auto now = now_ms();
    const GoalOccurrenceKey occurrence{plan, 1, now - 1min};
    MIRA_CHECK(fixture.goals->create(goal, {GoalKind::Commitment,
                                            "Review the archive",
                                            EventId::generate(),
                                            now - 2h,
                                            now - 1min,
                                            {}}));
    MIRA_CHECK(fixture.goals->create_plan(
        plan, {"Review recurring report", EventId::generate(), occurrence.scheduled_at, 24h}));
    MIRA_CHECK(fixture.goals->create(
        rejected,
        {GoalKind::Commitment, "Refuse launch", EventId::generate(), now - 2h, now - 1min, {}}));

    std::size_t launches = 0;
    const auto starter = [&](std::string_view title,
                             const OperationContext &context) -> Result<bool> {
        ++launches;
        const auto matches = [&](const auto &receipt) {
            return receipt && receipt.value() && receipt.value()->submission &&
                   receipt.value()->key.operation == context.operation &&
                   receipt.value()->submission->session == context.session &&
                   receipt.value()->submission->task == context.task;
        };
        if (title == "Refuse launch" && matches(fixture.goals->read_dispatch(rejected)))
            return test_launch_error("fixture launch refused");
        if (title == "Review the archive") {
            if (!matches(fixture.goals->read_dispatch(goal)))
                return test_launch_error("goal reached starter before durable registration");
        } else if (title == "Review recurring report") {
            if (!matches(fixture.goals->read_occurrence_dispatch(occurrence)))
                return test_launch_error("occurrence reached starter before durable registration");
        } else {
            return test_launch_error("unexpected launch title");
        }
        const auto task = runtime.task_snapshot(context.task);
        if (!task || context.session != session.value().id ||
            context.task_epoch != task.value().epoch || !context.deadline ||
            context.cancelled_or_expired(Timestamp::now()))
            return test_launch_error("admitted task launch context disagrees");
        const auto executed =
            mira::testing::run_goal_loop(fixture.host.executor_, environment, fixture.events,
                                         fixture.runtime_id, task.value(), title, context);
        if (!executed)
            return executed.error();
        if (!fixture.complete(context.task))
            return test_launch_error("verified goal did not complete");
        return true;
    };
    auto poller = start_coordinated_goal_dispatch(
        fixture.host.executor_, fixture.goals, fixture.owner, runtime, *fixture.host.coordinator_,
        session.value().id, fixture.events, [&](const auto &) { return fixture.principal; },
        {.interval = 10ms, .dispatch_recurring = true, .start_task = starter});
    MIRA_CHECK(poller && fixture.wait_for([&] {
        const auto status = poller.value()->status();
        return (status.started == 2 && status.fulfilled == 1) || status.failures > 1;
    }));
    MIRA_CHECK(poller.value()->close());
    const auto status = poller.value()->status();
    if (status.last_error && status.last_error->safe_message != "fixture launch refused")
        std::cerr << status.last_error->safe_message << '\n';
    MIRA_CHECK(status.submitted == 3 && status.started == 2 && status.fulfilled == 1 &&
               status.failures == 1 && status.last_error &&
               status.last_error->safe_message == "fixture launch refused" && launches == 3);
    MIRA_CHECK(environment->executed_inputs().size() == 2);
    MIRA_CHECK(fixture.goals->read(goal).value()->state == GoalState::Fulfilled);
    MIRA_CHECK(fixture.goals->read(rejected).value()->state == GoalState::Pending);
    const auto refused = fixture.goals->read_dispatch(rejected);
    MIRA_CHECK(refused && refused.value() && refused.value()->submission);
    const auto failed = runtime.task_snapshot(refused.value()->submission->task);
    MIRA_CHECK(failed && failed.value().state == TaskState::Failed &&
               failed.value().admission_operation == refused.value()->key.operation &&
               failed.value().terminal_outcome && failed.value().terminal_outcome->error &&
               failed.value().terminal_outcome->error->safe_message == "fixture launch refused" &&
               !failed.value().completion_evidence);
    MIRA_CHECK(!fixture.complete(failed.value().id));
    MIRA_CHECK(fixture.goals->read_plan(plan).value()->next_at == occurrence.scheduled_at + 24h);
    poller.value().reset();
    MIRA_CHECK(fixture.reopen_goals());
    const auto history = fixture.goals->list_occurrence_history({plan, 1});
    MIRA_CHECK(history && history.value().records.size() == 1 && !history.value().next);
    const auto &trigger = history.value().records.front();
    MIRA_CHECK(trigger.key == occurrence && trigger.recorded && trigger.dispatch &&
               trigger.dispatch->submission);
    const auto &key = trigger.dispatch->key;
    const auto operation = make_control_context();
    const auto evidence =
        fixture.goals->read_occurrence_completion(key, *fixture.events, operation);
    MIRA_CHECK(evidence && evidence.value() && !evidence.value()->event.is_nil() &&
               evidence.value()->completed_at >= trigger.dispatch->submission->submitted_at);
    const auto stale = fixture.goals->read_occurrence_completion(
        {occurrence, OperationId::generate()}, *fixture.events, operation);
    MIRA_CHECK(stale && !stale.value());

    // An admitted occurrence can advance the schedule before its task has completed.
    const GoalOccurrenceKey next{plan, 1, occurrence.scheduled_at + 24h};
    const auto prepared = fixture.goals->prepare_occurrence_dispatch(next, next.scheduled_at);
    MIRA_CHECK(prepared && fixture.goals->record_occurrence_submission(
                               prepared.value().key,
                               {session.value().id, TaskId::generate(), next.scheduled_at}));
    const auto pending =
        fixture.goals->read_occurrence_completion(prepared.value().key, *fixture.events, operation);
    MIRA_CHECK(pending && !pending.value());
    MIRA_CHECK(fixture.goals->erase_plan(plan));
    const auto erased = fixture.goals->read_occurrence_completion(key, *fixture.events, operation);
    MIRA_CHECK(erased && !erased.value());
    MIRA_CHECK(fixture.goals->list_occurrence_history({plan}).value().records.empty());

    return 0;
}

int recurring_start_rejection(ErrorCode expected) {
    FulfillmentFixture fixture;
    auto &runtime = *fixture.host.runtime_;
    const auto session = runtime.open_session(fixture.host.environment_, {fixture.principal});
    MIRA_CHECK(session && session.value().command.outcome(3s));
    const GoalKey plan{fixture.owner, Id128::generate()};
    const GoalOccurrenceKey occurrence{plan, 1, now_ms() - 1min};
    MIRA_CHECK(fixture.goals->create_plan(
        plan, {"Review recurring report", EventId::generate(), occurrence.scheduled_at, 24h}));

    std::size_t launches = 0;
    const auto authorize = [&](const OperationContext &op) -> Result<PrincipalContext> {
        if (!op.task.is_nil() && expected == ErrorCode::PermissionDenied)
            return interaction_error(expected, InteractionDomainCode::PermissionDenied,
                                     "authorization withdrawn after admission");
        return fixture.principal;
    };
    const auto start = [&](std::string_view, const GoalOccurrenceDispatchReceipt &,
                           const OperationContext &) -> Result<bool> {
        ++launches;
        if (expected == ErrorCode::Unavailable)
            return false;
        if (expected == ErrorCode::ExecutionUncertain)
            throw std::runtime_error("private diagnostic");
        return interaction_error(expected, InteractionDomainCode::RuntimeCommandFailed,
                                 "fixture interrupted start");
    };
    auto poller = start_coordinated_goal_dispatch(
        fixture.host.executor_, fixture.goals, fixture.owner, runtime, *fixture.host.coordinator_,
        session.value().id, fixture.events, authorize,
        {.interval = 10ms, .dispatch_recurring = true, .start_occurrence = start});
    MIRA_CHECK(poller && fixture.wait_for([&] { return poller.value()->status().scans >= 2; }));
    MIRA_CHECK(poller.value()->close());
    const auto status = poller.value()->status();
    MIRA_CHECK(status.submitted == 1 && status.started == 0 && status.failures == 1 &&
               status.last_error && status.last_error->code == expected &&
               status.last_error->safe_message.find("private diagnostic") == std::string::npos &&
               launches == (expected == ErrorCode::PermissionDenied ? 0U : 1U));
    const auto receipt = fixture.goals->read_occurrence_dispatch(occurrence);
    MIRA_CHECK(receipt && receipt.value() && receipt.value()->submission);
    const auto task = runtime.task_snapshot(receipt.value()->submission->task);
    MIRA_CHECK(task && task.value().admission_operation == receipt.value()->key.operation &&
               task.value().terminal_outcome && !task.value().completion_evidence);
    if (expected == ErrorCode::Cancelled) {
        MIRA_CHECK(task.value().state == TaskState::Cancelled);
    } else {
        const auto &error = task.value().terminal_outcome->error;
        MIRA_CHECK(task.value().state == TaskState::Failed && error && error->code == expected &&
                   error->safe_message == status.last_error->safe_message);
    }
    const auto evidence = fixture.goals->read_occurrence_completion(
        receipt.value()->key, *fixture.events, make_control_context());
    MIRA_CHECK(evidence && !evidence.value());
    return 0;
}

int closing_during_registration_cancels_unstarted_task() {
    std::promise<void> recording;
    auto entered = recording.get_future();
    OperationContext scan;
    FulfillmentFixture fixture;
    auto &runtime = *fixture.host.runtime_;
    const auto session = runtime.open_session(fixture.host.environment_, {fixture.principal});
    MIRA_CHECK(session && session.value().command.outcome(3s));
    MIRA_CHECK(fixture.reopen_goals([&](const GoalStoreAccess &access) {
        if (access.operation != GoalStoreOperation::RecordDispatchSubmission)
            return true;
        // Hold the write until close() requests stop, then finish registration.
        recording.set_value();
        return fixture.wait_for([&] { return scan.cancelled(); });
    }));
    const GoalKey goal{fixture.owner, Id128::generate()};
    const auto now = now_ms();
    MIRA_CHECK(fixture.goals->create(
        goal,
        {GoalKind::Commitment, "Review report", EventId::generate(), now - 2h, now - 1min, {}}));
    bool launched = false;
    auto poller = start_coordinated_goal_dispatch(
        fixture.host.executor_, fixture.goals, fixture.owner, runtime, *fixture.host.coordinator_,
        session.value().id, fixture.events,
        [&](const OperationContext &op) {
            scan = op;
            return fixture.principal;
        },
        {.interval = 10ms, .start_task = [&](std::string_view, const OperationContext &) {
             launched = true;
             return true;
         }});
    MIRA_CHECK(poller && entered.wait_for(3s) == std::future_status::ready);
    MIRA_CHECK(poller.value()->close());
    const auto status = poller.value()->status();
    MIRA_CHECK(!launched && status.submitted == 1 && status.started == 0 && status.failures == 0);
    const auto receipt = fixture.goals->read_dispatch(goal);
    MIRA_CHECK(receipt && receipt.value() && receipt.value()->submission);
    const auto task = runtime.task_snapshot(receipt.value()->submission->task);
    MIRA_CHECK(task && task.value().state == TaskState::Cancelled &&
               !task.value().completion_evidence);
    return 0;
}

int coordinated_poller_dispatches_and_fulfills_a_due_goal() {
    FulfillmentFixture fixture;
    auto &runtime = *fixture.host.runtime_;
    auto &coordinator = *fixture.host.coordinator_;
    const auto session = runtime.open_session(fixture.host.environment_, {fixture.principal});
    MIRA_CHECK(session && session.value().command.outcome(3s));
    auto takeover = runtime.request_human_takeover(session.value().id);
    MIRA_CHECK(takeover && takeover.value().outcome(3s));
    const GoalKey goal{fixture.owner, Id128::generate()};
    const auto now = now_ms();
    constexpr std::string_view title = "Review the archive";
    MIRA_CHECK(fixture.goals->create(
        goal,
        {GoalKind::Commitment, std::string(title), EventId::generate(), now - 2h, now - 1min, {}}));
    enum class StandingAccess { Withheld, Ungranted, Granted };
    std::atomic access{StandingAccess::Withheld};
    const auto start = [&] {
        return start_coordinated_goal_dispatch(
            fixture.host.executor_, fixture.goals, fixture.owner, runtime, coordinator,
            session.value().id, fixture.events,
            [&](const OperationContext &) -> Result<PrincipalContext> {
                const auto current = access.load();
                if (current == StandingAccess::Withheld)
                    return interaction_error(ErrorCode::PermissionDenied,
                                             InteractionDomainCode::PermissionDenied,
                                             "fixture withheld standing authorization");
                auto principal = fixture.principal;
                if (current == StandingAccess::Ungranted)
                    principal.grants.clear();
                return principal;
            },
            {.interval = 10ms});
    };
    auto poller = start();
    MIRA_CHECK(poller);
    const auto saw = [&](ErrorCode code) {
        const auto status = poller.value()->status();
        return status.last_error && status.last_error->code == code;
    };
    MIRA_CHECK(fixture.wait_for([&] { return saw(ErrorCode::PermissionDenied); }));
    MIRA_CHECK(!fixture.goals->read_dispatch(goal).value());
    access = StandingAccess::Ungranted;
    MIRA_CHECK(fixture.wait_for([&] { return saw(ErrorCode::InvalidState); }));
    MIRA_CHECK(!fixture.goals->read_dispatch(goal).value());
    const auto resumed = runtime.release_human_takeover(session.value().id);
    MIRA_CHECK(resumed && resumed.value().outcome(3s));
    MIRA_CHECK(fixture.wait_for([&] { return saw(ErrorCode::PermissionDenied); }));
    MIRA_CHECK(!fixture.goals->read_dispatch(goal).value());
    access = StandingAccess::Granted;
    MIRA_CHECK(fixture.wait_for([&] { return poller.value()->status().submitted == 1; }));
    MIRA_CHECK(poller.value()->close());
    poller.value().reset();
    const auto receipt = fixture.goals->read_dispatch(goal);
    MIRA_CHECK(receipt && receipt.value() && receipt.value()->submission);
    const auto &dispatched = *receipt.value();
    const auto task = runtime.task_snapshot(dispatched.submission->task);
    MIRA_CHECK(task && task.value().state == TaskState::Idle &&
               task.value().session_id == session.value().id &&
               task.value().admission_operation == dispatched.key.operation);
    const auto admitted = coordinator.lookup_task_admission(
        fixture.principal, dispatched.key.operation, make_control_context());
    MIRA_CHECK(admitted && admitted.value() &&
               admitted.value()->task == dispatched.submission->task);
    MIRA_CHECK(fixture.complete(dispatched.submission->task));
    MIRA_CHECK(fixture.reopen_goals());

    // An earlier prepared dispatch with no durable admission cannot re-submit.
    const GoalKey unresolved{fixture.owner, Id128::generate()};
    MIRA_CHECK(fixture.goals->create(
        unresolved,
        {GoalKind::Commitment, "Earlier task", EventId::generate(), now - 2h, now - 2min, {}}));
    MIRA_CHECK(fixture.goals->prepare_dispatch(unresolved, 1, now_ms()));
    takeover = runtime.request_human_takeover(session.value().id);
    MIRA_CHECK(takeover && takeover.value().outcome(3s));
    poller = start();
    MIRA_CHECK(poller && fixture.wait_for([&] {
        const auto status = poller.value()->status();
        return status.fulfilled == 1 && status.unresolved_reconciliations > 0;
    }));
    MIRA_CHECK(poller.value()->close() && poller.value()->status().submitted == 0);
    const auto fulfilled = fixture.goals->read(goal);
    MIRA_CHECK(fulfilled && fulfilled.value() && fulfilled.value()->state == GoalState::Fulfilled);
    const auto unresolved_receipt = fixture.goals->read_dispatch(unresolved);
    MIRA_CHECK(unresolved_receipt && unresolved_receipt.value() &&
               !unresolved_receipt.value()->submission);
    return 0;
}

int coordinated_poller_dispatches_while_input_routing_holds_the_coordinator() {
    FulfillmentFixture fixture;
    auto &runtime = *fixture.host.runtime_;
    auto &coordinator = *fixture.host.coordinator_;
    const auto session = runtime.open_session(fixture.host.environment_, {fixture.principal});
    MIRA_CHECK(session && session.value().command.outcome(3s));
    const GoalKey goal{fixture.owner, Id128::generate()};
    const auto now = now_ms();
    MIRA_CHECK(fixture.goals->create(goal, {GoalKind::Commitment,
                                            "Review the archive",
                                            EventId::generate(),
                                            now - 2h,
                                            now - 1min,
                                            {}}));

    std::promise<void> routing_entered;
    auto entered = routing_entered.get_future();
    std::promise<void> release_routing;
    auto released = release_routing.get_future();
    coordinator.set_route_resolver(
        [&](const auto &, const auto &) -> std::optional<RouteSuggestion> {
            routing_entered.set_value();
            if (released.wait_for(8s) != std::future_status::ready)
                return std::nullopt;
            return RouteSuggestion{};
        });
    auto routed = fixture.host.executor_.submit_auto([&] {
        return fixture.host.submit(
            fixture.host.envelope("parallel-input", "Independent request", fixture.principal));
    });
    const bool routing_held = entered.wait_for(2s) == std::future_status::ready;

    auto poller = start_coordinated_goal_dispatch(
        fixture.host.executor_, fixture.goals, fixture.owner, runtime, coordinator,
        session.value().id, fixture.events, [&](const auto &) { return fixture.principal; },
        {.interval = 10ms,
         .start_task = [&](std::string_view, const OperationContext &operation) -> Result<bool> {
             if (!fixture.complete(operation.task))
                 return test_launch_error("verified goal did not complete during input routing");
             return true;
         }});
    const bool progressed = routing_held && poller && fixture.wait_for([&] {
        return poller.value()->status().fulfilled == 1;
    });
    const bool input_still_routing = routed.wait_for(0s) != std::future_status::ready;
    release_routing.set_value();
    const auto input = routed.get();
    MIRA_CHECK(progressed && input_still_routing && input && input.value().task_id);
    MIRA_CHECK(poller.value()->close());
    const auto status = poller.value()->status();
    MIRA_CHECK(status.submitted == 1 && status.started == 1 && status.fulfilled == 1 &&
               status.failures == 0);
    const auto receipt = fixture.goals->read_dispatch(goal);
    MIRA_CHECK(receipt && receipt.value() && receipt.value()->submission &&
               receipt.value()->submission->session == session.value().id &&
               receipt.value()->submission->task != input.value().task_id);
    const auto fulfilled = fixture.goals->read(goal);
    MIRA_CHECK(fulfilled && fulfilled.value() && fulfilled.value()->state == GoalState::Fulfilled);
    return 0;
}

int coordinated_recurring_dispatch_recovers_the_original_admission() {
    std::atomic<bool> receipt_write_blocked{false};
    FulfillmentFixture fixture;
    auto &runtime = *fixture.host.runtime_;
    auto &coordinator = *fixture.host.coordinator_;
    const auto session = runtime.open_session(fixture.host.environment_, {fixture.principal});
    MIRA_CHECK(session && session.value().command.outcome(3s));
    const GoalKey plan{fixture.owner, Id128::generate()};
    const auto first_at = now_ms() - 1min;
    MIRA_CHECK(fixture.reopen_goals([&](const GoalStoreAccess &access) {
        if (access.resource == GoalStoreResource::RecurringPlan &&
            access.operation == GoalStoreOperation::RecordDispatchSubmission) {
            receipt_write_blocked = true;
            return false;
        }
        return true;
    }));
    MIRA_CHECK(fixture.goals->create_plan(
        plan, {"Review recurring report", EventId::generate(), first_at, 24h}));
    const GoalOccurrenceKey occurrence{plan, 1, first_at};
    std::atomic<bool> granted{true};
    std::size_t launches = 0;
    const auto start = [&](bool recurring) {
        return start_coordinated_goal_dispatch(
            fixture.host.executor_, fixture.goals, fixture.owner, runtime, coordinator,
            session.value().id, fixture.events,
            [&](const OperationContext &) -> Result<PrincipalContext> {
                auto principal = fixture.principal;
                if (!granted.load())
                    principal.grants.clear();
                return principal;
            },
            {.interval = 10ms,
             .dispatch_recurring = recurring,
             .start_task = [&](std::string_view, const OperationContext &) {
                 ++launches;
                 return true;
             }});
    };
    auto poller = start(false);
    MIRA_CHECK(poller && fixture.wait_for([&] { return poller.value()->status().scans >= 2; }));
    MIRA_CHECK(poller.value()->close());
    const auto not_prepared = [&] {
        const auto receipt = fixture.goals->read_occurrence_dispatch(occurrence);
        return receipt && !receipt.value();
    };
    MIRA_CHECK(not_prepared());

    auto takeover = runtime.request_human_takeover(session.value().id);
    MIRA_CHECK(takeover && takeover.value().outcome(3s));
    poller = start(true);
    MIRA_CHECK(poller);
    const auto saw = [&](ErrorCode code) {
        const auto status = poller.value()->status();
        return status.last_error && status.last_error->code == code;
    };
    MIRA_CHECK(fixture.wait_for([&] { return saw(ErrorCode::InvalidState); }) && not_prepared());
    granted = false;
    const auto resumed = runtime.release_human_takeover(session.value().id);
    MIRA_CHECK(resumed && resumed.value().outcome(3s));
    MIRA_CHECK(fixture.wait_for([&] { return saw(ErrorCode::PermissionDenied); }) &&
               not_prepared());
    granted = true;
    MIRA_CHECK(fixture.wait_for([&] { return receipt_write_blocked.load(); }));
    MIRA_CHECK(poller.value()->close() && poller.value()->status().submitted == 0);
    poller.value().reset();

    const auto prepared = fixture.goals->read_occurrence_dispatch(occurrence);
    MIRA_CHECK(prepared && prepared.value() && !prepared.value()->submission);
    const auto operation = prepared.value()->key.operation;
    const auto admitted =
        coordinator.lookup_task_admission(fixture.principal, operation, make_control_context());
    MIRA_CHECK(admitted && admitted.value() && admitted.value()->session == session.value().id);
    const auto task = runtime.task_snapshot(admitted.value()->task);
    MIRA_CHECK(task && task.value().admission_operation == operation);
    MIRA_CHECK(fixture.goals->read_plan(plan).value()->next_at == first_at);

    // Leave a second prepared occurrence without an admission. Both are scanned on reopen.
    MIRA_CHECK(fixture.reopen_goals());
    const GoalKey earlier{fixture.owner, Id128::generate()};
    const GoalOccurrenceKey unresolved{earlier, 1, first_at - 1min};
    MIRA_CHECK(fixture.goals->create_plan(
        earlier, {"Earlier recurring report", EventId::generate(), unresolved.scheduled_at, 24h}));
    const auto pending = fixture.goals->prepare_occurrence_dispatch(unresolved, now_ms());
    MIRA_CHECK(pending);
    takeover = runtime.request_human_takeover(session.value().id);
    MIRA_CHECK(takeover && takeover.value().outcome(3s));
    poller = start(true);
    MIRA_CHECK(poller && fixture.wait_for([&] {
        const auto status = poller.value()->status();
        return status.submitted == 1 && status.unresolved_reconciliations > 0;
    }));
    MIRA_CHECK(poller.value()->close());
    MIRA_CHECK(poller.value()->status().started == 0 && launches == 0);
    const auto confirmed = fixture.goals->read_occurrence_dispatch(occurrence);
    MIRA_CHECK(confirmed && confirmed.value() && confirmed.value()->key == prepared.value()->key &&
               confirmed.value()->submission &&
               confirmed.value()->submission->task == admitted.value()->task);
    MIRA_CHECK(fixture.goals->read_plan(plan).value()->next_at == first_at + 24h);
    const auto still_pending = fixture.goals->read_occurrence_dispatch(unresolved);
    MIRA_CHECK(still_pending && still_pending.value() == pending.value() &&
               fixture.goals->read_plan(earlier).value()->next_at == unresolved.scheduled_at);
    return 0;
}

} // namespace

int main() try {
    if (const int result = task_role_receives_immediate_and_scheduled_work(); result != 0)
        return result;
    if (const int result = coordinated_poller_starts_durable_submissions(); result != 0)
        return result;
    for (const auto code :
         {ErrorCode::Unavailable, ErrorCode::ExecutionUncertain, ErrorCode::Cancelled,
          ErrorCode::DeadlineExceeded, ErrorCode::PermissionDenied}) {
        if (const int result = recurring_start_rejection(code); result != 0)
            return result;
    }
    if (const int result = closing_during_registration_cancels_unstarted_task(); result != 0)
        return result;
    if (const int result = coordinated_poller_dispatches_and_fulfills_a_due_goal(); result != 0)
        return result;
    if (const int result =
            coordinated_poller_dispatches_while_input_routing_holds_the_coordinator();
        result != 0)
        return result;
    return coordinated_recurring_dispatch_recovers_the_original_admission();
} catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
} catch (...) {
    std::cerr << "unexpected coordinated goal dispatch test failure\n";
    return 1;
}
