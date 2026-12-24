#include <mira/environment.hpp>
#include <mira/task_recovery.hpp>

#include "m30_goal_recovery_probe_support.hpp"

#include <type_traits>

namespace {
using namespace mira;
using namespace std::chrono_literals;

Id128 fixture_id(std::uint8_t discriminator) { return Id128{Id128::Bytes{discriminator}}; }

int check_due(SqliteGoalStore &store, const GoalKey &key, GoalTime now, bool recurring) {
    if (recurring) {
        const auto due = store.due_plans({key.owner, now, 32, {}});
        MIRA_CHECK(due && due.value().records.size() == 1);
        const auto &plan = due.value().records.front();
        MIRA_CHECK(plan.key == key && plan.revision == 1 && plan.definition &&
                   plan.next_at == plan.definition->first_at);
        const auto history = store.list_occurrence_history({key});
        MIRA_CHECK(history && history.value().records.empty());
    } else {
        const auto due = store.due({key.owner, now, 32, {}});
        MIRA_CHECK(due && due.value().records.size() == 1 &&
                   due.value().records.front().key == key);
        const auto binding = store.read_dispatch(key);
        MIRA_CHECK(binding && !binding.value());
    }
    return 0;
}

int check_pending_action(kairo::Executor &executor, IEventStore &events,
                         const std::filesystem::path &root, const GoalDispatchSubmission &task,
                         bool uncertain) {
    auto checkpoints = SqliteCheckpointStore::open(executor, {.path = root / "checkpoints.db"});
    MIRA_CHECK(checkpoints);
    const auto recovery = executor
                              .submit_auto([&] {
                                  RecoveryPlanner planner(events, *checkpoints.value());
                                  return planner.plan(task.task, task.session, Timestamp::now(),
                                                      make_control_context());
                              })
                              .get();
    MIRA_CHECK(checkpoints.value()->close());
    MIRA_CHECK(recovery && recovery.value().checkpoint);
    const auto &actions = recovery.value().checkpoint->pending_actions;
    MIRA_CHECK(actions.size() == 1 && actions.front().action_id == ActionId{fixture_id(4)});
    MIRA_CHECK(actions.front().status ==
               (uncertain ? ExecutionStatus::Unknown : ExecutionStatus::Dispatched));
    return 0;
}

template <class Receipt>
int check_result(SqliteGoalStore &store, IEventStore &events, const Receipt &receipt,
                 bool delivered, bool reopened) {
    constexpr bool recurring = std::is_same_v<Receipt, GoalOccurrenceDispatchReceipt>;
    const auto &task = *receipt.submission;
    auto context = make_control_context();
    context.task = task.task;
    context.session = task.session;
    context.operation = receipt.key.operation;
    const auto source = testing::find_goal_result(events, task);
    if (!delivered) {
        MIRA_CHECK(source && !source.value());
        if constexpr (recurring) {
            const auto proof = store.read_occurrence_completion(receipt.key, events, context);
            MIRA_CHECK(proof && !proof.value());
        } else {
            MIRA_CHECK(!store.fulfill_dispatch(receipt.key, events));
            const auto goal = store.read(receipt.key.goal);
            MIRA_CHECK(goal && goal.value() && goal.value()->state == GoalState::Pending);
        }
        return 0;
    }
    MIRA_CHECK(source && source.value());
    if (!reopened) {
        const auto verify = [&](const Receipt &binding, const EventEnvelope &event,
                                const OperationContext &) -> Result<WallTimePoint> {
            if (binding != receipt || event.payload.type != testing::kDelivered ||
                event.task_id != task.task || event.session_id != task.session) {
                Error error;
                error.code = ErrorCode::InvalidState;
                return error;
            }
            return event.timestamp.wall;
        };
        if constexpr (recurring) {
            MIRA_CHECK(store.record_occurrence_completion(receipt.key, events, *source.value(),
                                                          verify, context));
        } else {
            MIRA_CHECK(store.record_dispatch_completion(receipt.key, events, *source.value(),
                                                        verify, context));
            MIRA_CHECK(store.fulfill_dispatch(receipt.key, events));
        }
    }
    if constexpr (recurring) {
        const auto proof = store.read_occurrence_completion(receipt.key, events, context);
        MIRA_CHECK(proof && proof.value() && !proof.value()->event.is_nil());
    } else {
        const auto goal = store.read(receipt.key.goal);
        MIRA_CHECK(goal && goal.value() && goal.value()->state == GoalState::Fulfilled &&
                   goal.value()->resolution && !goal.value()->resolution->evidence.is_nil());
    }
    return 0;
}

int probe(kairo::Executor &executor, SqliteGoalStore &store, IEventStore &events,
          const std::filesystem::path &root, std::string_view mode, std::string_view stage) {
    const GoalKey key{{TenantId{fixture_id(1)}, UserId{fixture_id(2)}}, fixture_id(3)};
    const auto now = std::chrono::floor<std::chrono::milliseconds>(Timestamp::now().wall);
    const bool recurring = stage.starts_with("recurring-");
    const bool writing = mode == "write-kill";
    if (writing) {
        if (recurring) {
            MIRA_CHECK(
                store.create_plan(key, {"Daily archive", EventId::generate(), now - 1min, 24h}));
        } else {
            MIRA_CHECK(store.create(
                key,
                {GoalKind::Commitment, "Archive", EventId::generate(), now - 2h, now - 1min, {}}));
        }
    }
    if (stage.ends_with("due")) {
        MIRA_CHECK(check_due(store, key, now, recurring) == 0);
        return writing ? testing::hold_boundary(root, stage) : 0;
    }

    // Only the evidence cases start with an explicit binding. No task is submitted or restarted.
    const bool delivered = stage.ends_with("after-result");
    const bool uncertain = stage.ends_with("uncertain-action");
    const bool action = uncertain || stage == "after-action-start";
    if (writing) {
        const GoalDispatchSubmission task{SessionId::generate(), TaskId::generate(), now};
        if (recurring) {
            const auto prepared = store.prepare_occurrence_dispatch({key, 1, now - 1min}, now);
            MIRA_CHECK(prepared && store.record_occurrence_submission(prepared.value().key, task));
        } else {
            const auto prepared = store.prepare_dispatch(key, 1, now);
            MIRA_CHECK(prepared && store.record_dispatch_submission(prepared.value().key, task));
        }
        if (delivered) {
            MIRA_CHECK(testing::write_goal_result(executor, events, RuntimeId::generate(), task));
        } else if (action) {
            MIRA_CHECK(testing::write_goal_action_history(executor, events, RuntimeId::generate(),
                                                          root, task, ActionId{fixture_id(4)},
                                                          uncertain));
        }
        return testing::hold_boundary(root, stage);
    }
    const auto check = [&](const auto &receipt) -> int {
        MIRA_CHECK(receipt && receipt->submission);
        if (action)
            return check_pending_action(executor, events, root, *receipt->submission, uncertain);
        return executor
            .submit_auto([&] {
                return check_result(store, events, *receipt, delivered, mode == "verify-reopened");
            })
            .get();
    };
    if (recurring) {
        const auto history = store.list_occurrence_history({key});
        MIRA_CHECK(history && history.value().records.size() == 1);
        return check(history.value().records.front().dispatch);
    }
    const auto binding = store.read_dispatch(key);
    MIRA_CHECK(binding);
    return check(binding.value());
}
} // namespace

int main(int argc, char **argv) try {
    if (argc != 4)
        return 2;
    const std::string_view mode = argv[1];
    const std::filesystem::path root = argv[2];
    if (mode == "write-kill")
        std::filesystem::create_directories(root);
    else if (mode != "verify" && mode != "verify-reopened")
        return 2;
    kairo::Executor executor;
    kairo::ExecutorConfig config;
    config.min_threads = config.max_threads = 2;
    MIRA_CHECK(executor.initialize(config));
    FileEventStore events(root / "events");
    const auto recovered = events.recover({});
    MIRA_CHECK(recovered && recovered.value().status == RecoveryStatus::Clean);
    auto goals = SqliteGoalStore::open(executor, {.path = root / "goals.db"});
    MIRA_CHECK(goals);
    const int result = probe(executor, *goals.value(), events, root, mode, argv[3]);
    MIRA_CHECK(goals.value()->close());
    MIRA_CHECK(executor.shutdown(true) == kairo::ShutdownResult::Completed);
    return result;
} catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
}
