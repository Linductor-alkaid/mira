#pragma once

#include <mira/commitment_service.hpp>
#include <mira/security.hpp>
#include <mira/sqlite_goal_store.hpp>

namespace mira {

// State-layer adapter for the Core commitment seam. The owner is bound when the
// adapter is constructed; Core never receives a raw goal store or a second
// commitment state path.
class SqliteCommitmentService final : public ICommitmentService {
  public:
    [[nodiscard]] static auto for_deployment(SqliteGoalStore &store) {
        return [&store](const PrincipalContext &principal) {
            return std::make_shared<SqliteCommitmentService>(
                store, GoalOwner{principal.tenant_id, principal.user_id});
        };
    }

    SqliteCommitmentService(SqliteGoalStore &store, GoalOwner owner) noexcept
        : store_(store), owner_(owner) {}

    [[nodiscard]] Result<std::vector<CommitmentSnapshot>>
    list(const OperationContext &) const override;

    [[nodiscard]] Result<JsonValue>
    history(std::string_view id, const OperationContext &,
            std::string_view cursor = {}) const override;

    [[nodiscard]] Result<bool> current(const GoalVersion &,
                                       const OperationContext &) const override;

    [[nodiscard]] Result<std::vector<CommitmentSnapshot>>
    due(WallTimePoint cutoff, const OperationContext &) const override;

    [[nodiscard]] Result<CommitmentDueNotificationReceipt>
    notify_due(std::string id, std::uint64_t expected_revision, WallTimePoint due_at,
               EventId evidence, WallTimePoint notified_at, const OperationContext &) override;

    [[nodiscard]] Result<CommitmentMutationReceipt>
    create(std::string title, std::optional<WallTimePoint> due_at,
           std::optional<std::chrono::milliseconds> interval, EventId evidence,
           const OperationContext &, std::optional<GoalCalendarRule> calendar = std::nullopt,
           bool autonomous = false) override;

    [[nodiscard]] Result<CommitmentMutationReceipt>
    adjust(const CommitmentAdjustment &, EventId evidence,
           const OperationContext &) override;

    [[nodiscard]] Result<CommitmentMutationReceipt>
    settle(std::string id, std::uint64_t expected_revision, CommitmentLifecycleState state,
           EventId evidence, const OperationContext &) override;

  private:
    SqliteGoalStore &store_;
    GoalOwner owner_;
};

} // namespace mira
