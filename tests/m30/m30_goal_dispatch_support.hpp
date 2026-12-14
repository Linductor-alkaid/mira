#pragma once

#include "m28/m28_support.hpp"

#include <mira/sqlite_goal_store.hpp>

#include <cstdlib>
#include <filesystem>

namespace mira::testing {
using namespace std::chrono_literals;

inline GoalTime now_ms() {
    return std::chrono::floor<std::chrono::milliseconds>(std::chrono::system_clock::now());
}

struct FulfillmentFixture final {
    FulfillmentFixture() {
        std::filesystem::create_directories(root);
        events = std::make_shared<FileEventStore>(root / "events");
        host.coordinator_ = std::make_unique<InteractionCoordinator>(
            CoordinatorConfig{}, *host.runtime_, host.executor_);
        host.coordinator_->set_event_store(events, runtime_id);
        host.coordinator_->set_environment_provider(
            [this]() -> Result<std::shared_ptr<IEnvironment>> {
                return std::shared_ptr<IEnvironment>{host.environment_};
            });
        if (!host.coordinator_->initialize() || !reopen_goals())
            std::abort();
    }

    ~FulfillmentFixture() {
        host.coordinator_.reset();
        goals.reset();
        events.reset();
        std::error_code ignored;
        std::filesystem::remove_all(root, ignored);
    }

    bool reopen_goals(GoalStoreAuthorizer authorize = {}) {
        if (goals && !goals->close())
            return false;
        goals.reset();
        const SqliteGoalStoreOptions options{.path = root / "goals.db"};
        auto store = authorize ? SqliteGoalStore::open_authorized(host.executor_, options,
                                                                  std::move(authorize))
                               : SqliteGoalStore::open(host.executor_, options);
        if (!store)
            return false;
        goals = std::move(store).value();
        return true;
    }

    Result<GoalDispatchKey> record_dispatch(const GoalKey &goal, GoalDispatchSubmission submission,
                                            std::optional<GoalTime> expires = {}) {
        const auto created = goals->create(goal, {GoalKind::Commitment, "Review the archive",
                                                  EventId::generate(), submission.submitted_at - 2h,
                                                  submission.submitted_at - 1min, expires});
        if (!created)
            return created.error();
        const auto prepared = goals->prepare_dispatch(goal, 1, submission.submitted_at);
        if (!prepared)
            return prepared.error();
        const auto recorded = goals->record_dispatch_submission(prepared.value().key, submission);
        if (!recorded)
            return recorded.error();
        return recorded.value().key;
    }

    Result<InputDisposition> submit(const char *id) {
        auto input = host.envelope(id, "Review the archive", principal);
        input.requested_intent = RouteIntent::NewTask;
        return host.submit(input);
    }

    bool complete(TaskId task, TaskState state = TaskState::Completed) {
        const auto command = host.runtime_->complete_task(task, {state, {}});
        if (!command)
            return false;
        const auto result = command.value().outcome(5s);
        return result && result.value().status == SettlementStatus::Applied;
    }

    template <typename Predicate> bool wait_for(Predicate ready) {
        const auto until = std::chrono::steady_clock::now() + 4s;
        while (!ready() && std::chrono::steady_clock::now() < until) {
            auto pause = host.executor_.submit_delayed(5, [] {});
            pause.future.get();
        }
        return ready();
    }

    const std::filesystem::path root = std::filesystem::temp_directory_path() /
                                       ("mira-fulfillment-" + Id128::generate().to_string());
    const RuntimeId runtime_id = RuntimeId::generate();
    const PrincipalContext principal = m28::make_principal();
    const GoalOwner owner{principal.tenant_id, principal.user_id};
    m28::CoordinatorFixture host;
    std::shared_ptr<FileEventStore> events;
    std::shared_ptr<SqliteGoalStore> goals;
};

} // namespace mira::testing
