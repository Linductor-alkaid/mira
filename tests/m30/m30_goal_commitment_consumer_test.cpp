#include "m30/m30_goal_store_fixture.hpp"
#include "support/conversation_loop_support.hpp"
#include "support/test.hpp"

#include <mira/goal_commitment_recording.hpp>

#include <exception>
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

int consumes_commits_and_reopens_pages() {
    GoalFixture destination(8, 8);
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
    {
        CursorWriteFailure failing(*events);
        const auto unconfirmed = advance(failing, 1);
        MIRA_CHECK(!unconfirmed && unconfirmed.error().code == ErrorCode::Unavailable);
    }
    MIRA_CHECK(destination.reopen());
    events.reset();
    events = std::make_shared<FileEventStore>(destination.root / "events");
    const auto replay = advance(*events, 1);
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
    MIRA_CHECK((calls == std::vector{ordinary, commitment, commitment}));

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
    MIRA_CHECK(!status.running && status.scans > 0 && status.failures == 0 &&
               status.executor_failures == 0);
    MIRA_CHECK(destination.store->close());
    return 0;
}
} // namespace

int main() try {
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
