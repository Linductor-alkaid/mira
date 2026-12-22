#include <mira/goal_commitment_recording.hpp>

#include "sqlite_goal_commitment.hpp"

#include <mira/content_markers.hpp>
#include <mira/json.hpp>

#include <algorithm>
#include <iterator>
#include <utility>

namespace mira {
namespace {

Error commitment_error(ErrorCode code, const char *message) {
    Error error;
    error.code = code;
    error.domain = "mira.goal_commitment.recording";
    error.safe_message = message;
    return error;
}

Result<void> check_operation(const OperationContext &operation) {
    if (operation.cancelled())
        return commitment_error(ErrorCode::Cancelled, "commitment recording cancelled");
    if (operation.expired(Timestamp::now()))
        return commitment_error(ErrorCode::DeadlineExceeded, "commitment recording expired");
    return {};
}

bool source_authorized(const GoalCommitmentBinding &binding, const OperationContext &operation,
                       const GoalCommitmentAuthorizer &authorize) {
    try {
        return authorize && authorize(binding, operation);
    } catch (...) {
        return false;
    }
}

bool valid_source(const GoalCommitmentBinding &binding, const GoalCommitmentSource &source,
                  const OperationContext &operation) {
    return !binding.runtime.is_nil() && !binding.owner.tenant.is_nil() &&
           !binding.owner.user.is_nil() && source.settlement_sequence != 0 &&
           !source.settlement_event.is_nil() && !operation.session.is_nil() &&
           !operation.task.is_nil() && !operation.operation.is_nil();
}

bool valid_quote_size(std::string_view quote) { return !quote.empty() && quote.size() <= 512; }

Result<void> check_source_access(const GoalCommitmentBinding &binding,
                                 const OperationContext &operation,
                                 const GoalCommitmentAuthorizer &authorize) {
    if (auto active = check_operation(operation); !active)
        return active.error();
    if (!source_authorized(binding, operation, authorize))
        return commitment_error(ErrorCode::PermissionDenied, "commitment source access denied");
    return check_operation(operation);
}

Result<EventEnvelope> read_evidence(const IEventStore &events, const GoalCommitmentBinding &binding,
                                    const OperationContext &operation, SessionSequence sequence,
                                    EventId id, const char *type) {
    EventSliceQuery query;
    query.session_id = operation.session;
    query.after_sequence = sequence - 1;
    query.through_sequence = sequence;
    query.limit = 1;
    query.scan_limit = 1;
    query.byte_limit = 32 * 1024; // Includes JSON escaping of the bounded answer text.
    auto page = events.read_slice(query);
    if (!page)
        return page.error();
    auto &value = page.value();
    if (value.events.size() != 1 || value.has_more || value.snapshot_through != sequence ||
        value.scanned_through != sequence)
        return commitment_error(ErrorCode::DataLoss, "commitment event page is incomplete");
    auto &event = value.events.front();
    if (event.runtime_id != binding.runtime || event.session_id != operation.session ||
        event.task_id != operation.task || event.session_sequence != sequence ||
        event.payload.type != type || event.payload.classification != EventClass::State ||
        event.event_id != id)
        return commitment_error(ErrorCode::InvalidArgument, "commitment event identity disagrees");
    return std::move(event);
}

Result<JsonValue> read_detail(const EventEnvelope &event, const OperationContext &operation) {
    auto body = parse_json(event.payload.data);
    if (!body)
        return commitment_error(ErrorCode::DataLoss, "commitment event payload is unreadable");
    const auto *task = body.value().find("task_id");
    const auto *epoch = body.value().find("task_epoch");
    auto *detail = body.value().find("detail");
    if (!task || !task->is_string() || TaskId::parse(*task->as_string()) != operation.task ||
        !epoch || !epoch->is_integer() || *epoch->as_integer() < 0 ||
        static_cast<std::uint64_t>(*epoch->as_integer()) != operation.task_epoch || !detail ||
        !detail->is_object())
        return commitment_error(ErrorCode::InvalidArgument, "commitment event frame disagrees");
    return std::move(*detail);
}

struct TerminalAnswer final {
    EventId event;
    GoalTime recorded_at;
    std::string text;
};

Result<std::optional<TerminalAnswer>> find_terminal_answer(const IEventStore &events,
                                                           const GoalCommitmentBinding &binding,
                                                           const OperationContext &operation,
                                                           const EventEnvelope &settlement,
                                                           const JsonValue &settled) {
    const auto *outcome = settled.find("outcome");
    const auto *answer = settled.find("answer_event");
    const auto *position = settled.find("answer_sequence");
    const auto *total = settled.find("total_turns");
    const auto id =
        answer && answer->is_string() ? EventId::parse(*answer->as_string()) : std::nullopt;
    if (!outcome || !outcome->is_string())
        return commitment_error(ErrorCode::DataLoss, "commitment settlement has no outcome");
    if (*outcome->as_string() != "Answered" || settled.find("incomplete_reason") ||
        (!answer && !position))
        return std::optional<TerminalAnswer>{};
    if (!id || id->is_nil() || !position || !position->is_integer() ||
        *position->as_integer() <= 0 ||
        static_cast<SessionSequence>(*position->as_integer()) >= settlement.session_sequence ||
        !total || !total->is_integer() || *total->as_integer() <= 0)
        return commitment_error(ErrorCode::InvalidArgument,
                                "commitment answer reference disagrees");

    if (auto active = check_operation(operation); !active)
        return active.error();
    const auto speech = read_evidence(events, binding, operation,
                                      static_cast<SessionSequence>(*position->as_integer()), *id,
                                      "AssistantSpeech");
    if (!speech)
        return speech.error();
    const auto detail = read_detail(speech.value(), operation);
    if (!detail)
        return detail.error();
    const auto *turn = detail.value().find("turn");
    const auto *text = detail.value().find("text");
    if (detail.value().find("text_truncated"))
        return std::optional<TerminalAnswer>{};
    if (!turn || turn->as_integer() != total->as_integer() || !text || !text->is_string() ||
        detail.value().find("tool_calls"))
        return commitment_error(ErrorCode::InvalidArgument, "commitment answer is incomplete");
    if (speech.value().timestamp_origin == EventTimestampOrigin::UnavailableLegacy ||
        speech.value().timestamp.wall > settlement.timestamp.wall)
        return commitment_error(ErrorCode::DataLoss, "commitment evidence timestamps disagree");
    return std::optional{TerminalAnswer{
        *id, std::chrono::time_point_cast<std::chrono::milliseconds>(speech.value().timestamp.wall),
        *text->as_string()}};
}

Result<TerminalAnswer> read_terminal_answer(const IEventStore &events,
                                            const GoalCommitmentBinding &binding,
                                            const GoalCommitmentSource &source,
                                            const OperationContext &operation) {
    const auto settlement = read_evidence(events, binding, operation, source.settlement_sequence,
                                          source.settlement_event, "ConversationSettled");
    if (!settlement)
        return settlement.error();
    const auto settled = read_detail(settlement.value(), operation);
    if (!settled)
        return settled.error();
    auto answer =
        find_terminal_answer(events, binding, operation, settlement.value(), settled.value());
    if (!answer)
        return answer.error();
    if (!answer.value())
        return commitment_error(ErrorCode::InvalidArgument,
                                "settlement has no complete terminal answer");
    return std::move(*answer.value());
}

struct LocatedCommitment final {
    std::size_t offset;
    const GoalCommitmentCandidate *candidate;
};

Result<std::size_t> locate_quote(std::string_view answer, std::string_view quote,
                                 std::optional<std::size_t> offset, bool require_unique) {
    const auto position = offset ? *offset : answer.find(quote);
    if (position > answer.size() || !answer.substr(position).starts_with(quote))
        return commitment_error(ErrorCode::InvalidArgument,
                                "commitment quote is outside the complete answer");
    if (require_unique && !offset && answer.find(quote, position + 1) != std::string_view::npos)
        return commitment_error(ErrorCode::InvalidArgument, "commitment quote is ambiguous");
    if (matches_content_marker(quote, default_injection_content_markers()))
        return commitment_error(ErrorCode::SafetyRejected, "commitment quote is not retainable");
    return position;
}

Result<std::vector<GoalCreationRequest>>
prepare_creations(const GoalOwner &owner, const TerminalAnswer &answer,
                  std::span<const GoalCommitmentExcerpt> excerpts) {
    if (excerpts.size() > kMaxGoalCreationBatch ||
        std::ranges::any_of(excerpts, [](const GoalCommitmentExcerpt &excerpt) {
            return !valid_quote_size(excerpt.candidate.quote);
        }))
        return commitment_error(ErrorCode::InvalidArgument, "commitment candidate is incomplete");
    std::vector<LocatedCommitment> located;
    located.reserve(excerpts.size());
    for (const auto &excerpt : excerpts) {
        const auto &candidate = excerpt.candidate;
        const auto offset =
            locate_quote(answer.text, candidate.quote, excerpt.quote_offset, excerpts.size() > 1);
        if (!offset)
            return offset.error();
        located.push_back({offset.value(), &candidate});
    }
    std::ranges::sort(located, {}, &LocatedCommitment::offset);
    std::vector<GoalCreationRequest> requests;
    requests.reserve(located.size());
    std::size_t previous_end = 0;
    for (const auto &entry : located) {
        if (entry.offset < previous_end)
            return commitment_error(ErrorCode::InvalidArgument, "commitment quotes overlap");
        const auto &candidate = *entry.candidate;
        previous_end = entry.offset + candidate.quote.size();
        requests.push_back({storage::conversation_goal_key(owner, answer.event, requests.size()),
                            {GoalKind::Commitment, candidate.quote, answer.event,
                             answer.recorded_at, candidate.due_at, candidate.expires_at}});
    }
    return requests;
}

Result<RecurringPlanDefinition> prepare_plan(const TerminalAnswer &answer,
                                             const GoalRecurringPlanCandidate &candidate) {
    if (!valid_quote_size(candidate.quote))
        return commitment_error(ErrorCode::InvalidArgument,
                                "recurring plan candidate is incomplete");
    if (auto offset = locate_quote(answer.text, candidate.quote, candidate.quote_offset, true);
        !offset)
        return offset.error();
    return RecurringPlanDefinition{candidate.quote, answer.event, candidate.first_at,
                                   candidate.interval, candidate.calendar};
}

} // namespace

Result<std::optional<DelegationOutcome>> read_delegation_outcome(SqliteGoalStore &store,
                                                                 Id128 agent, GoalOwner owner,
                                                                 OperationId operation) {
    return storage::GoalCommitmentStoreAccess::read_outcome(store, agent, owner, operation);
}

Result<DelegationSnapshot> delegation_snapshot(SqliteGoalStore &store, Id128 agent,
                                               GoalOwner owner) {
    return storage::GoalCommitmentStoreAccess::snapshot(store, agent, owner);
}

namespace {
template <class ReadAnswer>
Result<DelegationReceipt>
settle_decision(SqliteGoalStore &goals, const GoalCommitmentBinding &binding,
                const GoalCommitmentSource &source, const FollowUpDecision &decision,
                const OperationContext &operation, const GoalCommitmentAuthorizer &authorize,
                ReadAnswer read_answer) try {
    using namespace std::chrono_literals;
    const auto &state = decision.based_on;
    const bool accept = decision.choice == DelegationChoice::Accept;
    if (!valid_source(binding, source, operation) || state.agent.is_nil() ||
        state.owner != binding.owner || !valid_quote_size(decision.quote) ||
        decision.choice > DelegationChoice::Counter || decision.delay < 0s ||
        decision.interval < 0s || decision.delay > 8760h || decision.interval > 8760h ||
        (accept ? decision.delay == 0s : decision.delay != 0s || decision.interval != 0s))
        return commitment_error(ErrorCode::InvalidArgument, "invalid follow-up decision");
    if (auto access = check_source_access(binding, operation, authorize); !access)
        return access.error();
    const auto answer = read_answer();
    if (!answer)
        return answer.error();
    const auto &evidence = answer.value();
    if (auto located = locate_quote(evidence.text, decision.quote, {}, true); !located)
        return located.error();
    std::vector<GoalCreationRequest> requests;
    std::optional<RecurringPlanDefinition> plan;
    if (accept) {
        if (evidence.recorded_at > GoalTime::max() - decision.delay)
            return commitment_error(ErrorCode::DataLoss, "follow-up time is out of range");
        const auto first = evidence.recorded_at + decision.delay;
        if (decision.interval != 0s)
            plan =
                RecurringPlanDefinition{decision.quote, evidence.event, first, decision.interval};
        else
            requests.push_back({storage::conversation_goal_key(binding.owner, evidence.event, 0),
                                {GoalKind::Commitment,
                                 decision.quote,
                                 evidence.event,
                                 evidence.recorded_at,
                                 first,
                                 {}}});
    }
    if (auto access = check_source_access(binding, operation, authorize); !access)
        return access.error();
    return storage::GoalCommitmentStoreAccess::decide(goals, decision, operation.operation,
                                                      source.settlement_event, evidence.event,
                                                      std::move(requests), std::move(plan));
} catch (...) {
    return commitment_error(ErrorCode::Internal, "follow-up decision settlement failed");
}

} // namespace

Result<DelegationReceipt>
settle_follow_up_decision(SqliteGoalStore &goals, const IEventStore &events,
                          const GoalCommitmentBinding &binding, const GoalCommitmentSource &source,
                          const FollowUpDecision &decision, const OperationContext &operation,
                          const GoalCommitmentAuthorizer &authorize) {
    return settle_decision(goals, binding, source, decision, operation, authorize, [&] {
        return read_terminal_answer(events, binding, source, operation);
    });
}

Result<DelegationReceipt>
DeliveredFollowUp::settle(SqliteGoalStore &goals, const GoalCommitmentBinding &binding,
                          const GoalCommitmentSource &source, const FollowUpDecision &decision,
                          const OperationContext &operation,
                          const GoalCommitmentAuthorizer &authorize, EventId answer,
                          GoalTime recorded_at, std::string_view text) {
    return settle_decision(
        goals, binding, source, decision, operation, authorize, [&]() -> Result<TerminalAnswer> {
            if (answer.is_nil() || answer == source.settlement_event || recorded_at <= GoalTime{})
                return commitment_error(ErrorCode::InvalidArgument,
                                        "invalid product reply evidence");
            return TerminalAnswer{answer, recorded_at, std::string(text)};
        });
}

Result<GoalCreationReceipt> record_conversation_commitment(
    SqliteGoalStore &goals, const IEventStore &events, const GoalCommitmentBinding &binding,
    const GoalCommitmentSource &source, const GoalCommitmentCandidate &candidate,
    const OperationContext &operation, const GoalCommitmentAuthorizer &authorize) {
    const GoalCommitmentExcerpt excerpt{candidate};
    auto result = record_conversation_commitments(goals, events, binding, source,
                                                  std::span{&excerpt, 1}, operation, authorize);
    if (!result)
        return result.error();
    return std::move(result.value().front());
}

Result<std::vector<GoalCreationReceipt>> record_conversation_commitments(
    SqliteGoalStore &goals, const IEventStore &events, const GoalCommitmentBinding &binding,
    const GoalCommitmentSource &source, std::span<const GoalCommitmentExcerpt> excerpts,
    const OperationContext &operation, const GoalCommitmentAuthorizer &authorize) {
    if (!valid_source(binding, source, operation) || excerpts.empty() ||
        excerpts.size() > kMaxGoalCreationBatch ||
        std::ranges::any_of(excerpts, [](const GoalCommitmentExcerpt &excerpt) {
            return !valid_quote_size(excerpt.candidate.quote);
        }))
        return commitment_error(ErrorCode::InvalidArgument, "commitment candidate is incomplete");

    try {
        if (auto access = check_source_access(binding, operation, authorize); !access)
            return access.error();
        const auto answer = read_terminal_answer(events, binding, source, operation);
        if (!answer)
            return answer.error();
        auto requests = prepare_creations(binding.owner, answer.value(), excerpts);
        if (!requests)
            return requests.error();

        if (auto access = check_source_access(binding, operation, authorize); !access)
            return access.error();
        return goals.create_batch_with_receipts(std::move(requests).value());
    } catch (...) {
        return commitment_error(ErrorCode::Internal, "commitment recording operation failed");
    }
}

Result<RecurringPlanCreationReceipt> record_conversation_recurring_plan(
    SqliteGoalStore &goals, const IEventStore &events, const GoalCommitmentBinding &binding,
    const GoalCommitmentSource &source, const GoalRecurringPlanCandidate &candidate,
    const OperationContext &operation, const GoalCommitmentAuthorizer &authorize) {
    if (!valid_source(binding, source, operation) || !valid_quote_size(candidate.quote))
        return commitment_error(ErrorCode::InvalidArgument,
                                "recurring plan candidate is incomplete");

    try {
        if (auto access = check_source_access(binding, operation, authorize); !access)
            return access.error();
        const auto answer = read_terminal_answer(events, binding, source, operation);
        if (!answer)
            return answer.error();
        auto definition = prepare_plan(answer.value(), candidate);
        if (!definition)
            return definition.error();
        const auto key = storage::conversation_plan_key(binding.owner, answer.value().event);
        if (auto access = check_source_access(binding, operation, authorize); !access)
            return access.error();
        return goals.create_plan_with_receipt(key, std::move(definition).value());
    } catch (...) {
        return commitment_error(ErrorCode::Internal, "recurring plan recording operation failed");
    }
}


} // namespace mira
