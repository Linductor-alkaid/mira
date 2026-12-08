#pragma once

#include <kairo/executor.hpp>
#include <mira/sqlite_goal_store.hpp>
#include <mira/state_store.hpp>

#include <filesystem>

namespace mira::testing {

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
