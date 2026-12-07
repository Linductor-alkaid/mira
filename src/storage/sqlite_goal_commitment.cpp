#include "sqlite_goal_commitment.hpp"

#include "sqlite_goal_store_internal.hpp"

#include <algorithm>
#include <utility>

namespace mira::storage {
namespace {
using Resource = GoalStoreResource;
using Operation = GoalStoreOperation;

GoalKey sourced_goal_key(std::string_view prefix, const GoalOwner &owner, EventId answer,
                         std::size_t slot) {
    auto identity = std::string(prefix) + "/" + owner.tenant.to_string() + "/" +
                    owner.user.to_string() + "/" + answer.to_string();
    if (slot != 0)
        identity += "/" + std::to_string(slot);
    const auto digest = digest_string(identity);
    Id128::Bytes bytes{};
    std::copy_n(digest.bytes.begin(), bytes.size(), bytes.begin());
    return {owner, Id128{bytes}};
}

struct Receipt final {
    std::size_t goals;
    bool plan;
};

Result<std::optional<Receipt>> read_receipt(sqlite3 *db, const GoalOwner &owner, EventId answer) {
    Statement row(db, "SELECT goals,plan FROM goal_commitment_receipts"
                      " WHERE tenant=?1 AND owner=?2 AND answer=?3");
    if (!row.valid() || !bind_key(row, {owner, answer.value}))
        return goal_error(ErrorCode::Internal, "commitment receipt read preparation failed");
    const auto step = sqlite3_step(row.get());
    if (step == SQLITE_DONE)
        return std::optional<Receipt>{};
    if (step != SQLITE_ROW)
        return goal_error(ErrorCode::Internal, "commitment receipt read failed");
    const auto goals = sqlite3_column_int64(row.get(), 0);
    const auto plan = sqlite3_column_int64(row.get(), 1);
    if (sqlite3_column_type(row.get(), 0) != SQLITE_INTEGER ||
        sqlite3_column_type(row.get(), 1) != SQLITE_INTEGER || goals < 0 ||
        goals > static_cast<sqlite3_int64>(kMaxGoalCreationBatch) || (plan != 0 && plan != 1))
        return goal_error(ErrorCode::DataLoss, "invalid commitment receipt");
    return std::optional{Receipt{static_cast<std::size_t>(goals), plan == 1}};
}

Result<void> write_receipt(sqlite3 *db, const GoalOwner &owner, EventId answer, Receipt receipt) {
    Statement insert(db, "INSERT INTO goal_commitment_receipts(tenant,owner,answer,goals,plan)"
                         " VALUES(?1,?2,?3,?4,?5)");
    if (!insert.valid() || !bind_key(insert, {owner, answer.value}) ||
        sqlite3_bind_int(insert.get(), 4, static_cast<int>(receipt.goals)) != SQLITE_OK ||
        sqlite3_bind_int(insert.get(), 5, receipt.plan ? 1 : 0) != SQLITE_OK ||
        sqlite3_step(insert.get()) != SQLITE_DONE || sqlite3_changes(db) != 1)
        return goal_error(ErrorCode::Internal, "commitment receipt write failed");
    return {};
}

Result<StoredCommitments> replay(sqlite3 *db, const GoalOwner &owner, EventId answer,
                                 Receipt receipt, const auto &allows) {
    StoredCommitments result;
    for (std::size_t slot = 0; slot < receipt.goals; ++slot) {
        const auto key = conversation_goal_key(owner, answer, slot);
        if (!allows(GoalStoreAccess{owner, Resource::Goal, Operation::Create, key.id}))
            continue;
        auto read = read_goal(db, key);
        if (!read)
            return read.error();
        if (!read.value())
            return goal_error(ErrorCode::DataLoss, "commitment receipt has no goal");
        auto &goal = *read.value();
        if (goal.state != GoalState::Pending || goal.revision != 1)
            continue;
        if (!goal.definition || goal.definition->source_event != answer)
            return goal_error(ErrorCode::DataLoss, "commitment receipt goal source disagrees");
        result.goals.push_back({std::move(goal), true});
    }
    if (receipt.plan) {
        const auto key = conversation_plan_key(owner, answer);
        if (!allows(GoalStoreAccess{owner, Resource::RecurringPlan, Operation::Create, key.id}))
            return result;
        auto read = read_goal_plan(db, key);
        if (!read)
            return read.error();
        if (!read.value())
            return goal_error(ErrorCode::DataLoss, "commitment receipt has no plan");
        auto &plan = *read.value();
        if (plan.state == RecurringPlanState::Active && plan.revision == 1) {
            if (!plan.definition || plan.definition->source_event != answer)
                return goal_error(ErrorCode::DataLoss, "commitment receipt plan source disagrees");
            result.plan = RecurringPlanCreationReceipt{std::move(plan), true};
        }
    }
    return result;
}

Result<void> validate_requests(const GoalOwner &owner, EventId answer,
                               const std::vector<GoalCreationRequest> &goals,
                               const std::optional<RecurringPlanDefinition> &plan) {
    if (!valid_owner(owner) || answer.is_nil() || goals.size() > kMaxGoalCreationBatch)
        return goal_error(ErrorCode::InvalidArgument, "invalid conversation commitment batch");
    for (std::size_t slot = 0; slot < goals.size(); ++slot) {
        const auto &goal = goals[slot];
        if (goal.key != conversation_goal_key(owner, answer, slot) ||
            goal.definition.kind != GoalKind::Commitment || goal.definition.source_event != answer)
            return goal_error(ErrorCode::InvalidArgument,
                              "conversation commitment source disagrees");
        if (auto valid = validate_creation(goal.key, goal.definition); !valid)
            return valid.error();
    }
    if (!plan)
        return {};
    if (plan->source_event != answer)
        return goal_error(ErrorCode::InvalidArgument, "conversation plan source disagrees");
    return validate_plan_creation(conversation_plan_key(owner, answer), *plan);
}

Result<StoredCommitments> apply(sqlite3 *db, const SqliteGoalStoreOptions &options,
                                const GoalOwner &owner, EventId answer,
                                std::vector<GoalCreationRequest> requests,
                                std::optional<RecurringPlanDefinition> plan, const auto &allows) {
    Transaction transaction(db);
    if (!transaction.valid())
        return goal_error(ErrorCode::Unavailable, "commitment transaction unavailable");
    const auto prior = read_receipt(db, owner, answer);
    if (!prior)
        return prior.error();
    if (prior.value())
        return replay(db, owner, answer, *prior.value(), allows);
    for (const auto &goal : requests) {
        if (!allows(GoalStoreAccess{owner, Resource::Goal, Operation::Create, goal.key.id}))
            return goal_error(ErrorCode::PermissionDenied, "goal store access denied");
    }
    const auto plan_key = conversation_plan_key(owner, answer);
    if (plan &&
        !allows(GoalStoreAccess{owner, Resource::RecurringPlan, Operation::Create, plan_key.id}))
        return goal_error(ErrorCode::PermissionDenied, "goal store access denied");
    if (auto room = require_goal_capacity(db, "SELECT count(*) FROM goal_commitment_receipts",
                                          options.max_commitment_receipts);
        !room)
        return room.error();
    StoredCommitments result;
    for (auto &request : requests) {
        auto saved = create_goal_row(db, options, request.key, std::move(request.definition));
        if (!saved)
            return saved.error();
        result.goals.push_back(std::move(saved).value());
    }
    if (plan) {
        auto saved = create_plan_row(db, options, plan_key, std::move(*plan));
        if (!saved)
            return saved.error();
        result.plan = std::move(saved).value();
    }
    if (auto saved = write_receipt(db, owner, answer, {requests.size(), plan.has_value()}); !saved)
        return saved.error();
    if (auto committed = transaction.commit(); !committed)
        return committed.error();
    return result;
}
} // namespace

GoalKey conversation_goal_key(const GoalOwner &owner, EventId answer, std::size_t slot) {
    return sourced_goal_key("mira.conversation.commitment.v1", owner, answer, slot);
}

GoalKey conversation_plan_key(const GoalOwner &owner, EventId answer) {
    return sourced_goal_key("mira.conversation.recurring-plan.v1", owner, answer, 0);
}

Result<std::optional<StoredCommitments>>
GoalCommitmentStoreAccess::read(SqliteGoalStore &store, const GoalOwner &owner, EventId answer) {
    auto *impl = store.impl_.get();
    return impl->channel.run<std::optional<StoredCommitments>>(
        [impl, owner, answer](sqlite3 *db) -> Result<std::optional<StoredCommitments>> {
            const auto prior = read_receipt(db, owner, answer);
            if (!prior)
                return prior.error();
            if (!prior.value())
                return std::optional<StoredCommitments>{};
            auto saved = replay(db, owner, answer, *prior.value(),
                                [impl](const auto &access) { return impl->allows(access); });
            if (!saved)
                return saved.error();
            return std::optional{std::move(saved).value()};
        });
}

Result<StoredCommitments>
GoalCommitmentStoreAccess::commit(SqliteGoalStore &store, const GoalOwner &owner, EventId answer,
                                  std::vector<GoalCreationRequest> requests,
                                  std::optional<RecurringPlanDefinition> plan) {
    if (auto valid = validate_requests(owner, answer, requests, plan); !valid)
        return valid.error();
    auto *impl = store.impl_.get();
    return impl->channel.run<StoredCommitments>([impl, owner, answer,
                                                 requests = std::move(requests),
                                                 plan = std::move(plan)](sqlite3 *db) mutable {
        return apply(db, impl->options, owner, answer, std::move(requests), std::move(plan),
                     [impl](const auto &access) { return impl->allows(access); });
    });
}

} // namespace mira::storage
