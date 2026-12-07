#include "m30_goal_dispatch_support.hpp"

#include <mira/goal_dispatch_poller.hpp>

#include <atomic>

namespace {
using namespace mira;
using namespace std::chrono_literals;
using mira::testing::FulfillmentFixture;
using mira::testing::now_ms;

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
    MIRA_CHECK(task && task.value().session_id == session.value().id &&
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
            {.interval = 10ms, .dispatch_recurring = recurring});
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

int main() {
    if (const int result = coordinated_poller_dispatches_and_fulfills_a_due_goal(); result != 0)
        return result;
    return coordinated_recurring_dispatch_recovers_the_original_admission();
}
