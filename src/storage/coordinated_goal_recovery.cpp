#include "coordinated_goal_admission.hpp"

#include <mira/coordinated_goal_recovery.hpp>

#include <mira/interaction_coordinator.hpp>

#include <algorithm>
#include <limits>
#include <utility>

namespace mira {
namespace {
Error recovery_error(ErrorCode code, const char *message) {
    Error error;
    error.code = code;
    error.domain = "mira.coordinated_goal_recovery";
    error.safe_message = message;
    return error;
}

Result<void> active(const OperationContext &operation) {
    if (operation.cancelled())
        return recovery_error(ErrorCode::Cancelled, "goal recovery was cancelled");
    if (operation.expired(Timestamp::now()))
        return recovery_error(ErrorCode::DeadlineExceeded, "goal recovery expired");
    return {};
}

Result<GoalDispatchReceipt> current_dispatch(const CoordinatedGoalRecoveryHost &host,
                                             const GoalDispatchKey &key) {
    const auto goal = host.goals.read(key.goal);
    if (!goal)
        return goal.error();
    if (!goal.value() || goal.value()->revision != key.revision ||
        goal.value()->state != GoalState::Pending || !goal.value()->definition ||
        (goal.value()->definition->expires_at &&
         *goal.value()->definition->expires_at <= Timestamp::now().wall))
        return recovery_error(ErrorCode::InvalidState, "goal is outside its recovery window");
    const auto dispatch = host.goals.read_dispatch(key.goal);
    if (!dispatch)
        return dispatch.error();
    if (!dispatch.value() || dispatch.value()->key != key || !dispatch.value()->submission)
        return recovery_error(ErrorCode::InvalidState, "goal recovery needs a submitted dispatch");
    return *dispatch.value();
}

Result<GoalOccurrenceDispatchReceipt> current_occurrence(const CoordinatedGoalRecoveryHost &host,
                                                         const GoalOccurrenceDispatchKey &key) {
    const auto plan = host.goals.read_plan(key.occurrence.plan);
    if (!plan)
        return plan.error();
    if (!plan.value() || plan.value()->revision != key.occurrence.plan_revision ||
        plan.value()->state != RecurringPlanState::Active)
        return recovery_error(ErrorCode::InvalidState, "occurrence is outside its recovery window");
    const auto dispatch = host.goals.read_occurrence_dispatch(key.occurrence);
    if (!dispatch)
        return dispatch.error();
    if (!dispatch.value() || dispatch.value()->key != key || !dispatch.value()->submission)
        return recovery_error(ErrorCode::InvalidState,
                              "occurrence recovery needs a submitted dispatch");
    return *dispatch.value();
}

Result<PrincipalContext> recovery_principal(const GoalOwner &owner,
                                            const GoalDispatchPrincipalProvider &authorize,
                                            const OperationContext &operation) {
    if (auto ready = active(operation); !ready)
        return ready.error();
    auto principal = authorize(operation);
    if (!principal)
        return principal.error();
    if (principal.value().tenant_id != owner.tenant || principal.value().user_id != owner.user)
        return recovery_error(ErrorCode::PermissionDenied, "goal recovery owner disagrees");
    return principal;
}

Result<void> confirm_recovery(const CoordinatedGoalRecoveryHost &host, const GoalOwner &owner,
                              OperationId dispatch_operation,
                              const GoalDispatchSubmission &submission,
                              const GoalDispatchPrincipalProvider &authorize,
                              const OperationContext &operation) {
    const auto principal = recovery_principal(owner, authorize, operation);
    if (!principal)
        return principal.error();
    const auto admission =
        host.coordinator.lookup_task_admission(principal.value(), dispatch_operation, operation);
    if (!admission)
        return admission.error();
    if (!admission.value() || admission.value()->session != submission.session ||
        admission.value()->task != submission.task ||
        std::chrono::floor<std::chrono::milliseconds>(admission.value()->admitted_at) !=
            submission.submitted_at)
        return recovery_error(ErrorCode::InvalidState,
                              "goal recovery needs the original admission");
    const auto live = host.runtime.task_snapshot(submission.task);
    if (live)
        return recovery_error(ErrorCode::InvalidState, "goal task is still present in Runtime");
    if (live.error().code != ErrorCode::NotFound)
        return live.error();
    EventSliceQuery query;
    query.session_id = submission.session;
    query.task_id = submission.task;
    query.event_type = kVerifiedTaskCompletionEvent;
    query.limit = 1;
    query.scan_limit = 4096;
    query.byte_limit = 1024;
    const auto page = host.events.read_slice(query);
    if (!page)
        return page.error();
    if (!page.value().events.empty())
        return recovery_error(ErrorCode::InvalidState, "goal task already has completion evidence");
    if (page.value().has_more)
        return recovery_error(ErrorCode::ResourceExhausted,
                              "goal completion search exceeds its bound");
    return active(operation);
}

Result<void> confirm_recovery(const CoordinatedGoalRecoveryHost &host,
                              const GoalDispatchReceipt &dispatch,
                              const GoalDispatchPrincipalProvider &authorize,
                              const OperationContext &operation) {
    return confirm_recovery(host, dispatch.key.goal.owner, dispatch.key.operation,
                            *dispatch.submission, authorize, operation);
}

template <typename Dispatch, typename ReadDispatch>
Result<void> confirm_current_dispatch(const CoordinatedGoalRecoveryHost &host,
                                      const Dispatch &dispatch, const GoalOwner &owner,
                                      const ReadDispatch &read_dispatch,
                                      const GoalDispatchPrincipalProvider &authorize,
                                      const OperationContext &operation) {
    const auto current = read_dispatch();
    if (!current)
        return current.error();
    if (current.value() != dispatch)
        return recovery_error(ErrorCode::InvalidState, "goal dispatch changed during recovery");
    return confirm_recovery(host, owner, dispatch.key.operation, *dispatch.submission, authorize,
                            operation);
}

Result<void> confirm_current_dispatch(const CoordinatedGoalRecoveryHost &host,
                                      const GoalDispatchReceipt &dispatch,
                                      const GoalDispatchPrincipalProvider &authorize,
                                      const OperationContext &operation) {
    return confirm_current_dispatch(
        host, dispatch, dispatch.key.goal.owner,
        [&] { return current_dispatch(host, dispatch.key); }, authorize, operation);
}

bool same_projection(const RecoveryOutcome &first, const RecoveryOutcome &second) {
    return first.durable_sequence == second.durable_sequence && second.stats.malformed == 0 &&
           first.checkpoint && second.checkpoint &&
           first.checkpoint->projection_digest() == second.checkpoint->projection_digest();
}

Result<SessionSequence> append_recovery_event(IEventStore &events, RuntimeId runtime_id,
                                              const OperationContext &operation,
                                              SessionSequence previous, const char *type,
                                              JsonValue::Object payload) {
    if (auto ready = active(operation); !ready)
        return ready.error();
    if (previous >= static_cast<SessionSequence>(std::numeric_limits<std::int64_t>::max()))
        return recovery_error(ErrorCode::ResourceExhausted,
                              "goal recovery sequence exceeds its bound");
    payload.emplace_back("expected_through_event_sequence", static_cast<std::int64_t>(previous));
    const AppendRequest request{
        EventId::generate(),
        runtime_id,
        operation.session,
        operation.task,
        {type, to_json_string(JsonValue(std::move(payload))), EventClass::Critical},
        0,
        Durability::ProcessCrash};
    const auto receipt = events.append(request);
    if (!receipt)
        return receipt.error();
    if (receipt.value().event_id != request.event_id ||
        receipt.value().session_sequence <= previous || !receipt.value().task_sequence ||
        *receipt.value().task_sequence == 0 || receipt.value().achieved < Durability::ProcessCrash)
        return recovery_error(ErrorCode::DataLoss,
                              "goal recovery event was not durably acknowledged");
    return receipt.value().session_sequence;
}
template <typename Report, typename ReadDispatch>
Result<Report> evaluate_recovery(const CoordinatedGoalRecoveryHost &host, const GoalOwner &owner,
                                 OperationId dispatch_operation, ReadDispatch read_dispatch,
                                 const GoalDispatchPrincipalProvider &authorize,
                                 const OperationContext &operation, RecoveryPolicy policy) try {
    if (!authorize || !operation.deadline)
        return recovery_error(ErrorCode::InvalidArgument,
                              "goal recovery needs authorization and a deadline");
    if (auto ready = active(operation); !ready)
        return ready.error();
    auto dispatch = read_dispatch();
    if (!dispatch)
        return dispatch.error();
    const auto submission = *dispatch.value().submission;
    auto read = operation;
    read.session = submission.session;
    read.task = submission.task;
    read.operation = dispatch_operation;
    if (auto confirmed =
            confirm_recovery(host, owner, dispatch_operation, submission, authorize, read);
        !confirmed)
        return confirmed.error();

    RecoveryPlanner planner(host.events, host.checkpoints, policy);
    auto planned = planner.plan(read.task, read.session, Timestamp::now(), read);
    if (!planned)
        return planned.error();
    if (planned.value().stats.malformed != 0)
        return recovery_error(ErrorCode::DataLoss, "goal recovery history is malformed");
    Report report{std::move(dispatch).value(), std::move(planned).value(), {}};
    if (report.recovery.action != RecoveryAction::NoState &&
        report.recovery.action != RecoveryAction::AlreadyTerminal) {
        read.task_epoch = report.recovery.task_epoch;
        auto observation_context = read;
        observation_context.operation = OperationId::generate();
        observation_context.started_at = Timestamp::now();
        ObservationRequest request;
        request.mode = ObservationMode::Verification;
        request.required = host.verification_components;
        request.max_age = std::chrono::milliseconds{0};
        auto observed = host.environment.observe(request, observation_context);
        if (auto ready = active(read); !ready)
            return ready.error();
        if (!observed)
            return observed.error();
        if (observed.value().id.is_nil())
            return recovery_error(ErrorCode::DataLoss, "goal recovery observation has no identity");
        const auto current = planner.plan(read.task, read.session, Timestamp::now(), read);
        if (!current)
            return current.error();
        if (!same_projection(report.recovery, current.value()))
            return recovery_error(ErrorCode::InvalidState, "goal task changed during observation");
        report.observation = std::move(observed).value();
    }
    if (auto confirmed =
            confirm_current_dispatch(host, report.dispatch, owner, read_dispatch, authorize, read);
        !confirmed)
        return confirmed.error();
    return report;
} catch (...) {
    return recovery_error(ErrorCode::Internal, "goal recovery evaluation failed");
}

template <typename Report, typename ReadDispatch, typename Verifier>
Result<Report> verify_recovery(const CoordinatedGoalRecoveryHost &host, RuntimeId runtime_id,
                               const GoalOwner &owner, OperationId dispatch_operation,
                               const ReadDispatch &read_dispatch,
                               const GoalDispatchPrincipalProvider &authorize,
                               const Verifier &verify, const OperationContext &operation,
                               RecoveryPolicy policy) try {
    if (runtime_id.is_nil() || !verify)
        return recovery_error(ErrorCode::InvalidArgument,
                              "goal recovery needs a verifier and writer ID");
    auto evaluation = evaluate_recovery<Report>(host, owner, dispatch_operation, read_dispatch,
                                                authorize, operation, policy);
    if (!evaluation)
        return evaluation.error();
    auto report = std::move(evaluation).value();
    if (!report.observation || !report.recovery.checkpoint ||
        (!report.recovery.checkpoint->verification_pending &&
         report.recovery.pending_side_effects.empty()))
        return report;

    const auto &submission = *report.dispatch.submission;
    auto context = operation;
    context.operation = dispatch_operation;
    context.session = submission.session;
    context.task = submission.task;
    context.task_epoch = report.recovery.task_epoch;
    if (auto ready = active(context); !ready)
        return ready.error();
    const auto verified = verify(report, context);
    if (auto ready = active(context); !ready)
        return ready.error();
    if (!verified)
        return verified.error();
    if (auto confirmed = confirm_current_dispatch(host, report.dispatch, owner, read_dispatch,
                                                  authorize, context);
        !confirmed)
        return confirmed.error();
    RecoveryPlanner planner(host.events, host.checkpoints, policy);
    const auto plan = [&] {
        return planner.plan(context.task, context.session, Timestamp::now(), context);
    };
    const auto current = plan();
    if (!current)
        return current.error();
    if (!same_projection(report.recovery, current.value()))
        return recovery_error(ErrorCode::InvalidState, "goal task changed during verification");
    if (!verified.value())
        return report;

    const auto &observation = *report.observation;
    JsonValue::Object metadata{{"observation_id", observation.id.to_string()},
                               {"environment_epoch", observation.environment_epoch}};
    if (observation.screen) {
        metadata.emplace_back("artifact_id",
                              observation.screen->value.payload_artifact.to_string());
        metadata.emplace_back("artifact_digest",
                              observation.screen->value.payload_digest.to_string());
    }
    const auto digest = digest_string(to_json_string(JsonValue(metadata)));
    metadata.emplace_back("digest", digest.to_string());
    metadata.emplace_back("schema", "mira.interaction.recovery-observation.v1");
    const auto observed =
        append_recovery_event(host.events, runtime_id, context, report.recovery.durable_sequence,
                              "RecoveryObservationRecorded", std::move(metadata));
    if (!observed)
        return observed.error();
    const auto with_observation = plan();
    if (!with_observation)
        return with_observation.error();
    const auto &projection = with_observation.value();
    if (projection.durable_sequence != observed.value() || projection.stats.malformed != 0 ||
        !projection.checkpoint || !projection.checkpoint->current_observation)
        return recovery_error(ErrorCode::InvalidState, "goal recovery observation was overtaken");
    const auto &reference = *projection.checkpoint->current_observation;
    if (reference.observation_id != observation.id || reference.digest != digest ||
        reference.sequence != observed.value())
        return recovery_error(ErrorCode::InvalidState, "goal recovery observation was overtaken");
    if (auto confirmed = confirm_current_dispatch(host, report.dispatch, owner, read_dispatch,
                                                  authorize, context);
        !confirmed)
        return confirmed.error();

    JsonValue::Array resolved;
    for (const auto &effect : report.recovery.pending_side_effects)
        resolved.emplace_back(effect.action_id.to_string());
    const auto witness = append_recovery_event(
        host.events, runtime_id, context, observed.value(), "RecoveryVerificationResult",
        {{"schema", "mira.interaction.recovery-verification.v1"},
         {"verdict", "satisfied"},
         {"observation_id", observation.id.to_string()},
         {"observation_digest", digest.to_string()},
         {"resolved_actions", std::move(resolved)},
         {"source", "mira.coordinated_goal_recovery.v1"}});
    if (!witness)
        return witness.error();
    auto settled = plan();
    if (!settled)
        return settled.error();
    if (settled.value().durable_sequence != witness.value() ||
        settled.value().stats.malformed != 0 || !settled.value().checkpoint ||
        settled.value().checkpoint->recovery_verification_sequence != witness.value() ||
        settled.value().checkpoint->verification_pending ||
        !settled.value().pending_side_effects.empty())
        return recovery_error(ErrorCode::InvalidState, "goal recovery verification was overtaken");
    if (auto confirmed = confirm_current_dispatch(host, report.dispatch, owner, read_dispatch,
                                                  authorize, context);
        !confirmed)
        return confirmed.error();
    report.recovery = std::move(settled).value();
    return report;
} catch (...) {
    return recovery_error(ErrorCode::Internal, "goal recovery verification failed");
}

} // namespace

Result<CoordinatedGoalRecoveryReport>
evaluate_coordinated_goal_recovery(const CoordinatedGoalRecoveryHost &host,
                                   const GoalDispatchKey &key,
                                   const GoalDispatchPrincipalProvider &authorize,
                                   const OperationContext &operation, RecoveryPolicy policy) {
    return evaluate_recovery<CoordinatedGoalRecoveryReport>(
        host, key.goal.owner, key.operation, [&] { return current_dispatch(host, key); }, authorize,
        operation, policy);
}

Result<CoordinatedOccurrenceRecoveryReport>
evaluate_coordinated_occurrence_recovery(const CoordinatedGoalRecoveryHost &host,
                                         const GoalOccurrenceDispatchKey &key,
                                         const GoalDispatchPrincipalProvider &authorize,
                                         const OperationContext &operation, RecoveryPolicy policy) {
    return evaluate_recovery<CoordinatedOccurrenceRecoveryReport>(
        host, key.occurrence.plan.owner, key.operation,
        [&] { return current_occurrence(host, key); }, authorize, operation, policy);
}

Result<CoordinatedGoalRecoveryReport> verify_coordinated_goal_recovery(
    const CoordinatedGoalRecoveryHost &host, RuntimeId runtime_id, const GoalDispatchKey &key,
    const GoalDispatchPrincipalProvider &authorize, const CoordinatedGoalRecoveryVerifier &verify,
    const OperationContext &operation, RecoveryPolicy policy) {
    return verify_recovery<CoordinatedGoalRecoveryReport>(
        host, runtime_id, key.goal.owner, key.operation,
        [&] { return current_dispatch(host, key); }, authorize, verify, operation, policy);
}

Result<CoordinatedOccurrenceRecoveryReport>
verify_coordinated_occurrence_recovery(const CoordinatedGoalRecoveryHost &host,
                                       RuntimeId runtime_id, const GoalOccurrenceDispatchKey &key,
                                       const GoalDispatchPrincipalProvider &authorize,
                                       const CoordinatedOccurrenceRecoveryVerifier &verify,
                                       const OperationContext &operation, RecoveryPolicy policy) {
    return verify_recovery<CoordinatedOccurrenceRecoveryReport>(
        host, runtime_id, key.occurrence.plan.owner, key.operation,
        [&] { return current_occurrence(host, key); }, authorize, verify, operation, policy);
}

bool storage::has_current_verification(const RecoveryOutcome &outcome) {
    return outcome.action == RecoveryAction::ResumeObserving && outcome.checkpoint &&
           outcome.pending_side_effects.empty() && !outcome.checkpoint->verification_pending &&
           outcome.checkpoint->recovery_verification_sequence != 0 &&
           outcome.checkpoint->recovery_verification_sequence == outcome.durable_sequence;
}

namespace {

OperationContext successor_context(std::string_view domain, OperationId previous, SessionId target,
                                   OperationContext operation) {
    operation.operation = storage::goal_successor_operation(domain, previous, target);
    operation.session = target;
    operation.task = {};
    operation.task_epoch = 0;
    return operation;
}

template <typename ReadTitle>
Result<GoalDispatchSubmission>
admit_successor(const CoordinatedGoalRecoveryHost &host, const GoalOwner &owner,
                const GoalDispatchPrincipalProvider &authorize, const OperationContext &next,
                std::vector<std::string> constraints, const ReadTitle &read_title) {
    const auto principal = recovery_principal(owner, authorize, next);
    if (!principal)
        return principal.error();
    const auto session = host.runtime.session_snapshot(next.session);
    if (!session)
        return session.error();
    if (session.value().principal.tenant_id != owner.tenant ||
        session.value().principal.user_id != owner.user)
        return recovery_error(ErrorCode::PermissionDenied,
                              "goal continuation session owner disagrees");
    if (session.value().state != SessionState::Autonomous)
        return recovery_error(ErrorCode::InvalidState,
                              "goal continuation session is not autonomous");

    const auto existing =
        host.coordinator.lookup_task_admission(principal.value(), next.operation, next);
    if (!existing)
        return existing.error();
    if (existing.value()) {
        const auto &admission = *existing.value();
        if (admission.session != next.session)
            return recovery_error(ErrorCode::InvalidState, "goal continuation admission disagrees");
        return GoalDispatchSubmission{
            admission.session, admission.task,
            std::chrono::floor<std::chrono::milliseconds>(admission.admitted_at)};
    }
    auto title = read_title();
    if (!title)
        return title.error();
    return storage::submit_coordinated_goal_task(
        host.runtime, host.coordinator, next.session, principal.value(),
        {std::move(title).value(), std::move(constraints), next.operation}, next);
}

Result<GoalDispatchSubmission> admit_successor(const CoordinatedGoalRecoveryHost &host,
                                               const GoalDispatchKey &key,
                                               const GoalDispatchPrincipalProvider &authorize,
                                               const OperationContext &next,
                                               std::vector<std::string> constraints) {
    return admit_successor(
        host, key.goal.owner, authorize, next, std::move(constraints),
        [&]() -> Result<std::string> {
            const auto goal = host.goals.read(key.goal);
            if (!goal)
                return goal.error();
            if (!goal.value() || goal.value()->revision != key.revision ||
                goal.value()->state != GoalState::Pending || !goal.value()->definition)
                return recovery_error(ErrorCode::InvalidState, "goal changed before continuation");
            return goal.value()->definition->title;
        });
}

std::vector<std::string> continuation_constraints(const TaskCheckpoint &checkpoint) {
    std::vector<std::string> constraints;
    constraints.reserve(checkpoint.constraints.size());
    for (const auto &constraint : checkpoint.constraints)
        constraints.push_back(constraint.requirement);
    return constraints;
}

Result<std::optional<CoordinatedGoalContinuation>>
continue_goal(const CoordinatedGoalRecoveryHost &host, const GoalDispatchKey &key, SessionId target,
              const GoalDispatchPrincipalProvider &authorize, const OperationContext &operation,
              RecoveryPolicy policy, bool redeliver) try {
    if (target.is_nil() || !authorize || !operation.deadline)
        return recovery_error(ErrorCode::InvalidArgument,
                              "goal continuation needs a session, authorization and deadline");
    if (auto ready = active(operation); !ready)
        return ready.error();
    const auto dispatch = current_dispatch(host, key);
    if (!dispatch)
        return dispatch.error();
    const auto &original = *dispatch.value().submission;
    const auto &reference = dispatch.value().continuation_source;
    if (redeliver && !reference)
        return std::optional<CoordinatedGoalContinuation>{};
    auto source = operation;
    source.operation = key.operation;
    source.session = original.session;
    source.task = original.task;
    if (auto confirmed = confirm_recovery(host, dispatch.value(), authorize, source); !confirmed)
        return confirmed.error();
    auto checkpoint_context = source;
    if (redeliver) {
        const auto history = storage::has_goal_task_history(host.events, original);
        if (!history)
            return history.error();
        if (history.value())
            return std::optional<CoordinatedGoalContinuation>{};
        checkpoint_context.session = reference->session;
        checkpoint_context.task = reference->task;
    }

    RecoveryPlanner planner(host.events, host.checkpoints, policy);
    const auto plan_source = [&] {
        return planner.plan(checkpoint_context.task, checkpoint_context.session, Timestamp::now(),
                            checkpoint_context);
    };
    auto recovered = plan_source();
    if (!recovered)
        return recovered.error();
    const auto &outcome = recovered.value();
    if (outcome.stats.malformed != 0)
        return recovery_error(ErrorCode::DataLoss, "goal continuation history is malformed");
    if (!storage::has_current_verification(outcome) ||
        (redeliver && reference->verification_sequence != outcome.durable_sequence))
        return recovery_error(ErrorCode::InvalidState,
                              "goal continuation needs current verification");

    const auto next =
        successor_context("mira.goal.continuation.v1:", key.operation, target, operation);
    const auto submission =
        admit_successor(host, key, authorize, next, continuation_constraints(*outcome.checkpoint));
    if (!submission)
        return submission.error();
    if (auto confirmed = confirm_current_dispatch(host, dispatch.value(), authorize, source);
        !confirmed)
        return confirmed.error();
    if (redeliver) {
        const auto history = storage::has_goal_task_history(host.events, original);
        if (!history)
            return history.error();
        if (history.value())
            return recovery_error(ErrorCode::InvalidState, "goal task started during redelivery");
    }
    const auto current = plan_source();
    if (!current)
        return current.error();
    if (!same_projection(outcome, current.value()))
        return recovery_error(ErrorCode::InvalidState, "goal task changed during continuation");
    if (auto ready = active(operation); !ready)
        return ready.error();
    auto continued = host.goals.record_dispatch_continuation(
        dispatch.value(), next.operation, submission.value(),
        GoalContinuationSource{checkpoint_context.session, checkpoint_context.task,
                               outcome.durable_sequence});
    if (!continued)
        return continued.error();
    return std::optional{CoordinatedGoalContinuation{std::move(continued).value(),
                                                     std::move(*recovered.value().checkpoint)}};
} catch (...) {
    return recovery_error(ErrorCode::Internal, "goal continuation failed");
}

} // namespace

Result<CoordinatedGoalContinuation>
continue_coordinated_goal_recovery(const CoordinatedGoalRecoveryHost &host,
                                   const GoalDispatchKey &key, SessionId target,
                                   const GoalDispatchPrincipalProvider &authorize,
                                   const OperationContext &operation, RecoveryPolicy policy) {
    auto continued = continue_goal(host, key, target, authorize, operation, policy, false);
    if (!continued)
        return continued.error();
    return std::move(*continued.value());
}

namespace {
Result<std::optional<CoordinatedOccurrenceContinuation>>
continue_occurrence(const CoordinatedGoalRecoveryHost &host, const GoalOccurrenceDispatchKey &key,
                    SessionId target, const GoalDispatchPrincipalProvider &authorize,
                    const OperationContext &operation, RecoveryPolicy policy, bool redeliver) try {
    if (target.is_nil() || !authorize || !operation.deadline)
        return recovery_error(
            ErrorCode::InvalidArgument,
            "occurrence continuation needs a session, authorization and deadline");
    if (auto ready = active(operation); !ready)
        return ready.error();
    const auto read_dispatch = [&] { return current_occurrence(host, key); };
    const auto dispatch = read_dispatch();
    if (!dispatch)
        return dispatch.error();
    const auto &original = *dispatch.value().submission;
    const auto &reference = dispatch.value().continuation_source;
    if (redeliver && (!reference || original.session == target))
        return std::optional<CoordinatedOccurrenceContinuation>{};
    const auto &owner = key.occurrence.plan.owner;
    auto source = operation;
    source.operation = key.operation;
    source.session = original.session;
    source.task = original.task;
    if (auto confirmed = confirm_recovery(host, owner, key.operation, original, authorize, source);
        !confirmed)
        return confirmed.error();

    auto checkpoint_context = source;
    if (redeliver) {
        const auto history = storage::has_goal_task_history(host.events, original);
        if (!history)
            return history.error();
        if (history.value())
            return std::optional<CoordinatedOccurrenceContinuation>{};
        checkpoint_context.session = reference->session;
        checkpoint_context.task = reference->task;
    }

    RecoveryPlanner planner(host.events, host.checkpoints, policy);
    const auto plan_source = [&] {
        return planner.plan(checkpoint_context.task, checkpoint_context.session, Timestamp::now(),
                            checkpoint_context);
    };
    auto recovered = plan_source();
    if (!recovered)
        return recovered.error();
    const auto &outcome = recovered.value();
    if (outcome.stats.malformed != 0)
        return recovery_error(ErrorCode::DataLoss, "occurrence continuation history is malformed");
    if (!storage::has_current_verification(outcome) ||
        (redeliver && reference->verification_sequence != outcome.durable_sequence))
        return recovery_error(ErrorCode::InvalidState,
                              "occurrence continuation needs current verification");

    const auto next = successor_context("mira.goal.occurrence.continuation.v1:", key.operation,
                                        target, operation);
    const auto admitted = admit_successor(
        host, owner, authorize, next, continuation_constraints(*outcome.checkpoint),
        [&]() -> Result<std::string> {
            const auto plan = host.goals.read_plan(key.occurrence.plan);
            if (!plan)
                return plan.error();
            if (!plan.value() || plan.value()->revision != key.occurrence.plan_revision ||
                plan.value()->state != RecurringPlanState::Active || !plan.value()->definition)
                return recovery_error(ErrorCode::InvalidState, "plan changed before continuation");
            return plan.value()->definition->title;
        });
    if (!admitted)
        return admitted.error();
    if (auto confirmed = confirm_current_dispatch(host, dispatch.value(), owner, read_dispatch,
                                                  authorize, source);
        !confirmed)
        return confirmed.error();
    if (redeliver) {
        const auto history = storage::has_goal_task_history(host.events, original);
        if (!history)
            return history.error();
        if (history.value())
            return recovery_error(ErrorCode::InvalidState, "occurrence started during redelivery");
    }
    const auto current = plan_source();
    if (!current)
        return current.error();
    if (!same_projection(outcome, current.value()))
        return recovery_error(ErrorCode::InvalidState,
                              "occurrence task changed during continuation");
    if (auto ready = active(operation); !ready)
        return ready.error();
    auto saved =
        redeliver
            ? host.goals.redeliver_occurrence_continuation(dispatch.value(), next.operation,
                                                           admitted.value())
            : host.goals.record_occurrence_continuation(dispatch.value(), next.operation,
                                                        admitted.value(), outcome.durable_sequence);
    if (!saved)
        return saved.error();
    return std::optional{CoordinatedOccurrenceContinuation{
        std::move(saved).value(), std::move(*recovered.value().checkpoint)}};
} catch (...) {
    return recovery_error(ErrorCode::Internal, "occurrence continuation failed");
}

} // namespace

Result<CoordinatedOccurrenceContinuation>
continue_coordinated_occurrence_recovery(const CoordinatedGoalRecoveryHost &host,
                                         const GoalOccurrenceDispatchKey &key, SessionId target,
                                         const GoalDispatchPrincipalProvider &authorize,
                                         const OperationContext &operation, RecoveryPolicy policy) {
    auto continued = continue_occurrence(host, key, target, authorize, operation, policy, false);
    if (!continued)
        return continued.error();
    return std::move(*continued.value());
}

Result<std::optional<CoordinatedOccurrenceContinuation>>
storage::redeliver_unstarted_occurrence(const CoordinatedGoalRecoveryHost &host,
                                        const GoalOccurrenceDispatchKey &key, SessionId target,
                                        const GoalDispatchPrincipalProvider &authorize,
                                        const OperationContext &operation, RecoveryPolicy policy) {
    return continue_occurrence(host, key, target, authorize, operation, policy, true);
}

Result<std::optional<CoordinatedGoalContinuation>>
storage::redeliver_unstarted_goal(const CoordinatedGoalRecoveryHost &host,
                                  const GoalDispatchKey &key, SessionId target,
                                  const GoalDispatchPrincipalProvider &authorize,
                                  const OperationContext &operation, RecoveryPolicy policy) {
    return continue_goal(host, key, target, authorize, operation, policy, true);
}

OperationId storage::goal_successor_operation(std::string_view domain, OperationId source,
                                              SessionId target) {
    const auto digest =
        digest_string(std::string(domain) + source.to_string() + ':' + target.to_string());
    Id128::Bytes bytes{};
    std::copy_n(digest.bytes.begin(), bytes.size(), bytes.begin());
    return OperationId{Id128{bytes}};
}

Result<bool> storage::has_goal_task_history(IEventStore &events,
                                            const GoalDispatchSubmission &submission) {
    EventSliceQuery query;
    query.session_id = submission.session;
    query.task_id = submission.task;
    query.limit = 1;
    query.scan_limit = 4096;
    const auto page = events.read_slice(query);
    if (!page)
        return page.error();
    if (!page.value().events.empty())
        return true;
    if (page.value().has_more)
        return recovery_error(ErrorCode::ResourceExhausted,
                              "goal history search exceeds its bound");
    return false;
}

Result<std::optional<GoalDispatchReceipt>> storage::redeliver_unstarted_dispatch(
    const CoordinatedGoalRecoveryHost &host, const GoalDispatchKey &key, SessionId target,
    const GoalDispatchPrincipalProvider &authorize, const OperationContext &operation,
    const GoalEvaluationRestartCheck &can_restart) try {
    const auto dispatch = current_dispatch(host, key);
    if (!dispatch)
        return dispatch.error();
    const auto &original = *dispatch.value().submission;
    if (dispatch.value().continuation_source || original.session == target)
        return std::optional<GoalDispatchReceipt>{};
    if (auto confirmed = confirm_recovery(host, dispatch.value(), authorize, operation); !confirmed)
        return confirmed.error();
    const auto safe_to_restart = [&]() -> Result<bool> {
        const auto history = storage::has_goal_task_history(host.events, original);
        if (!history)
            return history.error();
        if (!history.value())
            return true;
        if (can_restart)
            return can_restart(dispatch.value(), operation);
        return false;
    };
    const auto eligible = safe_to_restart();
    if (!eligible)
        return eligible.error();
    if (!eligible.value())
        return std::optional<GoalDispatchReceipt>{};

    const auto next =
        successor_context("mira.goal.redelivery.v1:", key.operation, target, operation);
    const auto submission = admit_successor(host, key, authorize, next, {});
    if (!submission)
        return submission.error();
    if (auto confirmed = confirm_current_dispatch(host, dispatch.value(), authorize, operation);
        !confirmed)
        return confirmed.error();
    const auto latest = safe_to_restart();
    if (!latest)
        return latest.error();
    if (!latest.value())
        return recovery_error(ErrorCode::InvalidState, "goal task changed during redelivery");
    if (auto ready = active(operation); !ready)
        return ready.error();
    auto updated = host.goals.record_dispatch_continuation(dispatch.value(), next.operation,
                                                           submission.value());
    if (!updated)
        return updated.error();
    return std::optional{std::move(updated).value()};
} catch (...) {
    return recovery_error(ErrorCode::Internal, "goal redelivery failed");
}

} // namespace mira
