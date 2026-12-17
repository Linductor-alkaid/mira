#include "m30/m30_goal_store_fixture.hpp"
#include "support/conversation_loop_support.hpp"
#include "support/test.hpp"

#include <mira/goal_commitment_recording.hpp>

#include <atomic>
#include <exception>
#include <fstream>
#include <future>
#include <iostream>

namespace {
using namespace mira;
using namespace mira::testing;
using namespace std::chrono_literals;

constexpr std::string_view kOneShot = "I will send the report tomorrow";
constexpr std::string_view kRecurring = "I will check the report every twelve hours";
constexpr std::string_view kOrdinary = "The report is ready.";

class CursorWriteFailure final : public IEventStore {
  public:
    explicit CursorWriteFailure(IEventStore &source) : source_(source) {}

    Result<AppendReceipt> append(const AppendRequest &request) override {
        if (request.payload.type == "mira.goal.commitment-source-cursor.v1") {
            Error error;
            error.code = ErrorCode::Unavailable;
            error.retryable = true;
            return error;
        }
        return source_.append(request);
    }
    Result<std::vector<AppendReceipt>>
    append_batch(std::span<const AppendRequest> requests) override {
        return source_.append_batch(requests);
    }
    Result<EventPage> read(const EventQuery &query) const override { return source_.read(query); }
    Result<EventSlicePage> read_slice(const EventSliceQuery &query) const override {
        return source_.read_slice(query);
    }
    Result<StoreRecoveryReport> recover(const RecoveryOptions &options) override {
        return source_.recover(options);
    }
    Result<void> flush(Durability durability) override { return source_.flush(durability); }

  private:
    IEventStore &source_;
};

bool settle(ConversationFixture &conversation, const std::shared_ptr<FileEventStore> &events,
            TaskId task, std::string text) {
    conversation.spec_.task_id = task;
    conversation.use_provider({text_response(text)});
    auto operation = conversation_context();
    operation.session = conversation.spec_.session_id;
    operation.task = task;
    operation.task_epoch = conversation.spec_.task_epoch;
    auto loop = conversation.make_loop(ConversationLoopConfig{}, false);
    loop.set_event_store(events, conversation.runtime_, operation.session);
    const auto result = loop.run(conversation.spec_, operation);
    return result && result.value().outcome == ConversationOutcome::Answered;
}

int versioned_decisions() {
    GoalFixture db(8, 8);
    MIRA_CHECK(db.reopen());
    MIRA_CHECK(db.update_database("DROP TABLE delegation_decisions; UPDATE store_meta SET "
                                  "value='1.11' WHERE key='schema_version';"));
    MIRA_CHECK(db.reopen());
    auto events = std::make_shared<FileEventStore>(db.root / "events");
    ConversationFixture conversation;
    const auto agent = Id128::generate();
    const GoalCommitmentBinding binding{conversation.runtime_, db.owner};
    const auto snapshot = [&] { return delegation_snapshot(*db.store, agent, db.owner).value(); };
    const auto original = snapshot();
    MIRA_CHECK(original.revision == 0 && original.pending == 0 && original.active_plans == 0);
    auto operation = conversation_context();
    GoalCommitmentSource source;
    const auto answer = [&]() {
        conversation.spec_.task_id = TaskId::generate();
        conversation.use_provider({text_response(std::string(kOneShot))});
        operation = conversation_context();
        operation.session = conversation.spec_.session_id;
        operation.task = conversation.spec_.task_id;
        operation.task_epoch = conversation.spec_.task_epoch;
        auto loop = conversation.make_loop(ConversationLoopConfig{}, false);
        loop.set_event_store(events, conversation.runtime_, operation.session);
        const auto result = loop.run(conversation.spec_, operation);
        if (!result || !result.value().settlement_receipt)
            return false;
        const auto &receipt = *result.value().settlement_receipt;
        source = {receipt.session_sequence, receipt.event_id};
        return true;
    };
    bool allowed = true;
    FollowUpDecision decision{original, DelegationChoice::Accept, std::string(kOneShot), 24h};
    const auto decide = [&] {
        return settle_follow_up_decision(*db.store, *events, binding, source, decision, operation,
                                         [&](const auto &, const auto &) { return allowed; });
    };
    MIRA_CHECK(answer());
    decision.quote = "not in answer";
    MIRA_CHECK(!decide());
    decision.quote = kOneShot;
    allowed = false;
    MIRA_CHECK(!decide());
    allowed = true;
    MIRA_CHECK(db.reopen([](const auto &access) {
        return access.operation != GoalStoreOperation::SettleDelegation;
    }));
    MIRA_CHECK(!decide() && snapshot() == original);
    MIRA_CHECK(db.update_database("CREATE TRIGGER fail BEFORE INSERT ON delegation_decisions BEGIN "
                                  "SELECT RAISE(ABORT,'fixture'); END;"));
    MIRA_CHECK(db.reopen() && !decide() && snapshot() == original);
    MIRA_CHECK(db.update_database("DROP TRIGGER fail;") && db.reopen());
    const auto accepted = decide();
    MIRA_CHECK(accepted && accepted.value().outcome.obligation && !accepted.value().replay);
    const auto key = GoalKey{db.owner, *accepted.value().outcome.obligation};
    MIRA_CHECK(db.store->read(key).value()->definition->source_event == accepted.value().answer);
    MIRA_CHECK(db.reopen() && snapshot().revision == 1 && snapshot().pending == 1);
    const auto committed = [&] {
        return read_delegation_outcome(*db.store, agent, db.owner, operation.operation);
    };
    MIRA_CHECK(committed().value() == accepted.value().outcome);
    MIRA_CHECK(!read_delegation_outcome(*db.store, agent, {db.owner.tenant, UserId::generate()},
                                        operation.operation)
                    .value());
    MIRA_CHECK(!read_delegation_outcome(*db.store, Id128::generate(), db.owner, operation.operation)
                    .value());
    MIRA_CHECK(db.reopen([](const auto &access) {
        return access.operation != GoalStoreOperation::ReadDelegationState;
    }));
    MIRA_CHECK(!committed() && db.reopen());
    const auto replay = decide();
    MIRA_CHECK(replay && replay.value().replay &&
               replay.value().outcome.obligation == accepted.value().outcome.obligation);
    decision.delay = 1h;
    MIRA_CHECK(!decide());
    MIRA_CHECK(!delegation_snapshot(*db.store, Id128::generate(), db.owner));
    const auto peer = delegation_snapshot(*db.store, agent, {db.owner.tenant, UserId::generate()});
    MIRA_CHECK(peer && peer.value().revision == 1 && peer.value().pending == 0);
    MIRA_CHECK(answer());
    const auto stale = decide();
    MIRA_CHECK(!stale && stale.error().code == ErrorCode::StaleObservation);
    decision.based_on = snapshot();
    auto replacement = *db.store->read(key).value()->definition;
    replacement.source_event = EventId::generate();
    *replacement.due_at += 1h;
    MIRA_CHECK(db.store->correct(key, 1, replacement));
    MIRA_CHECK(snapshot().pending == decision.based_on.pending);
    const auto corrected = decide();
    MIRA_CHECK(!corrected && corrected.error().code == ErrorCode::StaleObservation);
    decision.based_on = snapshot();
    MIRA_CHECK(db.store->erase(key));
    const auto changed = decide();
    MIRA_CHECK(!changed && changed.error().code == ErrorCode::StaleObservation);
    for (const auto choice : {DelegationChoice::Decline, DelegationChoice::Counter}) {
        decision = {snapshot(), choice, std::string(kOneShot)};
        const auto declined = decide();
        MIRA_CHECK(declined && !declined.value().outcome.obligation && snapshot().pending == 0);
        MIRA_CHECK(committed().value() == declined.value().outcome);
        MIRA_CHECK(answer());
    }
    decision = {snapshot(), DelegationChoice::Accept, std::string(kOneShot), 1h, 12h};
    const auto recurring = decide();
    MIRA_CHECK(recurring && recurring.value().outcome.obligation && db.reopen());
    MIRA_CHECK(recurring.value().outcome.recurring &&
               committed().value() == recurring.value().outcome);
    MIRA_CHECK(snapshot().active_plans == 1 && snapshot().revision == 4 && snapshot().pending == 0);
    MIRA_CHECK(db.update_database("UPDATE goal_commitment_receipts SET plan=0 WHERE plan=1;") &&
               db.reopen());
    const auto damaged = committed();
    MIRA_CHECK(!damaged && damaged.error().code == ErrorCode::DataLoss);
    MIRA_CHECK(db.update_database("UPDATE goal_commitment_receipts SET plan=1 WHERE answer='" +
                                  recurring.value().answer.to_string() + "';") &&
               db.reopen());
    decision.based_on = snapshot();
    MIRA_CHECK(db.reopen() && snapshot() == decision.based_on && answer());
    const GoalKey plan{db.owner, *recurring.value().outcome.obligation};
    const auto next = *db.store->read_plan(plan).value()->next_at;
    MIRA_CHECK(db.store->record_occurrence({plan, 1, next}, next));
    MIRA_CHECK(snapshot().active_plans == 1 && snapshot().revision == 4);
    const auto advanced = decide();
    MIRA_CHECK(!advanced && advanced.error().code == ErrorCode::StaleObservation);
    return 0;
}

int consumes_commits_and_reopens_pages() {
    GoalFixture destination(8, 8);
    MIRA_CHECK(destination.reopen());
    MIRA_CHECK(destination.update_database(
        std::string(kDropOccurrenceContinuation) +
        " DROP TABLE goal_commitment_receipts;"
        " UPDATE store_meta SET value='1.7' WHERE key='schema_version';"));
    MIRA_CHECK(destination.reopen());
    auto events = std::make_shared<FileEventStore>(destination.root / "events");
    ConversationFixture conversation;
    const auto session = conversation.spec_.session_id;
    const auto ordinary = TaskId::generate();
    const auto truncated = TaskId::generate();
    const auto commitment = TaskId::generate();
    MIRA_CHECK(settle(conversation, events, ordinary, std::string(kOrdinary)));
    MIRA_CHECK(settle(conversation, events, truncated, std::string(4200, 'x')));
    MIRA_CHECK(settle(conversation, events, commitment,
                      std::string(kOneShot) + ". " + std::string(kRecurring) + '.'));
    const GoalCommitmentBinding binding{conversation.runtime_, destination.owner};
    bool allow_session = false;
    bool allow_commitment = false;
    const GoalCommitmentAuthorizer authorize = [&](const auto &target, const auto &operation) {
        if (target.owner != binding.owner || target.runtime != binding.runtime ||
            operation.session != session)
            return false;
        if (operation.task.is_nil())
            return allow_session && operation.task_epoch == 0;
        return operation.task_epoch == conversation.spec_.task_epoch &&
               (operation.task == ordinary || operation.task == truncated ||
                (operation.task == commitment && allow_commitment));
    };
    std::vector<TaskId> calls;
    EventId classified_answer;
    const GoalCommitmentClassifier classify =
        [&](const auto &answer, const auto &operation) -> Result<GoalCommitmentClassification> {
        calls.push_back(operation.task);
        if (answer.text == kOrdinary)
            return GoalCommitmentClassification{};
        if (operation.task != commitment || answer.text.find(kOneShot) == std::string_view::npos ||
            answer.text.find(kRecurring) == std::string_view::npos ||
            answer.answer_event.is_nil() || answer.source.settlement_sequence == 0 ||
            answer.source.settlement_event.is_nil()) {
            Error error;
            error.code = ErrorCode::InvalidArgument;
            return error;
        }
        classified_answer = answer.answer_event;
        GoalCommitmentClassification result;
        result.goals.push_back({{std::string(kOneShot), answer.recorded_at + 24h, {}}});
        result.recurring =
            GoalRecurringPlanCandidate{std::string(kRecurring), answer.recorded_at + 12h, 12h};
        return result;
    };
    const auto advance = [&](IEventStore &store, std::size_t limit) {
        auto operation = conversation_context();
        operation.session = session;
        operation.task = {};
        operation.deadline = std::chrono::steady_clock::now() + 3s;
        return destination.executor
            .submit_auto([&] {
                return advance_conversation_commitments(*destination.store, store, binding,
                                                        operation, authorize, classify, limit);
            })
            .get();
    };
    const auto session_denied = advance(*events, 1);
    MIRA_CHECK(!session_denied && session_denied.error().code == ErrorCode::PermissionDenied);
    MIRA_CHECK(calls.empty());
    allow_session = true;
    {
        CursorWriteFailure failing(*events);
        const auto unconfirmed = advance(failing, 1);
        MIRA_CHECK(!unconfirmed && unconfirmed.error().code == ErrorCode::Unavailable);
    }
    const auto first = advance(*events, 1);
    const auto second = advance(*events, 1);
    MIRA_CHECK(first && first.value().more_pending && first.value().goals.empty());
    MIRA_CHECK(second && second.value().more_pending && second.value().goals.empty() &&
               second.value().committed_through > first.value().committed_through);
    MIRA_CHECK(calls == std::vector{ordinary});
    const auto task_denied = advance(*events, 1);
    MIRA_CHECK(!task_denied && task_denied.error().code == ErrorCode::PermissionDenied);
    MIRA_CHECK(calls == std::vector{ordinary});

    allow_commitment = true;
    MIRA_CHECK(destination.update_database(
        "CREATE TRIGGER block_commitment_receipt BEFORE INSERT ON goal_commitment_receipts"
        " WHEN NEW.plan=1 BEGIN SELECT RAISE(ABORT, 'fixture rejects receipt'); END;"));
    MIRA_CHECK(destination.reopen());
    const auto rolled_back = advance(*events, 1);
    MIRA_CHECK(!rolled_back && rolled_back.error().code == ErrorCode::Internal);
    const auto missing = destination.store->list({destination.owner, {}, 8, {}});
    const auto missing_plans =
        destination.store->due_plans({destination.owner, destination.now + 24h, 8, {}});
    MIRA_CHECK(missing && missing.value().records.empty() && missing_plans &&
               missing_plans.value().records.empty());
    MIRA_CHECK(destination.update_database("DROP TRIGGER block_commitment_receipt;"));
    MIRA_CHECK(destination.reopen());
    {
        CursorWriteFailure failing(*events);
        const auto unconfirmed = advance(failing, 1);
        MIRA_CHECK(!unconfirmed && unconfirmed.error().code == ErrorCode::Unavailable);
    }
    MIRA_CHECK(destination.reopen());
    events.reset();
    events = std::make_shared<FileEventStore>(destination.root / "events");
    const auto calls_before_replay = calls;
    MIRA_CHECK((calls_before_replay == std::vector{ordinary, commitment, commitment}));
    allow_commitment = false;
    const auto retry_denied = advance(*events, 1);
    MIRA_CHECK(!retry_denied && retry_denied.error().code == ErrorCode::PermissionDenied);
    MIRA_CHECK(calls == calls_before_replay);
    allow_commitment = true;
    const auto replay = advance(*events, 1);
    MIRA_CHECK(calls == calls_before_replay);
    MIRA_CHECK(replay && !replay.value().more_pending && replay.value().goals.size() == 1 &&
               replay.value().recurring.size() == 1);
    const auto &goal = replay.value().goals.front();
    const auto &plan = replay.value().recurring.front();
    MIRA_CHECK(goal.idempotent_replay && plan.idempotent_replay && goal.record.definition &&
               plan.record.definition &&
               goal.record.definition->source_event == classified_answer &&
               plan.record.definition->source_event == classified_answer);
    MIRA_CHECK(goal.record.definition->title == kOneShot &&
               plan.record.definition->title == kRecurring);

    MIRA_CHECK(destination.store->erase(goal.record.key));
    MIRA_CHECK(destination.store->erase_plan(plan.record.key));
    MIRA_CHECK(destination.reopen());
    events.reset();
    events = std::make_shared<FileEventStore>(destination.root / "events");
    const auto settled = advance(*events, 8);
    MIRA_CHECK(settled && settled.value().committed_through == replay.value().committed_through &&
               settled.value().goals.empty() && settled.value().recurring.empty());
    MIRA_CHECK((calls == std::vector{ordinary, commitment, commitment}));
    return 0;
}

int poller_records_on_executor_and_drains() {
    GoalFixture destination(4, 4);
    MIRA_CHECK(destination.reopen());
    auto events = std::make_shared<FileEventStore>(destination.root / "events");
    ConversationFixture conversation;
    const GoalCommitmentBinding binding{conversation.runtime_, destination.owner};
    MIRA_CHECK(settle(conversation, events, conversation.spec_.task_id, std::string(kOneShot)));
    std::promise<GoalKey> recorded;
    auto received = recorded.get_future();
    auto poller = GoalCommitmentPoller::start(
        destination.executor, *destination.store, *events, conversation.spec_.session_id, binding,
        [](const auto &, const auto &) { return true; },
        [](const auto &answer, const auto &) -> Result<GoalCommitmentClassification> {
            GoalCommitmentClassification result;
            result.goals.push_back({{std::string(answer.text), answer.recorded_at + 24h, {}}});
            return result;
        },
        [&](const auto &page) {
            if (page && !page.value().goals.empty())
                recorded.set_value(page.value().goals.front().record.key);
        },
        {5ms, 2s, 1});
    MIRA_CHECK(poller);
    MIRA_CHECK(received.wait_for(4s) == std::future_status::ready);
    MIRA_CHECK(received.get().owner == binding.owner);
    MIRA_CHECK(poller.value()->close());
    const auto status = poller.value()->status();
    MIRA_CHECK(!status.running && status.scans > 0 && status.executor_failures == 0);
    MIRA_CHECK(status.failures == 0 ||
               (status.last_error && status.last_error->code == ErrorCode::Cancelled));
    MIRA_CHECK(destination.store->close());
    return 0;
}
constexpr Id128 probe_id(std::uint8_t value) { return Id128{Id128::Bytes{value}}; }
constexpr EventSourceSession kFirstSource{RuntimeId{probe_id(1)}, SessionId{probe_id(3)}};
constexpr EventSourceSession kSecondSource{RuntimeId{probe_id(2)}, SessionId{probe_id(4)}};
constexpr GoalOwner kProbeOwner{TenantId{probe_id(5)}, UserId{probe_id(6)}};

Result<GoalCommitmentPage> advance_probe(kairo::Executor &executor, SqliteGoalStore &goals,
                                         IEventStore &events,
                                         const GoalCommitmentClassifier &classify) {
    auto operation = conversation_context();
    operation.session = kFirstSource.session;
    operation.task = {};
    operation.deadline = std::chrono::steady_clock::now() + 3s;
    return executor
        .submit_auto([&] {
            return advance_conversation_commitments(
                goals, events, {kFirstSource.runtime, kProbeOwner}, operation,
                [](const auto &, const auto &) { return true; }, classify, 1);
        })
        .get();
}

Result<std::unique_ptr<SqliteGoalStore>> open_probe_store(kairo::Executor &executor,
                                                          const std::filesystem::path &root) {
    SqliteGoalStoreOptions storage;
    storage.path = root / "goals.db";
    return SqliteGoalStore::open(executor, storage);
}

int write_before_cursor(kairo::Executor &executor, SqliteGoalStore &store, IEventStore &events) {
    CursorWriteFailure failing(events);
    const auto unconfirmed = advance_probe(
        executor, store, failing,
        [](const auto &answer, const auto &) -> Result<GoalCommitmentClassification> {
            GoalCommitmentClassification result;
            result.goals.push_back({{std::string(kOneShot), answer.recorded_at + 24h, {}}});
            result.recurring =
                GoalRecurringPlanCandidate{std::string(kRecurring), answer.recorded_at + 12h, 12h};
            return result;
        });
    MIRA_CHECK(!unconfirmed && unconfirmed.error().code == ErrorCode::Unavailable);
    return 0;
}

int verify_before_cursor(const std::filesystem::path &root, bool reopened) {
    FileEventStore events(root / "events");
    ConversationFixture host;
    auto store = open_probe_store(host.executor_, root);
    MIRA_CHECK(store);
    auto &goals = *store.value();
    const auto saved = goals.list({kProbeOwner, {}, 4, {}});
    MIRA_CHECK(saved && saved.value().records.size() == 1);
    const auto &goal = saved.value().records.front();
    const auto plans = goals.due_plans(
        {kProbeOwner,
         std::chrono::time_point_cast<std::chrono::milliseconds>(std::chrono::system_clock::now()) +
             24h,
         4,
         {}});
    MIRA_CHECK(plans);
    if (!reopened) {
        MIRA_CHECK(goal.definition && goal.definition->title == kOneShot);
        MIRA_CHECK(plans.value().records.size() == 1);
        const auto &plan = plans.value().records.front();
        MIRA_CHECK(plan.definition && plan.definition->title == kRecurring &&
                   plan.definition->source_event == goal.definition->source_event);
        MIRA_CHECK(goals.erase(goal.key));
        MIRA_CHECK(goals.erase_plan(plan.key));
    } else {
        MIRA_CHECK(goal.state == GoalState::Erased && !goal.definition &&
                   plans.value().records.empty());
    }
    std::vector<std::string> classified;
    const GoalCommitmentClassifier classify =
        [&](const auto &answer, const auto &) -> Result<GoalCommitmentClassification> {
        classified.emplace_back(answer.text);
        return GoalCommitmentClassification{};
    };
    const auto first = advance_probe(host.executor_, goals, events, classify);
    MIRA_CHECK(first && first.value().more_pending == !reopened && first.value().goals.empty() &&
               first.value().recurring.empty() && classified.empty());
    const auto tail = advance_probe(host.executor_, goals, events, classify);
    MIRA_CHECK(tail && !tail.value().more_pending && tail.value().goals.empty() &&
               tail.value().recurring.empty());
    MIRA_CHECK(reopened ? classified.empty() : classified == std::vector{std::string(kOrdinary)});
    return 0;
}

int write_discovery_probe(const std::filesystem::path &root, std::string_view stage) {
    std::filesystem::create_directories(root);
    auto events = std::make_shared<FileEventStore>(root / "events");
    ConversationFixture conversation;
    conversation.runtime_ = kFirstSource.runtime;
    conversation.spec_.session_id = kFirstSource.session;
    const auto first = stage == "before-cursor"
                           ? std::string(kOneShot) + ". " + std::string(kRecurring)
                           : std::string(kOneShot);
    MIRA_CHECK(settle(conversation, events, TaskId::generate(), first));
    MIRA_CHECK(settle(conversation, events, TaskId::generate(), std::string(kOrdinary)));
    conversation.runtime_ = kSecondSource.runtime;
    conversation.spec_.session_id = kSecondSource.session;
    MIRA_CHECK(settle(conversation, events, TaskId::generate(), std::string(kOneShot)));
    MIRA_CHECK(events->flush(Durability::ProcessCrash));
    std::unique_ptr<SqliteGoalStore> goals;
    if (stage == "before-cursor") {
        auto opened = open_probe_store(conversation.executor_, root);
        MIRA_CHECK(opened);
        goals = std::move(opened).value();
        if (const auto result = write_before_cursor(conversation.executor_, *goals, *events);
            result != 0)
            return result;
    }
    std::ofstream ready(root / "kill-ready", std::ios::binary);
    ready << stage << '\n';
    ready.close();
    MIRA_CHECK(ready);
    (void)std::cin.get();
    return 1;
}

int verify_discovery_probe(const std::filesystem::path &root, bool reopened) {
    FileEventStore events(root / "events");
    EventSourceQuery query{"ConversationSettled", {}, {}, 1};
    const auto first = events.read_sources(query);
    MIRA_CHECK(first && first.value().has_more &&
               first.value().sources == std::vector{kFirstSource});
    query.after = first.value().sources.back();
    const auto next = events.read_sources(query);
    MIRA_CHECK(next && !next.value().has_more &&
               next.value().sources == std::vector{kSecondSource});
    query.after.reset();
    query.runtime = kFirstSource.runtime;
    const auto filtered = events.read_sources(query);
    MIRA_CHECK(filtered && !filtered.value().has_more &&
               filtered.value().sources == std::vector{kFirstSource});

    ConversationFixture host;
    SqliteGoalStoreOptions storage;
    storage.path = root / "goals.db";
    auto opened = SqliteGoalStore::open(host.executor_, storage);
    MIRA_CHECK(opened);
    auto goals = std::move(opened).value();
    std::atomic<bool> allow_first{reopened};
    std::atomic<bool> classified_while_denied{false};
    std::size_t calls = 0;
    std::size_t first_writes = 0;
    std::size_t second_writes = 0;
    std::size_t empty_pages = 0;
    std::promise<void> first_denied;
    std::promise<void> second_saved;
    std::promise<void> complete;
    auto denial = first_denied.get_future();
    auto second = second_saved.get_future();
    auto done = complete.get_future();
    bool saw_denial = false;
    bool done_signalled = false;
    // Only the timer callback mutates the counters and latches. Read the
    // counters on the host thread after the poller has been drained.
    const auto authorize = [&](const auto &binding, const auto &operation) {
        const EventSourceSession source{binding.runtime, operation.session};
        return binding.owner == kProbeOwner &&
               (source == kSecondSource || (source == kFirstSource && allow_first.load()));
    };
    const auto classify = [&](const auto &answer,
                              const auto &operation) -> Result<GoalCommitmentClassification> {
        ++calls;
        if (operation.session == kFirstSource.session && !allow_first.load())
            classified_while_denied = true;
        GoalCommitmentClassification result;
        if (answer.text == kOneShot)
            result.goals.push_back({{std::string(answer.text), answer.recorded_at + 24h, {}}});
        return result;
    };
    const auto observe = [&](const auto &page) {
        if (!page) {
            if (!saw_denial && page.error().code == ErrorCode::PermissionDenied) {
                saw_denial = true;
                first_denied.set_value();
            }
            return;
        }
        if (page.value().goals.empty()) {
            ++empty_pages;
        } else if (!allow_first.load()) {
            if (++second_writes == 1)
                second_saved.set_value();
        } else {
            ++first_writes;
        }
        if (!done_signalled && (reopened ? empty_pages >= 2 : first_writes == 1 && calls == 3)) {
            done_signalled = true;
            complete.set_value();
        }
    };
    auto poller =
        GoalCommitmentPoller::start_discovering(host.executor_, *goals, events, {{}, kProbeOwner},
                                                authorize, classify, observe, {5ms, 2s, 1, 2});
    MIRA_CHECK(poller);
    if (!reopened) {
        MIRA_CHECK(denial.wait_for(4s) == std::future_status::ready);
        MIRA_CHECK(second.wait_for(4s) == std::future_status::ready);
        allow_first = true;
    }
    MIRA_CHECK(done.wait_for(4s) == std::future_status::ready);
    MIRA_CHECK(poller.value()->close());
    MIRA_CHECK(!classified_while_denied);
    MIRA_CHECK(reopened ? calls == 0 : calls == 3 && first_writes == 1 && second_writes == 1);
    const auto records = goals->list({kProbeOwner, GoalState::Pending, 4, {}});
    MIRA_CHECK(records && records.value().records.size() == 2);
    const auto &rows = records.value().records;
    MIRA_CHECK(rows[0].definition && rows[1].definition && rows[0].definition->title == kOneShot &&
               rows[1].definition->title == kOneShot &&
               rows[0].definition->source_event != rows[1].definition->source_event);
    MIRA_CHECK(goals->close());
    return 0;
}

} // namespace

int main(int argc, char **argv) try {
    if (argc == 4) {
        const std::string_view mode{argv[1]};
        const std::filesystem::path root{argv[2]};
        const std::string_view stage{argv[3]};
        MIRA_CHECK(stage == "discover-sessions" || stage == "before-cursor");
        if (mode == "write-kill")
            return write_discovery_probe(root, stage);
        MIRA_CHECK(mode == "verify" || mode == "verify-reopened");
        if (stage == "before-cursor")
            return verify_before_cursor(root, mode == "verify-reopened");
        return verify_discovery_probe(root, mode == "verify-reopened");
    }
    MIRA_CHECK(argc == 1);
    MIRA_CHECK(versioned_decisions() == 0);
    if (const auto result = consumes_commits_and_reopens_pages(); result != 0)
        return result;
    return poller_records_on_executor_and_drains();
} catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
} catch (...) {
    std::cerr << "commitment consumer test raised an unknown exception\n";
    return 1;
}
