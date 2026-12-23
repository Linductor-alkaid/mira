#pragma once

#include <mira/security.hpp>
#include <mira/sqlite_goal_store.hpp>

#include <chrono>
#include <functional>
#include <memory>
#include <optional>
#include <string_view>

namespace mira {

class InteractionCoordinator;
class MiraRuntime;

struct OperationContext;
struct CoordinatedGoalAutomaticRecovery;

// Publishes the live task's verified completion into completion_events under
// current host authorization. Returns false if the task has no new evidence.
using GoalCompletionPublisher = std::function<Result<bool>(
    const GoalDispatchKey &, const GoalDispatchSubmission &, const OperationContext &)>;

// Attempts a continuation after completion reconciliation found no evidence.
using GoalDispatchRecovery = std::function<Result<bool>(
    const GoalDispatchKey &, const GoalDispatchSubmission &, const OperationContext &)>;

// Read-only lookup by the existing operation ID. An empty result leaves the
// handoff unresolved. The callback must never start work under this operation.
using GoalDispatchReconciler = std::function<Result<std::optional<GoalDispatchSubmission>>(
    const GoalDispatchKey &, const OperationContext &)>;
using RecurringGoalDispatchReconciler = std::function<Result<std::optional<GoalDispatchSubmission>>(
    const GoalOccurrenceDispatchKey &, const OperationContext &)>;

// Called on the scan worker after the submission receipt is durable. The
// context carries the dispatch operation, admitted task and session, and scan
// budget. Return true only when execution accepts the handoff.
using GoalDispatchTaskStarter =
    std::function<Result<bool>(std::string_view title, const OperationContext &)>;
// The recurring receipt identifies the specific slot and admitted task.
using RecurringGoalDispatchTaskStarter = std::function<Result<bool>(
    std::string_view title, const GoalOccurrenceDispatchReceipt &, const OperationContext &)>;

// Reconciles and closes a recurring binding with verified completion evidence.
using GoalOccurrenceCompletionReconciler =
    std::function<Result<bool>(const GoalOccurrenceDispatchReceipt &, const OperationContext &)>;

struct GoalDispatchPollerOptions final {
    std::chrono::milliseconds interval{1000};
    std::chrono::milliseconds scan_timeout{5000};
    std::size_t page_size = 32;
    // Opt in to fulfillment from the host's trusted task event store.
    std::shared_ptr<IEventStore> completion_events = {};
    GoalCompletionPublisher publish_completion = {};
    GoalDispatchReconciler reconcile_submission = {};
    RecurringGoalDispatchReconciler reconcile_recurring_submission = {};
    // Checked before preparing a new identity, not when reconciling an existing one.
    // An error leaves the current goal untouched so a later scan can try it.
    std::function<Result<void>(const GoalRecord &, const OperationContext &)> before_prepare = {};
    std::function<Result<void>(const RecurringPlanRecord &, const OperationContext &)>
        before_prepare_occurrence = {};
    GoalDispatchRecovery recover_interrupted = {};
    // Post-registration hooks run even on scan stop. Check the context before
    // starting work; an interrupted handoff still needs local settlement.
    GoalDispatchTaskStarter start_task = {};
    // Receives registered occurrences with an open automatic recovery window.
    std::function<Result<bool>(const GoalOccurrenceDispatchReceipt &, const OperationContext &)>
        recover_occurrence = {};
    // Takes precedence over start_task for recurring work.
    RecurringGoalDispatchTaskStarter start_occurrence = {};
    GoalOccurrenceCompletionReconciler reconcile_occurrence_completion = {};
    // Applied before pagination to both due and already submitted one-shot goals.
    std::optional<GoalKind> one_shot_kind = {};
};

struct GoalDispatchPollerStatus final {
    bool running = false;
    std::size_t scans = 0;
    std::size_t submitted = 0;
    std::size_t failures = 0;
    std::optional<Error> last_error;
    std::size_t fulfilled = 0;
    std::size_t unresolved_reconciliations = 0;
    // Includes an unstarted dispatch accepted after cross-process redelivery.
    std::size_t continued = 0;
    std::size_t started = 0;
    std::size_t completed_occurrences = 0;
};

// Host task admission. Reconcile by key.operation before retrying, and
// return the original receipt for an operation already admitted. Cooperate
// with the context deadline and cancellation without awaiting a pool peer.
using GoalDispatchSubmitter = std::function<Result<GoalDispatchSubmission>(
    const GoalRecord &, const GoalDispatchKey &, const OperationContext &)>;
// The recurring channel uses the same admission and reconciliation contract.
using RecurringGoalDispatchSubmitter = std::function<Result<GoalDispatchSubmission>(
    const RecurringPlanRecord &, const GoalOccurrenceDispatchKey &, const OperationContext &)>;

class GoalDispatchPoller final {
  public:
    [[nodiscard]] static Result<std::unique_ptr<GoalDispatchPoller>>
    start(kairo::Executor &, std::shared_ptr<SqliteGoalStore>, GoalOwner, GoalDispatchSubmitter,
          GoalDispatchPollerOptions = {}, RecurringGoalDispatchSubmitter = {});
    ~GoalDispatchPoller();
    GoalDispatchPoller(const GoalDispatchPoller &) = delete;
    GoalDispatchPoller &operator=(const GoalDispatchPoller &) = delete;

    [[nodiscard]] GoalDispatchPollerStatus status() const;
    // The external owner drains the poller before closing the store or Executor.
    [[nodiscard]] Result<void> close();

  private:
    struct State;
    explicit GoalDispatchPoller(std::shared_ptr<State> state);
    std::shared_ptr<State> state_;
};

// The provider supplies the current standing authorization for the bound owner.
// The caller binds an already-open session and keeps the Runtime and coordinator
// alive until the poller closes. Use the same trusted event store as the coordinator.
using GoalDispatchPrincipalProvider =
    std::function<Result<PrincipalContext>(const OperationContext &)>;

// Locates an existing host result in the original task stream. Empty means the
// host has no result to verify yet. Called with the original dispatch context.
using GoalCompletionSourceFinder =
    std::function<Result<std::optional<GoalDispatchCompletionSource>>(
        const GoalDispatchKey &, const GoalDispatchSubmission &, const OperationContext &)>;

using GoalOccurrenceCompletionSourceFinder =
    std::function<Result<std::optional<GoalDispatchCompletionSource>>(
        const GoalOccurrenceDispatchKey &, const GoalDispatchSubmission &,
        const OperationContext &)>;

struct CoordinatedGoalDispatchOptions final {
    std::chrono::milliseconds interval{1000};
    std::chrono::milliseconds scan_timeout{5000};
    std::size_t page_size = 32;
    bool dispatch_recurring = false;
    GoalCompletionSourceFinder find_completion_source = {};
    GoalDispatchCompletionVerifier verify_completion_source = {};
    std::shared_ptr<const CoordinatedGoalAutomaticRecovery> recover_interrupted = {};
    // The coordinator binds the Runtime epoch. Only true accepts the handoff;
    // false, errors and exceptions settle an otherwise idle attempt (DEC-303).
    // With recover_interrupted this also handles reissued tasks.
    GoalDispatchTaskStarter start_task = {};
    // Overrides start_task for initial and reissued recurring work without task history.
    RecurringGoalDispatchTaskStarter start_occurrence = {};
    // Optional pair. Missing results allow configured execution recovery to proceed.
    GoalOccurrenceCompletionSourceFinder find_occurrence_completion_source = {};
    GoalOccurrenceCompletionVerifier verify_occurrence_completion_source = {};
    // Scan only existing recurring bindings, with the configured recovery callbacks.
    bool recover_recurring_only = false;
    // Applied before pagination to both due and already submitted one-shot goals.
    std::optional<GoalKind> one_shot_kind = {};
};

[[nodiscard]] Result<std::unique_ptr<GoalDispatchPoller>>
start_coordinated_goal_dispatch(kairo::Executor &, std::shared_ptr<SqliteGoalStore>, GoalOwner,
                                MiraRuntime &, InteractionCoordinator &, SessionId,
                                std::shared_ptr<IEventStore>, GoalDispatchPrincipalProvider,
                                CoordinatedGoalDispatchOptions = {});

} // namespace mira
