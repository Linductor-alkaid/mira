#pragma once

#include <mira/event_store.hpp>
#include <mira/goal_calendar.hpp>

#include <chrono>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace kairo {
class Executor;
}

namespace mira {

namespace storage {
class GoalCommitmentStoreAccess;
} // namespace storage

struct OperationContext;

struct GoalOwner final {
    TenantId tenant;
    UserId user;
    friend bool operator==(const GoalOwner &, const GoalOwner &) = default;
};

struct GoalKey final {
    GoalOwner owner;
    Id128 id;
    friend bool operator==(const GoalKey &, const GoalKey &) = default;
};

enum class GoalKind : std::uint8_t { Task, Commitment };
enum class GoalState : std::uint8_t { Pending, Fulfilled, Cancelled, Expired, Erased };

struct GoalDefinition final {
    GoalKind kind = GoalKind::Task;
    std::string title;
    EventId source_event;
    GoalTime created_at{};
    std::optional<GoalTime> due_at;
    std::optional<GoalTime> expires_at;
    friend bool operator==(const GoalDefinition &, const GoalDefinition &) = default;
};

struct GoalResolution final {
    GoalState state = GoalState::Fulfilled;
    EventId evidence;
    GoalTime at{};
    friend bool operator==(const GoalResolution &, const GoalResolution &) = default;
};

struct GoalRecord final {
    GoalKey key;
    GoalState state = GoalState::Pending;
    std::uint64_t revision = 1;
    std::optional<GoalDefinition> definition; // Absent after erasure.
    std::optional<GoalResolution> resolution;
    std::size_t reminder_count = 0;
};

struct GoalCreationReceipt final {
    GoalRecord record;
    bool idempotent_replay = false;
};

struct GoalCreationRequest final {
    GoalKey key;
    GoalDefinition definition;
};

inline constexpr std::size_t kMaxGoalCreationBatch = 8;

struct GoalDefinitionVersion final {
    std::uint64_t revision = 0;
    GoalDefinition definition;
};

struct GoalReminder final {
    EventId evidence;
    GoalTime delivered_at{};
    friend bool operator==(const GoalReminder &, const GoalReminder &) = default;
};

struct GoalReminderReceipt final {
    std::uint64_t revision = 0;
    GoalReminder reminder;
    bool idempotent_replay = false;
};

struct GoalDueNotification final {
    GoalTime due_at{};
    EventId evidence;
    GoalTime notified_at{};
    std::uint64_t revision = 0;
    friend bool operator==(const GoalDueNotification &, const GoalDueNotification &) = default;
};

struct GoalDueNotificationReceipt final {
    GoalDueNotification notification;
    bool idempotent_replay = false;
};

struct GoalDueCursor final {
    GoalTime due_at;
    Id128 goal;
};

struct GoalDueQuery final {
    GoalOwner owner;
    GoalTime cutoff;
    std::size_t limit = 32;
    std::optional<GoalDueCursor> after;
    std::optional<GoalKind> kind = {};
};

struct GoalDuePage final {
    std::vector<GoalRecord> records;
    std::optional<GoalDueCursor> next; // Reuse the owner and cutoff on the next page.
};

struct GoalDispatchKey final {
    GoalKey goal;
    std::uint64_t revision = 0;
    OperationId operation;
    friend bool operator==(const GoalDispatchKey &, const GoalDispatchKey &) = default;
};

struct GoalDispatchSubmission final {
    SessionId session;
    TaskId task;
    GoalTime submitted_at{};
    friend bool operator==(const GoalDispatchSubmission &,
                           const GoalDispatchSubmission &) = default;
};

struct GoalContinuationSource final {
    SessionId session;
    TaskId task;
    SessionSequence verification_sequence = 0;
    friend bool operator==(const GoalContinuationSource &,
                           const GoalContinuationSource &) = default;
};

struct GoalDispatchReceipt final {
    GoalDispatchKey key;
    GoalTime prepared_at{};
    std::optional<GoalDispatchSubmission> submission;
    std::optional<GoalContinuationSource> continuation_source{};
    friend bool operator==(const GoalDispatchReceipt &, const GoalDispatchReceipt &) = default;
};

struct GoalDispatchCompletionEvidence final {
    EventId event;
    GoalTime completed_at{};
};

struct GoalDispatchCompletionSource final {
    RuntimeId runtime;
    SessionSequence sequence = 0;
    EventId event;
};

// Verifies the delivery or action receipt and returns the actual completion time.
// Called on the invoking worker without a goal-store transaction.
using GoalDispatchCompletionVerifier = std::function<Result<WallTimePoint>(
    const GoalDispatchReceipt &, const EventEnvelope &, const OperationContext &)>;

struct GoalDispatchPreparation final {
    GoalDispatchReceipt receipt;
    bool newly_prepared = false;
};

struct GoalPendingFulfillmentQuery final {
    GoalOwner owner;
    std::size_t limit = 32;
    std::optional<Id128> after = {};
    std::optional<GoalKind> kind = {};
};

struct GoalPendingFulfillmentPage final {
    std::vector<GoalDispatchKey> records;
    std::optional<Id128> next; // Reuse the same owner on the next page.
};

struct GoalDispatchOwnerQuery final {
    GoalTime as_of;
    std::size_t limit = 32;
    std::optional<GoalOwner> after{};
    // Restrict discovery to authorized pending recurring occurrence recovery.
    bool recover_recurring_only = false;
};

struct GoalDispatchOwnerPage final {
    std::vector<GoalOwner> owners;
    std::optional<GoalOwner> next; // Reuse as_of and recovery mode when advancing the cursor.
};

struct GoalListQuery final {
    GoalOwner owner;
    std::optional<GoalState> state;
    std::size_t limit = 32;
    std::optional<Id128> after;
    std::optional<GoalKind> kind = {};
};

struct GoalListPage final {
    std::vector<GoalRecord> records;
    std::optional<Id128> next;
};

enum class RecurringPlanState : std::uint8_t { Active, Cancelled, Erased };

struct RecurringPlanDefinition final {
    std::string title;
    EventId source_event;
    GoalTime first_at{};
    std::chrono::milliseconds interval{};
    std::optional<GoalCalendarRule> calendar = std::nullopt;
    friend bool operator==(const RecurringPlanDefinition &,
                           const RecurringPlanDefinition &) = default;
};

struct RecurringPlanCancellation final {
    EventId evidence;
    GoalTime at{};
    friend bool operator==(const RecurringPlanCancellation &,
                           const RecurringPlanCancellation &) = default;
};

struct RecurringPlanRecord final {
    GoalKey key;
    RecurringPlanState state = RecurringPlanState::Active;
    std::uint64_t revision = 1;
    std::optional<RecurringPlanDefinition> definition;
    std::optional<GoalTime> next_at;
    std::optional<RecurringPlanCancellation> cancellation;
    // Only present while next_at overrides a single fixed-interval occurrence.
    std::optional<GoalTime> original_at = std::nullopt;
};

struct RecurringPlanCreationReceipt final {
    RecurringPlanRecord record;
    bool idempotent_replay = false;
};

struct ActiveRecurringPlanQuery final {
    GoalOwner owner;
    std::size_t limit = 32;
    std::optional<Id128> after;
};

struct ActiveRecurringPlanPage final {
    std::vector<RecurringPlanRecord> records;
    std::optional<Id128> next;
};

struct RecurringDueCursor final {
    GoalTime scheduled_at;
    Id128 plan;
};

struct RecurringDueQuery final {
    GoalOwner owner;
    GoalTime cutoff;
    std::size_t limit = 32;
    std::optional<RecurringDueCursor> after;
};

struct RecurringDuePage final {
    std::vector<RecurringPlanRecord> records;
    std::optional<RecurringDueCursor> next;
};

struct GoalOccurrenceKey final {
    GoalKey plan;
    std::uint64_t plan_revision = 0;
    GoalTime scheduled_at{};
    friend bool operator==(const GoalOccurrenceKey &, const GoalOccurrenceKey &) = default;
};

struct GoalOccurrenceReceipt final {
    GoalOccurrenceKey key;
    GoalTime recorded_at{};
    bool idempotent_replay = false;
};

struct GoalOccurrenceDispatchKey final {
    GoalOccurrenceKey occurrence;
    OperationId operation;
    friend bool operator==(const GoalOccurrenceDispatchKey &,
                           const GoalOccurrenceDispatchKey &) = default;
};

struct GoalOccurrenceDispatchReceipt final {
    GoalOccurrenceDispatchKey key;
    GoalTime prepared_at{};
    std::optional<GoalDispatchSubmission> submission;
    std::optional<GoalContinuationSource> continuation_source{};
    friend bool operator==(const GoalOccurrenceDispatchReceipt &,
                           const GoalOccurrenceDispatchReceipt &) = default;
};

using GoalOccurrenceCompletionVerifier = std::function<Result<WallTimePoint>(
    const GoalOccurrenceDispatchReceipt &, const EventEnvelope &, const OperationContext &)>;

struct GoalOccurrenceDispatchPreparation final {
    GoalOccurrenceDispatchReceipt receipt;
    bool newly_prepared = false;
};

struct GoalOccurrenceHistoryEntry final {
    GoalOccurrenceKey key;
    std::optional<GoalOccurrenceReceipt> recorded;
    std::optional<GoalOccurrenceDispatchReceipt> dispatch;
};

struct GoalOccurrenceHistoryQuery final {
    GoalKey plan;
    std::size_t limit = 32;
    std::optional<GoalOccurrenceKey> after{};
};

struct GoalOccurrenceHistoryPage final {
    std::vector<GoalOccurrenceHistoryEntry> records;
    std::optional<GoalOccurrenceKey> next;
};

struct GoalOccurrenceRecoveryPage final {
    std::vector<GoalOccurrenceDispatchReceipt> records;
    std::optional<GoalOccurrenceKey> next;
};

enum class GoalStoreResource : std::uint8_t { Goal, RecurringPlan };

enum class GoalStoreOperation : std::uint8_t {
    Read,
    List,
    ReadDue,
    Create,
    Correct,
    Settle,
    Erase,
    ReadHistory,
    RecordReminder,
    RecordDueNotification,
    Replace,
    Cancel,
    RecordOccurrence,
    ReadOccurrence,
    ReadDispatchDue,
    PrepareDispatch,
    ReadDispatch,
    RecordDispatchSubmission,
    ReadPendingFulfillments,
    RecordDispatchCompletion,
    ReadOccurrenceRecovery,
    UpdateOccurrenceRecovery,
    ReadOccurrenceHistory,
    RecordOccurrenceContinuation,
    ReadDelegationState,
    SettleDelegation
};

struct GoalStoreAccess final {
    GoalOwner owner;
    GoalStoreResource resource;
    GoalStoreOperation operation;
    std::optional<Id128> id; // Absent for collection reads, including due queries.
};

// A bounded, thread-safe host policy query. Runs on the store worker and
// must not call back into the store. A false result or exception denies access.
using GoalStoreAuthorizer = std::function<bool(const GoalStoreAccess &)>;

struct SqliteGoalStoreOptions final {
    std::filesystem::path path;
    std::size_t max_goals = 4096; // Includes erased IDs.
    std::size_t max_pending_per_owner = 64;
    std::size_t max_pending_requests = 32;
    std::chrono::milliseconds operation_timeout{30'000};
    std::size_t max_plans = 1024;
    std::size_t max_active_plans_per_owner = 32;
    std::size_t max_occurrences = 8192;
    std::size_t max_corrections_per_goal = 16;
    std::size_t max_reminders_per_goal = 32;
    std::size_t max_commitment_receipts = 100'000;
};

// The host authenticates the exact owner. Due records describe work; their
// presence does not authorize its execution.
class SqliteGoalStore final {
  public:
    // Trusted callers enforce current authorization outside the store.
    [[nodiscard]] static Result<std::unique_ptr<SqliteGoalStore>>
    open(kairo::Executor &executor, SqliteGoalStoreOptions options);
    [[nodiscard]] static Result<std::unique_ptr<SqliteGoalStore>>
    open_authorized(kairo::Executor &executor, SqliteGoalStoreOptions options,
                    GoalStoreAuthorizer authorize);
    ~SqliteGoalStore();

    SqliteGoalStore(const SqliteGoalStore &) = delete;
    SqliteGoalStore &operator=(const SqliteGoalStore &) = delete;

    [[nodiscard]] Result<GoalRecord> create(const GoalKey &key, GoalDefinition definition);
    [[nodiscard]] Result<GoalCreationReceipt> create_with_receipt(const GoalKey &key,
                                                                  GoalDefinition definition);
    // One owner and distinct keys. All writes succeed together; receipts
    // follow request order and distinguish existing goals from new writes.
    [[nodiscard]] Result<std::vector<GoalCreationReceipt>>
    create_batch_with_receipts(std::vector<GoalCreationRequest> requests);
    [[nodiscard]] Result<std::optional<GoalRecord>> read(const GoalKey &key) const;
    [[nodiscard]] Result<GoalRecord> settle(const GoalKey &key, std::uint64_t expected_revision,
                                            GoalResolution resolution);
    [[nodiscard]] Result<GoalDuePage> due(const GoalDueQuery &query) const;
    [[nodiscard]] Result<GoalDuePage> due_for_dispatch(const GoalDueQuery &query) const;
    // Persists a binding identity without submitting or starting a task.
    [[nodiscard]] Result<GoalDispatchReceipt>
    prepare_dispatch(const GoalKey &key, std::uint64_t expected_revision, GoalTime cutoff);
    // Only the transaction inserting the durable receipt reports newly_prepared.
    [[nodiscard]] Result<GoalDispatchPreparation>
    prepare_dispatch_attempt(const GoalKey &key, std::uint64_t expected_revision, GoalTime cutoff);
    [[nodiscard]] Result<std::optional<GoalDispatchReceipt>>
    read_dispatch(const GoalKey &key) const;
    [[nodiscard]] Result<GoalDispatchReceipt>
    record_dispatch_submission(const GoalDispatchKey &key, GoalDispatchSubmission submission);
    // Switch after durable successor admission, atomically retaining the verified source.
    [[nodiscard]] Result<GoalDispatchReceipt>
    record_dispatch_continuation(const GoalDispatchReceipt &expected, OperationId successor,
                                 GoalDispatchSubmission submission,
                                 std::optional<GoalContinuationSource> source = {});
    // Registers a ProcessCrash-durable attestation for fulfill_dispatch.
    [[nodiscard]] Result<EventId> record_dispatch_completion(const GoalDispatchKey &,
                                                             IEventStore &trusted_events,
                                                             const GoalDispatchCompletionSource &,
                                                             const GoalDispatchCompletionVerifier &,
                                                             const OperationContext &);
    // Reads completion evidence from the trusted task event store for this dispatch.
    [[nodiscard]] Result<GoalRecord> fulfill_dispatch(const GoalDispatchKey &, IEventStore &);
    [[nodiscard]] Result<GoalPendingFulfillmentPage>
    pending_fulfillments(const GoalPendingFulfillmentQuery &) const;
    // Discovers owners with authorized dispatch, fulfillment, or recurring recovery work.
    // The default query includes scheduled future work.
    [[nodiscard]] Result<GoalDispatchOwnerPage>
    dispatch_owners(const GoalDispatchOwnerQuery &) const;
    // An empty result means the dispatch or its completion evidence is absent.
    [[nodiscard]] Result<std::optional<GoalRecord>>
    reconcile_dispatch_completion(const GoalDispatchKey &, IEventStore &, const OperationContext &);
    [[nodiscard]] Result<GoalListPage> list(const GoalListQuery &query) const;
    // Owner-scoped, newest resolution first. Does not include unverified submissions.
    [[nodiscard]] Result<std::vector<GoalRecord>> recent_fulfillments(GoalOwner, GoalKind,
                                                                      std::size_t limit) const;
    [[nodiscard]] Result<void> erase(const GoalKey &key);
    [[nodiscard]] Result<GoalRecord> correct(const GoalKey &key, std::uint64_t expected_revision,
                                             GoalDefinition definition);
    [[nodiscard]] Result<std::vector<GoalDefinitionVersion>>
    correction_history(const GoalKey &key) const;
    [[nodiscard]] Result<GoalReminderReceipt>
    record_reminder(const GoalKey &key, std::uint64_t expected_revision, GoalReminder reminder);
    [[nodiscard]] Result<GoalDueNotificationReceipt> record_due_notification(
        const GoalKey &key, std::uint64_t expected_revision, GoalTime due_at, EventId evidence,
        GoalTime notified_at);

    [[nodiscard]] Result<RecurringPlanRecord> create_plan(const GoalKey &key,
                                                          RecurringPlanDefinition definition);
    [[nodiscard]] Result<RecurringPlanCreationReceipt>
    create_plan_with_receipt(const GoalKey &key, RecurringPlanDefinition definition);
    [[nodiscard]] Result<RecurringPlanRecord> replace_plan(const GoalKey &key,
                                                           std::uint64_t expected_revision,
                                                           RecurringPlanDefinition definition,
                                                           bool title_only = false);
    [[nodiscard]] Result<RecurringPlanRecord> cancel_plan(const GoalKey &key,
                                                          std::uint64_t expected_revision,
                                                          RecurringPlanCancellation cancellation);
    [[nodiscard]] Result<std::optional<RecurringPlanRecord>> read_plan(const GoalKey &key) const;
    // Lists current active definitions by ID, including future or unscheduled plans.
    [[nodiscard]] Result<ActiveRecurringPlanPage>
    list_active_plans(const ActiveRecurringPlanQuery &query) const;
    [[nodiscard]] Result<RecurringDuePage> due_plans(const RecurringDueQuery &query) const;
    [[nodiscard]] Result<RecurringPlanRecord> adjust_occurrence(const GoalOccurrenceKey &key,
                                                                std::optional<GoalTime> due_at,
                                                                EventId evidence);
    [[nodiscard]] Result<GoalOccurrenceReceipt> record_occurrence(const GoalOccurrenceKey &key,
                                                                  GoalTime recorded_at);
    [[nodiscard]] Result<std::optional<GoalOccurrenceReceipt>>
    read_occurrence(const GoalOccurrenceKey &key) const;
    // Lists a plan's occurrences ordered by revision and scheduled time.
    [[nodiscard]] Result<GoalOccurrenceHistoryPage>
    list_occurrence_history(const GoalOccurrenceHistoryQuery &query) const;
    // Preparation reserves the occurrence without advancing the plan.
    [[nodiscard]] Result<GoalOccurrenceDispatchReceipt>
    prepare_occurrence_dispatch(const GoalOccurrenceKey &key, GoalTime cutoff);
    [[nodiscard]] Result<GoalOccurrenceDispatchPreparation>
    prepare_occurrence_dispatch_attempt(const GoalOccurrenceKey &key, GoalTime cutoff);
    [[nodiscard]] Result<std::optional<GoalOccurrenceDispatchReceipt>>
    read_occurrence_dispatch(const GoalOccurrenceKey &key) const;
    // Reads verified evidence for the exact submitted dispatch from a trusted event store.
    [[nodiscard]] Result<std::optional<GoalDispatchCompletionEvidence>>
    read_occurrence_completion(const GoalOccurrenceDispatchKey &key, IEventStore &events,
                               const OperationContext &context) const;
    // Registers verified completion for the current occurrence without advancing its plan.
    [[nodiscard]] Result<EventId>
    record_occurrence_completion(const GoalOccurrenceDispatchKey &, IEventStore &trusted_events,
                                 const GoalDispatchCompletionSource &,
                                 const GoalOccurrenceCompletionVerifier &,
                                 const OperationContext &);
    // Records admission and advances the plan if the occurrence is still current.
    [[nodiscard]] Result<GoalOccurrenceDispatchReceipt>
    record_occurrence_submission(const GoalOccurrenceDispatchKey &key,
                                 GoalDispatchSubmission submission);
    [[nodiscard]] Result<GoalOccurrenceRecoveryPage>
    pending_occurrence_recoveries(const GoalOwner &, std::size_t limit,
                                  std::optional<GoalOccurrenceKey> after = {}) const;
    // Replace an unstarted binding, or close automatic recovery after durable task history.
    // A changed receipt or plan revision yields false. Neither path advances the plan.
    [[nodiscard]] Result<bool>
    update_occurrence_recovery(const GoalOccurrenceDispatchReceipt &expected,
                               std::optional<GoalOccurrenceDispatchReceipt> replacement = {});
    // Switches the exact binding of a verified occurrence and preserves the source witness.
    [[nodiscard]] Result<GoalOccurrenceDispatchReceipt>
    record_occurrence_continuation(const GoalOccurrenceDispatchReceipt &expected,
                                   OperationId successor, GoalDispatchSubmission submission,
                                   SessionSequence verification_sequence);
    // Rebinds an open continuation while retaining its original verification witness.
    [[nodiscard]] Result<GoalOccurrenceDispatchReceipt>
    redeliver_occurrence_continuation(const GoalOccurrenceDispatchReceipt &expected,
                                      OperationId successor, GoalDispatchSubmission submission);
    [[nodiscard]] Result<void> erase_plan(const GoalKey &key);

    [[nodiscard]] Result<void> close() noexcept;

  private:
    [[nodiscard]] Result<std::optional<GoalOccurrenceDispatchReceipt>>
    read_occurrence_dispatch_for(const GoalOccurrenceKey &, GoalStoreOperation) const;
    Result<GoalOccurrenceDispatchReceipt>
    write_occurrence_continuation(const GoalOccurrenceDispatchReceipt &, OperationId,
                                  GoalDispatchSubmission, GoalContinuationSource);
    friend class storage::GoalCommitmentStoreAccess;
    class Impl;
    [[nodiscard]] static Result<std::unique_ptr<SqliteGoalStore>>
    open_impl(kairo::Executor &executor, SqliteGoalStoreOptions options,
              GoalStoreAuthorizer authorize);
    explicit SqliteGoalStore(std::unique_ptr<Impl> impl);
    std::unique_ptr<Impl> impl_;
};

} // namespace mira
