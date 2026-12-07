#pragma once

#include <mira/sqlite_goal_store.hpp>

namespace mira::storage {

[[nodiscard]] GoalKey conversation_goal_key(const GoalOwner &, EventId answer, std::size_t slot);
[[nodiscard]] GoalKey conversation_plan_key(const GoalOwner &, EventId answer);

struct StoredCommitments final {
    std::vector<GoalCreationReceipt> goals;
    std::optional<RecurringPlanCreationReceipt> plan;
};

class GoalCommitmentStoreAccess final {
  public:
    [[nodiscard]] static Result<std::optional<StoredCommitments>>
    read(SqliteGoalStore &, const GoalOwner &, EventId answer);
    [[nodiscard]] static Result<StoredCommitments> commit(SqliteGoalStore &, const GoalOwner &,
                                                          EventId answer,
                                                          std::vector<GoalCreationRequest>,
                                                          std::optional<RecurringPlanDefinition>);
};

} // namespace mira::storage
