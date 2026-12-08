#pragma once

#include "../support/test.hpp"

#include <kairo/executor.hpp>
#include <mira/sqlite_goal_store.hpp>
#include <mira/state_store.hpp>

#include <filesystem>
#include <fstream>
#include <iostream>

namespace mira::testing {

inline constexpr std::string_view kDelivered = "fixture.goal.delivered.v1";

inline int hold_boundary(const std::filesystem::path &root, std::string_view stage) {
    std::ofstream ready(root / "kill-ready", std::ios::binary);
    ready << stage << '\n';
    ready.close();
    MIRA_CHECK(ready);
    std::string unexpected;
    std::getline(std::cin, unexpected);
    return 1;
}

inline Result<AppendReceipt> write_goal_result(kairo::Executor &executor, IEventStore &events,
                                               RuntimeId runtime,
                                               const GoalDispatchSubmission &task) {
    return executor
        .submit_auto([&] {
            return events.append({EventId::generate(),
                                  runtime,
                                  task.session,
                                  task.task,
                                  {std::string(kDelivered), "{}", EventClass::Critical}});
        })
        .get();
}

inline Result<std::optional<GoalDispatchCompletionSource>>
find_goal_result(IEventStore &events, const GoalDispatchSubmission &task) {
    EventSliceQuery query;
    query.session_id = task.session;
    query.task_id = task.task;
    query.event_type = kDelivered;
    query.limit = 2;
    const auto page = events.read_slice(query);
    if (!page)
        return page.error();
    if (page.value().has_more || page.value().events.size() > 1) {
        Error error;
        error.code = ErrorCode::InvalidState;
        error.safe_message = "fixture result is ambiguous";
        return error;
    }
    if (page.value().events.empty())
        return std::optional<GoalDispatchCompletionSource>{};
    const auto &event = page.value().events.front();
    return std::optional{
        GoalDispatchCompletionSource{event.runtime_id, event.session_sequence, event.event_id}};
}

inline Result<void> write_goal_action_history(kairo::Executor &executor, IEventStore &events,
                                              RuntimeId runtime, const std::filesystem::path &root,
                                              const GoalDispatchSubmission &task, ActionId action,
                                              bool uncertain_action) {
    auto checkpoints = SqliteCheckpointStore::open(executor, {.path = root / "checkpoints.db"});
    if (!checkpoints)
        return checkpoints.error();
    const auto recorded =
        executor
            .submit_auto([&]() -> Result<void> {
                const auto append = [&](std::string type, std::string data) {
                    return events.append(
                        {EventId::generate(),
                         runtime,
                         task.session,
                         task.task,
                         {std::move(type), std::move(data), EventClass::Critical}});
                };
                const auto goal = append("TaskGoalSet", R"({"statement":"Deliver the archive"})");
                if (!goal)
                    return goal.error();
                const auto constraint = append(
                    "TaskConstraintAdded",
                    R"({"key":"archive","requirement":"Keep the original archive","safety":false})");
                if (!constraint)
                    return constraint.error();
                auto context = make_control_context();
                context.deadline = context.started_at.monotonic + std::chrono::seconds{3};
                RecoveryPlanner planner(events, *checkpoints.value());
                const auto planned =
                    planner.plan(task.task, task.session, Timestamp::now(), context);
                if (!planned)
                    return planned.error();
                if (!planned.value().checkpoint) {
                    Error error;
                    error.code = ErrorCode::InvalidState;
                    error.safe_message = "fixture checkpoint could not be built";
                    return error;
                }
                if (auto saved = checkpoints.value()->put(*planned.value().checkpoint); !saved)
                    return saved.error();
                const auto body = action.to_string() + "|" + task.task.to_string() + "|3|1|" +
                                  digest_string("fixture-action").to_string() +
                                  "|ui|archive|screen";
                const auto started = append("ActionDispatchStarted", body);
                if (!started)
                    return started.error();
                if (uncertain_action) {
                    const auto uncertain =
                        append("ActionExecutionUncertain", body + "|receipt lost");
                    if (!uncertain)
                        return uncertain.error();
                }
                return {};
            })
            .get();
    if (!recorded)
        return recorded.error();
    return checkpoints.value()->close();
}

} // namespace mira::testing
