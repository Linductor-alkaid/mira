#pragma once

#include <mira/delegation.hpp>
#include <mira/environment.hpp>
#include <mira/event_store.hpp>
#include <mira/sqlite_goal_store.hpp>

#include <memory>
#include <span>

namespace kairo {
class Executor;
}

namespace mira {

struct GoalCommitmentBinding final {
    RuntimeId runtime;
    GoalOwner owner;
};

struct GoalCommitmentSource final {
    SessionSequence settlement_sequence = 0;
    EventId settlement_event;
};

struct GoalCommitmentCandidate final {
    std::string quote;
    GoalTime due_at;
    std::optional<GoalTime> expires_at;
};

struct GoalCommitmentExcerpt final {
    GoalCommitmentCandidate candidate;
    std::optional<std::size_t> quote_offset = std::nullopt; // UTF-8 byte offset in the answer.
};

struct GoalRecurringPlanCandidate final {
    std::string quote;
    GoalTime first_at;
    std::chrono::milliseconds interval{};
    std::optional<GoalCalendarRule> calendar = std::nullopt;
    std::optional<std::size_t> quote_offset = std::nullopt;
};

// Checks live access to the source work and its exact goal owner. The
// authorized SqliteGoalStore separately guards creation on its worker.
using GoalCommitmentAuthorizer =
    std::function<bool(const GoalCommitmentBinding &, const OperationContext &)>;

// DEC-292. One decision stream per agent. Never expose the global revision or
// another principal's pending work to a conversational participant.
struct DelegationSnapshot final {
    Id128 agent;
    GoalOwner owner;
    std::uint64_t revision = 0;
    std::uint64_t pending = 0;
    std::uint64_t active_plans = 0;
    Sha256Digest workload_digest{};
    friend bool operator==(const DelegationSnapshot &, const DelegationSnapshot &) = default;
};

struct FollowUpDecision final {
    DelegationSnapshot based_on;
    DelegationChoice choice;
    std::string quote;
    std::chrono::seconds delay{};
    std::chrono::seconds interval{}; // Zero for a single occurrence.
};

struct DelegationReceipt final {
    OperationId operation;
    EventId answer;
    std::uint64_t revision;
    DelegationOutcome outcome;
    bool replay;
};

[[nodiscard]] Result<DelegationSnapshot> delegation_snapshot(SqliteGoalStore &, Id128 agent,
                                                             GoalOwner);

// Read-only reconciliation of an already delivered reply. This neither authorizes
// later execution nor reveals another owner's decision or the agent's revision.
[[nodiscard]] Result<std::optional<DelegationOutcome>>
read_delegation_outcome(SqliteGoalStore &, Id128 agent, GoalOwner, OperationId);

// Embedded product journals attest delivery instead of persisting loop payloads.
// Only the managed owner can submit the model's original selection.
class DeliveredFollowUp final {
    friend class TurnEngine;
    static Result<DelegationReceipt> settle(SqliteGoalStore &, const GoalCommitmentBinding &,
                                            const GoalCommitmentSource &, const FollowUpDecision &,
                                            const OperationContext &,
                                            const GoalCommitmentAuthorizer &, EventId answer,
                                            GoalTime recorded_at, std::string_view text);
};

// Only settle after confirmed delivery. Bind operation.operation to the durable
// inbound receipt. The source authorizer must check the current channel grant.
[[nodiscard]] Result<DelegationReceipt>
settle_follow_up_decision(SqliteGoalStore &, const IEventStore &, const GoalCommitmentBinding &,
                          const GoalCommitmentSource &, const FollowUpDecision &,
                          const OperationContext &, const GoalCommitmentAuthorizer &);

// The trusted host interprets the commitment and its dates, then runs this
// bounded operation on its Executor. Uses the first commitment identity.
[[nodiscard]] Result<GoalCreationReceipt> record_conversation_commitment(
    SqliteGoalStore &goals, const IEventStore &events, const GoalCommitmentBinding &binding,
    const GoalCommitmentSource &source, const GoalCommitmentCandidate &candidate,
    const OperationContext &operation, const GoalCommitmentAuthorizer &authorize);

// Receipts follow answer order. An omitted offset must identify a unique
// excerpt in a multi-candidate batch. Replays retain the original positions.
[[nodiscard]] Result<std::vector<GoalCreationReceipt>> record_conversation_commitments(
    SqliteGoalStore &goals, const IEventStore &events, const GoalCommitmentBinding &binding,
    const GoalCommitmentSource &source, std::span<const GoalCommitmentExcerpt> excerpts,
    const OperationContext &operation, const GoalCommitmentAuthorizer &authorize);

// One recurring plan per terminal answer, with a plan identity separate from
// its one-time goals. Replaying an active definition preserves its progress.
[[nodiscard]] Result<RecurringPlanCreationReceipt> record_conversation_recurring_plan(
    SqliteGoalStore &goals, const IEventStore &events, const GoalCommitmentBinding &binding,
    const GoalCommitmentSource &source, const GoalRecurringPlanCandidate &candidate,
    const OperationContext &operation, const GoalCommitmentAuthorizer &authorize);

} // namespace mira
