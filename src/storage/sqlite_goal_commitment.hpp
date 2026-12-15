#pragma once

#include <mira/goal_commitment_recording.hpp>

namespace mira::storage {

[[nodiscard]] GoalKey conversation_goal_key(const GoalOwner &, EventId answer, std::size_t slot);
[[nodiscard]] GoalKey conversation_plan_key(const GoalOwner &, EventId answer);

struct StoredCommitments final {
    std::vector<GoalCreationReceipt> goals;
    std::optional<RecurringPlanCreationReceipt> plan;
};

class GoalCommitmentStoreAccess final {
  public:
    static Result<DelegationSnapshot> snapshot(SqliteGoalStore &, Id128, GoalOwner);
    static Result<std::optional<DelegationOutcome>> read_outcome(SqliteGoalStore &, Id128,
                                                                 GoalOwner, OperationId);
    static Result<DelegationReceipt> decide(SqliteGoalStore &, const FollowUpDecision &,
                                            OperationId, EventId settlement, EventId answer,
                                            std::vector<GoalCreationRequest>,
                                            std::optional<RecurringPlanDefinition>);
    [[nodiscard]] static Result<std::optional<StoredCommitments>>
    read(SqliteGoalStore &, const GoalOwner &, EventId answer);
    [[nodiscard]] static Result<StoredCommitments> commit(SqliteGoalStore &, const GoalOwner &,
                                                          EventId answer,
                                                          std::vector<GoalCreationRequest>,
                                                          std::optional<RecurringPlanDefinition>);
};

} // namespace mira::storage
