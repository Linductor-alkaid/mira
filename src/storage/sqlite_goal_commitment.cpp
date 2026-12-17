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
                                std::optional<RecurringPlanDefinition> plan, const auto &allows,
                                bool allow_replay) {
    const auto prior = read_receipt(db, owner, answer);
    if (!prior)
        return prior.error();
    if (prior.value() && !allow_replay)
        return goal_error(ErrorCode::AlreadyExists, "answer already classified");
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
    return impl->channel.run<StoredCommitments>(
        [impl, owner, answer, requests = std::move(requests),
         plan = std::move(plan)](sqlite3 *db) mutable -> Result<StoredCommitments> {
            Transaction transaction(db);
            if (!transaction.valid())
                return goal_error(ErrorCode::Unavailable, "commitment transaction unavailable");
            auto result = apply(
                db, impl->options, owner, answer, std::move(requests), std::move(plan),
                [impl](const auto &access) { return impl->allows(access); }, true);
            if (!result)
                return result.error();
            if (auto committed = transaction.commit(); !committed)
                return committed.error();
            return result;
        });
}

namespace {
Result<DelegationSnapshot> read_snapshot(sqlite3 *db, Id128 agent, GoalOwner owner) {
    Statement row(
        db,
        "WITH pending AS (SELECT count(*) n,group_concat(id||'/'||revision ORDER BY id) versions"
        " FROM goals WHERE tenant=?1 AND owner=?2 AND state=0),"
        " active AS (SELECT count(*) n,group_concat(id||'/'||revision||'/'||coalesce(next_at,'-')"
        " ORDER BY id) versions FROM recurring_plans WHERE tenant=?1 AND owner=?2 AND state=0)"
        " SELECT (SELECT coalesce(max(revision),0) FROM delegation_decisions WHERE agent=?3),"
        " pending.n,active.n,"
        " EXISTS(SELECT 1 FROM delegation_decisions WHERE tenant=?1 AND owner=?2 AND agent<>?3),"
        " coalesce(pending.versions,'')||'|'||coalesce(active.versions,'') FROM pending,active");
    if (!row.valid() || !bind_key(row, {owner, agent}) || sqlite3_step(row.get()) != SQLITE_ROW)
        return goal_error(ErrorCode::Internal, "delegation snapshot unavailable");
    if (sqlite3_column_int(row.get(), 3))
        return goal_error(ErrorCode::PermissionDenied, "delegation owner belongs to another agent");
    for (int column = 0; column < 3; ++column)
        if (sqlite3_column_type(row.get(), column) != SQLITE_INTEGER ||
            sqlite3_column_int64(row.get(), column) < 0)
            return goal_error(ErrorCode::DataLoss, "invalid delegation state");
    return DelegationSnapshot{agent,
                              owner,
                              static_cast<std::uint64_t>(sqlite3_column_int64(row.get(), 0)),
                              static_cast<std::uint64_t>(sqlite3_column_int64(row.get(), 1)),
                              static_cast<std::uint64_t>(sqlite3_column_int64(row.get(), 2)),
                              digest_string(column_text(row, 4))};
}

auto decision_access(GoalOwner owner, Id128 agent) {
    return std::array{GoalStoreAccess{owner, Resource::Goal, Operation::ReadDelegationState, agent},
                      GoalStoreAccess{owner, Resource::Goal, Operation::List, {}},
                      GoalStoreAccess{owner, Resource::RecurringPlan, Operation::List, {}}};
}
} // namespace

Result<DelegationSnapshot> GoalCommitmentStoreAccess::snapshot(SqliteGoalStore &store, Id128 agent,
                                                               GoalOwner owner) {
    if (agent.is_nil() || !valid_owner(owner))
        return goal_error(ErrorCode::InvalidArgument, "invalid delegation identity");
    return store.impl_->run_for_accesses<DelegationSnapshot>(
        decision_access(owner, agent),
        [agent, owner](sqlite3 *db) { return read_snapshot(db, agent, owner); });
}

Result<std::optional<DelegationOutcome>>
GoalCommitmentStoreAccess::read_outcome(SqliteGoalStore &store, Id128 agent, GoalOwner owner,
                                        OperationId operation) {
    if (agent.is_nil() || !valid_owner(owner) || operation.is_nil())
        return goal_error(ErrorCode::InvalidArgument, "invalid delegation lookup");
    using Outcome = std::optional<DelegationOutcome>;
    return store.impl_->run<Outcome>(
        {owner, Resource::Goal, Operation::ReadDelegationState, agent},
        [agent, owner, operation](sqlite3 *db) -> Result<Outcome> {
            Statement row(db, "SELECT answer,choice,obligation FROM delegation_decisions WHERE "
                              "tenant=?1 AND owner=?2 AND agent=?3 AND operation=?4");
            if (!row.valid() || !bind_key(row, {owner, agent}) ||
                !bind_text(row, 4, operation.to_string()))
                return goal_error(ErrorCode::Internal, "delegation lookup preparation failed");
            const auto step = sqlite3_step(row.get());
            if (step == SQLITE_DONE)
                return Outcome{};
            if (step != SQLITE_ROW)
                return goal_error(ErrorCode::Internal, "delegation reconciliation failed");
            const auto answer = EventId::parse(column_text(row, 0));
            const auto choice = sqlite3_column_int64(row.get(), 1);
            if (!answer || answer->is_nil() ||
                sqlite3_column_type(row.get(), 1) != SQLITE_INTEGER || choice < 0 ||
                choice > static_cast<int>(DelegationChoice::Counter))
                return goal_error(ErrorCode::DataLoss, "invalid delegation decision");
            const auto source = read_receipt(db, owner, *answer);
            if (!source)
                return source.error();
            const bool accepted = choice == static_cast<int>(DelegationChoice::Accept);
            if (!source.value() ||
                source.value()->goals + source.value()->plan != static_cast<std::size_t>(accepted))
                return goal_error(ErrorCode::DataLoss, "delegation source receipt disagrees");
            DelegationOutcome outcome{
                static_cast<DelegationChoice>(choice), {}, source.value()->plan};
            if (accepted)
                outcome.obligation = outcome.recurring
                                         ? conversation_plan_key(owner, *answer).id
                                         : conversation_goal_key(owner, *answer, 0).id;
            if (outcome.obligation ? column_text(row, 2) != outcome.obligation->to_string()
                                   : sqlite3_column_type(row.get(), 2) != SQLITE_NULL)
                return goal_error(ErrorCode::DataLoss, "delegation obligation disagrees");
            return Outcome{outcome};
        });
}

Result<DelegationReceipt>
GoalCommitmentStoreAccess::decide(SqliteGoalStore &store, const FollowUpDecision &decision,
                                  OperationId operation, EventId settlement, EventId answer,
                                  std::vector<GoalCreationRequest> requests,
                                  std::optional<RecurringPlanDefinition> plan) {
    const auto &base = decision.based_on;
    const auto owner = base.owner;
    if (auto valid = validate_requests(owner, answer, requests, plan); !valid)
        return valid.error();
    const auto terms =
        digest_string(base.workload_digest.to_string() + "/" +
                      std::to_string(decision.delay.count()) + "/" +
                      std::to_string(decision.interval.count()) + "/" + decision.quote)
            .to_string();
    const auto choice = decision.choice;
    auto *impl = store.impl_.get();
    return impl->run_for_accesses<DelegationReceipt>(
        decision_access(owner, base.agent),
        [impl, base, owner, operation, answer, settlement, choice, terms,
         requests = std::move(requests),
         plan = std::move(plan)](sqlite3 *db) mutable -> Result<DelegationReceipt> {
            if (!impl->allows({owner, Resource::Goal, Operation::SettleDelegation, base.agent}))
                return goal_error(ErrorCode::PermissionDenied, "delegation settlement denied");
            Transaction transaction(db);
            if (!transaction.valid())
                return goal_error(ErrorCode::Unavailable, "delegation transaction unavailable");
            DelegationReceipt receipt{
                operation, answer, base.revision + 1, {choice, {}, plan.has_value()}, false};
            if (plan)
                receipt.outcome.obligation = conversation_plan_key(owner, answer).id;
            else if (!requests.empty())
                receipt.outcome.obligation = requests.front().key.id;
            const auto bind = [&](Statement &row) {
                return row.valid() && bind_key(row, {owner, answer.value}) &&
                       bind_text(row, 4, base.agent.to_string()) &&
                       bind_text(row, 5, operation.to_string()) &&
                       bind_text(row, 6, settlement.to_string()) &&
                       bind_revision(row, 7, receipt.revision) &&
                       sqlite3_bind_int(row.get(), 8, static_cast<int>(choice)) == SQLITE_OK &&
                       bind_revision(row, 9, base.pending) &&
                       bind_revision(row, 10, base.active_plans) && bind_text(row, 11, terms) &&
                       (!receipt.outcome.obligation ||
                        bind_text(row, 12, receipt.outcome.obligation->to_string()));
            };
            Statement match(db, "SELECT tenant=?1 AND owner=?2 AND answer=?3 AND agent=?4 AND "
                                "operation=?5 AND settlement=?6"
                                " AND revision=?7 AND choice=?8 AND pending=?9 AND "
                                "active_plans=?10 AND terms_digest=?11 AND obligation IS ?12"
                                " FROM delegation_decisions WHERE (tenant=?1 AND owner=?2 AND "
                                "answer=?3) OR (agent=?4 AND operation=?5)");
            if (!bind(match))
                return goal_error(ErrorCode::Internal, "delegation lookup preparation failed");
            const auto step = sqlite3_step(match.get());
            if (step == SQLITE_ROW) {
                if (!sqlite3_column_int(match.get(), 0))
                    return goal_error(ErrorCode::AlreadyExists,
                                      "delegation source conflicts with prior decision");
                receipt.replay = true;
                return receipt;
            }
            if (step != SQLITE_DONE)
                return goal_error(ErrorCode::Internal, "delegation lookup failed");
            const auto current = read_snapshot(db, base.agent, owner);
            if (!current)
                return current.error();
            if (current.value() != base)
                return goal_error(ErrorCode::StaleObservation,
                                  "delegation state changed during evaluation");
            auto saved = apply(
                db, impl->options, owner, answer, std::move(requests), std::move(plan),
                [impl](const auto &access) { return impl->allows(access); }, false);
            if (!saved)
                return saved.error();
            Statement insert(db,
                             "INSERT INTO "
                             "delegation_decisions(tenant,owner,answer,agent,operation,settlement,"
                             "revision,choice,pending,active_plans,terms_digest,obligation)"
                             " VALUES(?1,?2,?3,?4,?5,?6,?7,?8,?9,?10,?11,?12)");
            if (!bind(insert) || sqlite3_step(insert.get()) != SQLITE_DONE ||
                sqlite3_changes(db) != 1)
                return goal_error(ErrorCode::Internal, "delegation decision write failed");
            if (auto committed = transaction.commit(); !committed)
                return committed.error();
            return receipt;
        });
}

} // namespace mira::storage
