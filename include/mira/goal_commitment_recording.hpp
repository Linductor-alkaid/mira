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
    friend class ManagedConversation;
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

struct GoalCommitmentAnswer final {
    GoalCommitmentSource source;
    EventId answer_event;
    GoalTime recorded_at;
    std::string_view text; // Valid only for the classifier call.
};

struct GoalCommitmentClassification final {
    std::vector<GoalCommitmentExcerpt> goals;
    std::optional<GoalRecurringPlanCandidate> recurring;
};

using GoalCommitmentClassifier = std::function<Result<GoalCommitmentClassification>(
    const GoalCommitmentAnswer &, const OperationContext &)>;

struct GoalCommitmentPage final {
    SessionSequence committed_through = 0;
    bool more_pending = false;
    std::vector<GoalCreationReceipt> goals;
    std::vector<RecurringPlanCreationReceipt> recurring;
};

// One consumer per source binding. Authorize the session before reading and
// each original task before classification and writing. The operation has a
// session, operation ID and deadline, with no task or task epoch.
[[nodiscard]] Result<GoalCommitmentPage>
advance_conversation_commitments(SqliteGoalStore &, IEventStore &, const GoalCommitmentBinding &,
                                 const OperationContext &, const GoalCommitmentAuthorizer &,
                                 const GoalCommitmentClassifier &, std::size_t limit = 8);

struct GoalCommitmentPollerOptions final {
    std::chrono::milliseconds interval{1000};
    std::chrono::milliseconds scan_timeout{5000};
    std::size_t page_limit = 8;
    std::size_t source_limit = 4; // Sources visited per discovery tick.
};

struct GoalCommitmentPollerStatus final {
    bool running = false;
    std::size_t scans = 0;
    std::size_t failures = 0;
    std::size_t skipped_overlaps = 0;
    std::uint64_t executor_failures = 0;
    std::optional<Error> last_error{};
};

using GoalCommitmentObserver = std::function<void(const Result<GoalCommitmentPage> &)>;

class GoalCommitmentPoller final {
  public:
    // Callbacks run on the Executor tick with its cancellation and deadline.
    // The caller drains the poller before closing either store.
    [[nodiscard]] static Result<std::unique_ptr<GoalCommitmentPoller>>
    start(kairo::Executor &, SqliteGoalStore &, IEventStore &, SessionId, GoalCommitmentBinding,
          GoalCommitmentAuthorizer, GoalCommitmentClassifier, GoalCommitmentObserver = {},
          GoalCommitmentPollerOptions = {});
    // Discover sources from the trusted event store. A nil binding.runtime
    // allows all Runtimes, subject to per-source authorization.
    [[nodiscard]] static Result<std::unique_ptr<GoalCommitmentPoller>>
    start_discovering(kairo::Executor &, SqliteGoalStore &, IEventStore &, GoalCommitmentBinding,
                      GoalCommitmentAuthorizer, GoalCommitmentClassifier,
                      GoalCommitmentObserver = {}, GoalCommitmentPollerOptions = {});
    ~GoalCommitmentPoller();
    GoalCommitmentPoller(const GoalCommitmentPoller &) = delete;
    GoalCommitmentPoller &operator=(const GoalCommitmentPoller &) = delete;

    [[nodiscard]] GoalCommitmentPollerStatus status() const;
    [[nodiscard]] Result<void> close(std::chrono::milliseconds timeout = std::chrono::seconds{5});

  private:
    [[nodiscard]] static Result<std::unique_ptr<GoalCommitmentPoller>>
    start_impl(kairo::Executor &, SqliteGoalStore &, IEventStore &, std::optional<SessionId>,
               GoalCommitmentBinding, GoalCommitmentAuthorizer, GoalCommitmentClassifier,
               GoalCommitmentObserver, GoalCommitmentPollerOptions);
    struct State;
    explicit GoalCommitmentPoller(std::shared_ptr<State> state);
    std::shared_ptr<State> state_;
};

} // namespace mira
