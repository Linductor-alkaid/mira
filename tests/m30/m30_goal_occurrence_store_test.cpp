#include "m30_goal_store_fixture.hpp"
#include "support/test.hpp"

#include <atomic>
#include <exception>
#include <iostream>

namespace {
using namespace mira;
using namespace std::chrono_literals;
using mira::testing::GoalFixture;
using mira::testing::kDropContinuationColumns;
using mira::testing::kDropOccurrenceRecovery;

int recurring_dispatch_is_durable_and_advances_atomically() {
    GoalFixture fixture(4, 4);
    fixture.options.max_occurrences = 2;
    MIRA_CHECK(fixture.reopen());
    const GoalKey plan{fixture.owner, Id128::generate()};
    const auto now = fixture.now;
    const GoalOccurrenceKey legacy{plan, 1, now - 2h};
    const GoalOccurrenceKey due{plan, 1, now - 1h};
    const GoalOccurrenceKey next{plan, 1, now};
    MIRA_CHECK(fixture.store->create_plan(
        plan, {"Review releases hourly", EventId::generate(), legacy.scheduled_at, 1h}));
    MIRA_CHECK(fixture.store->record_occurrence(legacy, now));
    MIRA_CHECK(fixture.restore_legacy_occurrence_layout(
        std::string(kDropContinuationColumns) +
        " UPDATE store_meta SET value='1.4' WHERE key='schema_version';"));
    MIRA_CHECK(fixture.reopen());
    MIRA_CHECK(fixture.store->read_occurrence(legacy).value()->recorded_at == now);
    MIRA_CHECK(!fixture.store->read_occurrence_dispatch(legacy).value());
    MIRA_CHECK(!fixture.store->prepare_occurrence_dispatch(next, now));
    MIRA_CHECK(!fixture.store->prepare_occurrence_dispatch(due, due.scheduled_at - 1ms));

    auto concurrent = fixture.executor.submit_auto(
        [&] { return fixture.store->prepare_occurrence_dispatch_attempt(due, now); });
    const auto attempt = fixture.store->prepare_occurrence_dispatch_attempt(due, now);
    const auto parallel = concurrent.get();
    MIRA_CHECK(attempt && parallel && attempt.value().receipt == parallel.value().receipt &&
               attempt.value().newly_prepared != parallel.value().newly_prepared);
    const auto prepared = fixture.store->prepare_occurrence_dispatch(due, now);
    MIRA_CHECK(prepared && prepared.value() == attempt.value().receipt);
    MIRA_CHECK(!prepared.value().key.operation.is_nil() && !prepared.value().submission);
    MIRA_CHECK(fixture.store->read_plan(plan).value()->next_at == due.scheduled_at);
    const auto history = fixture.store->list_occurrence_history({plan});
    MIRA_CHECK(history && history.value().records.size() == 2 && !history.value().next);
    const auto &recorded = history.value().records.front();
    const auto &reserved = history.value().records.back();
    MIRA_CHECK(recorded.key == legacy && recorded.recorded && !recorded.dispatch &&
               reserved.key == due && !reserved.recorded && reserved.dispatch == prepared.value());
    MIRA_CHECK(!fixture.store->read_occurrence(due).value());
    MIRA_CHECK(!fixture.store->record_occurrence(due, now));
    auto foreign = due;
    foreign.plan.owner.user = UserId::generate();
    MIRA_CHECK(!fixture.store->read_occurrence_dispatch(foreign).value());
    MIRA_CHECK(fixture.update_database(
        "CREATE TRIGGER reject_dispatch_fixture BEFORE UPDATE OF dispatched_at"
        " ON recurring_occurrences BEGIN SELECT RAISE(ABORT, 'fixture write failure'); END;"));
    MIRA_CHECK(fixture.reopen());
    const auto replayed = fixture.store->prepare_occurrence_dispatch_attempt(due, now + 1s);
    MIRA_CHECK(replayed && replayed.value().receipt == prepared.value() &&
               !replayed.value().newly_prepared);
    const GoalDispatchSubmission submission{SessionId::generate(), TaskId::generate(), now + 1s};
    MIRA_CHECK(!fixture.store->record_occurrence_submission(prepared.value().key, submission));
    MIRA_CHECK(fixture.store->read_plan(plan).value()->next_at == due.scheduled_at);
    MIRA_CHECK(!fixture.store->read_occurrence_dispatch(due).value()->submission);
    MIRA_CHECK(fixture.update_database("DROP TRIGGER reject_dispatch_fixture;"));
    MIRA_CHECK(fixture.reopen());
    const auto saved =
        fixture.store->record_occurrence_submission(prepared.value().key, submission);
    MIRA_CHECK(saved && saved.value().submission == submission);
    MIRA_CHECK(fixture.reopen());
    MIRA_CHECK(fixture.store->read_occurrence(due).value()->recorded_at == submission.submitted_at);
    MIRA_CHECK(fixture.store->read_plan(plan).value()->next_at == next.scheduled_at);
    MIRA_CHECK(
        fixture.store->record_occurrence_submission(prepared.value().key, submission).value() ==
        saved.value());
    auto different = submission;
    different.task = TaskId::generate();
    const auto conflict =
        fixture.store->record_occurrence_submission(prepared.value().key, different);
    MIRA_CHECK(!conflict && conflict.error().code == ErrorCode::AlreadyExists);
    const auto full = fixture.store->prepare_occurrence_dispatch(next, now);
    MIRA_CHECK(!full && full.error().code == ErrorCode::ResourceExhausted);
    MIRA_CHECK(fixture.store->read_plan(plan).value()->next_at == next.scheduled_at);
    MIRA_CHECK(
        fixture.update_database(std::string(kDropOccurrenceRecovery) +
                                " UPDATE store_meta SET value='1.6' WHERE key='schema_version';"));
    MIRA_CHECK(fixture.reopen());
    const auto pending = fixture.store->pending_occurrence_recoveries(fixture.owner, 1);
    MIRA_CHECK(pending && pending.value().records == std::vector{saved.value()} &&
               !pending.value().next);
    const GoalOccurrenceDispatchReceipt rebound{
        {due, OperationId::generate()},
        saved.value().prepared_at,
        GoalDispatchSubmission{SessionId::generate(), TaskId::generate(), now + 2s}};
    const auto switched = fixture.store->update_occurrence_recovery(saved.value(), rebound);
    MIRA_CHECK(switched && switched.value());
    const auto stale = fixture.store->update_occurrence_recovery(saved.value());
    MIRA_CHECK(stale && !stale.value());
    MIRA_CHECK(fixture.store->read_occurrence_dispatch(due).value() == rebound);
    MIRA_CHECK(fixture.store->read_occurrence(due).value()->recorded_at == submission.submitted_at);
    MIRA_CHECK(fixture.store->read_plan(plan).value()->next_at == next.scheduled_at);
    const auto closed = fixture.store->update_occurrence_recovery(rebound);
    MIRA_CHECK(closed && closed.value() && fixture.reopen());
    MIRA_CHECK(
        fixture.store->pending_occurrence_recoveries(fixture.owner, 1).value().records.empty());
    MIRA_CHECK(fixture.update_database("ALTER TABLE recurring_plans DROP COLUMN original_at;"
                                       "DROP TABLE delegation_decisions; UPDATE store_meta SET "
                                       "value='1.10' WHERE key='schema_version';"));
    MIRA_CHECK(fixture.reopen());
    const auto migrated = fixture.store->pending_occurrence_recoveries(fixture.owner, 1);
    MIRA_CHECK(migrated && migrated.value().records == std::vector{rebound});
    MIRA_CHECK(fixture.store->update_occurrence_recovery(rebound).value());
    MIRA_CHECK(
        fixture.update_database(std::string(mira::testing::kDropOccurrenceContinuation) +
                                " UPDATE store_meta SET value='1.8' WHERE key='schema_version';"));
    MIRA_CHECK(fixture.reopen() && fixture.store->read_occurrence_dispatch(due).value() == rebound);
    const auto successor = OperationId::generate();
    const GoalDispatchSubmission next_task{SessionId::generate(), TaskId::generate(), now + 3s};
    MIRA_CHECK(!fixture.store->record_occurrence_continuation(rebound, successor, next_task, 0));
    const auto continued =
        fixture.store->record_occurrence_continuation(rebound, successor, next_task, 7);
    const GoalContinuationSource source{rebound.submission->session, rebound.submission->task, 7};
    MIRA_CHECK(continued && continued.value().continuation_source == source);
    MIRA_CHECK(!fixture.store->record_occurrence_continuation(rebound, successor, next_task, 7));
    MIRA_CHECK(fixture.update_database(
        "UPDATE recurring_occurrences SET recovery_closed=1 WHERE source_task IS NOT NULL;"
        " ALTER TABLE recurring_plans DROP COLUMN original_at;"
        " DROP TABLE delegation_decisions; UPDATE store_meta SET value='1.9' WHERE "
        "key='schema_version';"));
    MIRA_CHECK(fixture.reopen());
    const auto continued_history = fixture.store->list_occurrence_history({plan});
    MIRA_CHECK(continued_history && continued_history.value().records.size() == 2 &&
               continued_history.value().records.back().dispatch == continued.value() &&
               continued_history.value().records.back().recorded->recorded_at ==
                   submission.submitted_at);
    MIRA_CHECK(fixture.store->read_plan(plan).value()->next_at == next.scheduled_at);
    const auto reopened = fixture.store->pending_occurrence_recoveries(fixture.owner, 1);
    MIRA_CHECK(reopened && reopened.value().records == std::vector{continued.value()});
    const auto redelivered = fixture.store->redeliver_occurrence_continuation(
        continued.value(), OperationId::generate(),
        {SessionId::generate(), TaskId::generate(), now + 4s});
    MIRA_CHECK(redelivered && redelivered.value().continuation_source == source);
    MIRA_CHECK(fixture.store->update_occurrence_recovery(redelivered.value()).value());
    MIRA_CHECK(!fixture.store->redeliver_occurrence_continuation(
        redelivered.value(), OperationId::generate(),
        {SessionId::generate(), TaskId::generate(), now + 5s}));
    MIRA_CHECK(fixture.store->erase_plan(plan));
    MIRA_CHECK(fixture.reopen());
    MIRA_CHECK(!fixture.store->read_occurrence_dispatch(due).value());
    MIRA_CHECK(!fixture.store->record_occurrence_submission(prepared.value().key, submission));
    MIRA_CHECK(!fixture.store->prepare_occurrence_dispatch(next, now));
    return 0;
}

int recurring_dispatch_revalidates_access_and_preserves_history() {
    using Operation = GoalStoreOperation;
    GoalFixture fixture(4, 4);
    MIRA_CHECK(fixture.reopen());
    const GoalKey plan{fixture.owner, Id128::generate()};
    const auto now = fixture.now;
    const GoalOccurrenceKey due{plan, 1, now};
    const GoalOccurrenceKey replacement{plan, 2, now};
    MIRA_CHECK(fixture.store->create_plan(plan, {"Review notes", EventId::generate(), now, 1h}));
    std::atomic<Operation> permission{Operation::PrepareDispatch};
    MIRA_CHECK(fixture.reopen([&](const GoalStoreAccess &access) {
        return access.owner == plan.owner && access.resource == GoalStoreResource::RecurringPlan &&
               access.id == plan.id && access.operation == permission.load();
    }));
    const auto prepared = fixture.store->prepare_occurrence_dispatch(due, now);
    MIRA_CHECK(prepared);
    permission.store(Operation::ReadDispatch);
    MIRA_CHECK(!fixture.store->prepare_occurrence_dispatch(due, now));
    MIRA_CHECK(fixture.store->read_occurrence_dispatch(due).value() == prepared.value());
    permission.store(Operation::Replace);
    MIRA_CHECK(fixture.store->replace_plan(plan, 1,
                                           {"Review revised notes", EventId::generate(), now, 2h}));
    permission.store(Operation::PrepareDispatch);
    MIRA_CHECK(!fixture.store->prepare_occurrence_dispatch(due, now));
    const auto current = fixture.store->prepare_occurrence_dispatch(replacement, now);
    MIRA_CHECK(current && current.value().key.operation != prepared.value().key.operation);
    const GoalDispatchSubmission submitted{SessionId::generate(), TaskId::generate(), now + 1s};
    MIRA_CHECK(!fixture.store->record_occurrence_submission(prepared.value().key, submitted));
    permission.store(Operation::RecordDispatchSubmission);
    MIRA_CHECK(fixture.store->record_occurrence_submission(prepared.value().key, submitted));
    permission.store(Operation::Read);
    MIRA_CHECK(fixture.store->read_plan(plan).value()->next_at == now);
    permission.store(Operation::Cancel);
    MIRA_CHECK(fixture.store->cancel_plan(plan, 2, {EventId::generate(), now}));
    permission.store(Operation::PrepareDispatch);
    MIRA_CHECK(!fixture.store->prepare_occurrence_dispatch(replacement, now));
    permission.store(Operation::RecordDispatchSubmission);
    MIRA_CHECK(fixture.store->record_occurrence_submission(current.value().key, submitted));
    permission.store(Operation::Read);
    const auto history_denied = fixture.store->list_occurrence_history({plan});
    MIRA_CHECK(!history_denied && history_denied.error().code == ErrorCode::PermissionDenied);
    MIRA_CHECK(fixture.store->read_plan(plan).value()->state == RecurringPlanState::Cancelled);
    MIRA_CHECK(!fixture.store->read_plan(plan).value()->next_at);
    permission.store(Operation::ReadOccurrenceHistory);
    const auto first = fixture.store->list_occurrence_history({plan, 1});
    MIRA_CHECK(first && first.value().records.size() == 1 && first.value().next == due &&
               first.value().records.front().key == due);
    const auto last = fixture.store->list_occurrence_history({plan, 1, first.value().next});
    MIRA_CHECK(last && last.value().records.size() == 1 && !last.value().next &&
               last.value().records.front().key == replacement);
    const GoalKey other{fixture.owner, Id128::generate()};
    MIRA_CHECK(!fixture.store->list_occurrence_history({other, 1, first.value().next}));

    MIRA_CHECK(fixture.store->close());
    return 0;
}
int recovery_pages_include_each_due_slot_of_the_active_revision() {
    GoalFixture fixture(4, 4);
    MIRA_CHECK(fixture.reopen());
    const GoalKey plan{fixture.owner, Id128::generate()};
    const auto now = fixture.now;
    const auto first_at = now - 2h;
    MIRA_CHECK(fixture.store->create_plan(plan, {"Archive", EventId::generate(), first_at, 1h}));
    const GoalOccurrenceKey first{plan, 1, first_at};
    const GoalOccurrenceKey second{plan, 1, first_at + 1h};
    const auto first_dispatch = fixture.store->prepare_occurrence_dispatch(first, now);
    MIRA_CHECK(first_dispatch);
    MIRA_CHECK(fixture.store->record_occurrence_submission(
        first_dispatch.value().key, {SessionId::generate(), TaskId::generate(), now}));
    const auto second_dispatch = fixture.store->prepare_occurrence_dispatch(second, now);
    MIRA_CHECK(second_dispatch);
    const auto opened = fixture.store->pending_occurrence_recoveries(fixture.owner, 1);
    MIRA_CHECK(opened && opened.value().records.size() == 1 && !opened.value().next);
    const auto second_saved = fixture.store->record_occurrence_submission(
        second_dispatch.value().key, {SessionId::generate(), TaskId::generate(), now});
    MIRA_CHECK(second_saved);
    const auto page = fixture.store->pending_occurrence_recoveries(fixture.owner, 1);
    MIRA_CHECK(page && page.value().records.size() == 1 && page.value().next == first);
    const auto next =
        fixture.store->pending_occurrence_recoveries(fixture.owner, 1, page.value().next);
    MIRA_CHECK(next && next.value().records == std::vector{second_saved.value()} &&
               !next.value().next);
    const GoalOwner other{fixture.owner.tenant, UserId::generate()};
    MIRA_CHECK(fixture.store->pending_occurrence_recoveries(other, 1).value().records.empty());
    MIRA_CHECK(fixture.store->replace_plan(plan, 1, {"New archive", EventId::generate(), now, 2h}));
    MIRA_CHECK(
        fixture.store->pending_occurrence_recoveries(fixture.owner, 1).value().records.empty());
    const auto obsolete = fixture.store->update_occurrence_recovery(second_saved.value());
    MIRA_CHECK(obsolete && !obsolete.value());
    return 0;
}
int owner_discovery_includes_authorized_recurring_recovery() {
    using Operation = GoalStoreOperation;
    GoalFixture fixture(4, 4);
    MIRA_CHECK(fixture.reopen());
    const auto owner = [&](std::uint8_t discriminator) {
        Id128::Bytes bytes{};
        bytes.back() = discriminator;
        return GoalOwner{fixture.owner.tenant, UserId{Id128{bytes}}};
    };
    const GoalKey first{owner(1), Id128::generate()};
    const GoalKey prepared_only{owner(2), Id128::generate()};
    const GoalKey second{owner(3), Id128::generate()};
    const GoalKey closed{owner(4), Id128::generate()};
    const GoalKey replaced{owner(5), Id128::generate()};
    const GoalKey cancelled{owner(6), Id128::generate()};
    const GoalKey denied{owner(7), Id128::generate()};
    const GoalKey future{owner(8), Id128::generate()};
    const GoalKey waiting{owner(9), Id128::generate()};
    const auto now = fixture.now;
    for (const auto &key : {first, prepared_only, second, closed, replaced, cancelled, denied}) {
        MIRA_CHECK(fixture.store->create_plan(key, {"Archive", EventId::generate(), now - 1h, 1h}));
        const auto dispatch = fixture.store->prepare_occurrence_dispatch({key, 1, now - 1h}, now);
        MIRA_CHECK(dispatch);
        if (key == prepared_only)
            continue;
        const auto receipt = fixture.store->record_occurrence_submission(
            dispatch.value().key, {SessionId::generate(), TaskId::generate(), now});
        MIRA_CHECK(receipt);
        if (key == closed) {
            const auto updated = fixture.store->update_occurrence_recovery(receipt.value());
            MIRA_CHECK(updated && updated.value());
        }
    }
    const auto another = fixture.store->prepare_occurrence_dispatch({first, 1, now}, now);
    MIRA_CHECK(another &&
               fixture.store->record_occurrence_submission(
                   another.value().key, {SessionId::generate(), TaskId::generate(), now}));
    MIRA_CHECK(
        fixture.store->replace_plan(replaced, 1, {"Archive more", EventId::generate(), now, 2h}));
    MIRA_CHECK(fixture.store->cancel_plan(cancelled, 1, {EventId::generate(), now}));
    MIRA_CHECK(fixture.store->create(
        future, {GoalKind::Commitment, "Future review", EventId::generate(), now, now + 1h, {}}));
    MIRA_CHECK(fixture.store->create(
        waiting, {GoalKind::Commitment, "Sent review", EventId::generate(), now, now, {}}));
    const auto dispatch = fixture.store->prepare_dispatch(waiting, 1, now);
    MIRA_CHECK(dispatch &&
               fixture.store->record_dispatch_submission(
                   dispatch.value().key, {SessionId::generate(), TaskId::generate(), now}));
    std::atomic<unsigned> other_permission_checks{0};
    MIRA_CHECK(fixture.reopen([&](const GoalStoreAccess &access) {
        if (access.id)
            return false;
        if (access.operation == Operation::ReadOccurrenceRecovery)
            return access.resource == GoalStoreResource::RecurringPlan &&
                   access.owner != denied.owner;
        ++other_permission_checks;
        return access.owner != second.owner;
    }));

    const auto all = fixture.store->dispatch_owners({now});
    MIRA_CHECK(all &&
               all.value().owners ==
                   (std::vector{first.owner, prepared_only.owner, second.owner, closed.owner,
                                replaced.owner, denied.owner, future.owner, waiting.owner}) &&
               !all.value().next && other_permission_checks > 0);
    other_permission_checks = 0;
    GoalDispatchOwnerQuery query{.as_of = now, .limit = 1, .recover_recurring_only = true};
    const auto first_page = fixture.store->dispatch_owners(query);
    MIRA_CHECK(first_page && first_page.value().owners == std::vector{first.owner} &&
               first_page.value().next == first.owner);
    query.after = first_page.value().next;
    const auto last_page = fixture.store->dispatch_owners(query);
    MIRA_CHECK(last_page && last_page.value().owners == std::vector{second.owner} &&
               !last_page.value().next && other_permission_checks == 0);
    const auto pending = fixture.store->pending_occurrence_recoveries(first.owner, 2);
    MIRA_CHECK(pending && pending.value().records.size() == 2 && !pending.value().next);
    return 0;
}

} // namespace

int main() try {
    if (const int result = recurring_dispatch_is_durable_and_advances_atomically(); result != 0)
        return result;
    if (const int result = recurring_dispatch_revalidates_access_and_preserves_history();
        result != 0)
        return result;
    if (const int result = recovery_pages_include_each_due_slot_of_the_active_revision();
        result != 0)
        return result;
    return owner_discovery_includes_authorized_recurring_recovery();
} catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
} catch (...) {
    std::cerr << "unexpected occurrence store test failure\n";
    return 1;
}
