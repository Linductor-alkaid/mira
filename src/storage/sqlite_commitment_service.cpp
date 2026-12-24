#include <mira/sqlite_commitment_service.hpp>
#include <mira/environment.hpp>

#include <chrono>
#include <utility>

namespace mira {
namespace {

Error commitment_error(ErrorCode code, std::string message) {
    Error error;
    error.code = code;
    error.domain = "mira.commitment.service";
    error.safe_message = std::move(message);
    return error;
}

Result<void> check_context(const OperationContext &context) {
    const auto now = Timestamp::now();
    if (context.cancelled())
        return commitment_error(ErrorCode::Cancelled, "commitment operation cancelled");
    if (context.expired(now))
        return commitment_error(ErrorCode::DeadlineExceeded, "commitment operation expired");
    return {};
}

std::optional<Id128> parse_id(std::string_view text) {
    return Id128::parse(text);
}

GoalTime to_goal_time(WallTimePoint time) {
    return std::chrono::time_point_cast<std::chrono::milliseconds>(time);
}

WallTimePoint to_wall_time(GoalTime time) {
    return WallTimePoint{std::chrono::duration_cast<std::chrono::nanoseconds>(
        time.time_since_epoch())};
}

CommitmentLifecycleState lifecycle_state(GoalState state) {
    switch (state) {
    case GoalState::Pending:
        return CommitmentLifecycleState::Pending;
    case GoalState::Fulfilled:
        return CommitmentLifecycleState::Fulfilled;
    case GoalState::Cancelled:
        return CommitmentLifecycleState::Cancelled;
    case GoalState::Expired:
        return CommitmentLifecycleState::Expired;
    case GoalState::Erased:
        return CommitmentLifecycleState::Erased;
    }
    return CommitmentLifecycleState::Erased;
}

CommitmentSnapshot snapshot(const GoalRecord &record) {
    CommitmentSnapshot result;
    result.id = record.key.id.to_string();
    result.revision = record.revision;
    result.state = lifecycle_state(record.state);
    if (!record.definition)
        return result;
    result.title = record.definition->title;
    if (record.definition->due_at)
        result.due_at = to_wall_time(*record.definition->due_at);
    if (record.definition->expires_at)
        result.expires_at = to_wall_time(*record.definition->expires_at);
    return result;
}

Result<GoalKey> key_for(const GoalOwner &owner, std::string_view id) {
    const auto parsed = parse_id(id);
    if (!parsed || parsed->is_nil())
        return commitment_error(ErrorCode::InvalidArgument, "commitment id is invalid");
    return GoalKey{owner, *parsed};
}

Result<GoalRecord> read_commitment(SqliteGoalStore &store, const GoalKey &key) {
    auto read = store.read(key);
    if (!read)
        return read.error();
    if (!read.value())
        return commitment_error(ErrorCode::NotFound, "commitment was not found");
    if (!read.value()->definition || read.value()->definition->kind != GoalKind::Commitment)
        return commitment_error(ErrorCode::InvalidState, "goal is not a commitment");
    return std::move(*read.value());
}

Result<void> validate_evidence(EventId evidence) {
    if (evidence.is_nil())
        return commitment_error(ErrorCode::InvalidArgument, "commitment evidence is required");
    return {};
}

} // namespace

Result<std::vector<CommitmentSnapshot>>
SqliteCommitmentService::list(const OperationContext &context) const {
    if (auto checked = check_context(context); !checked)
        return checked.error();

    std::vector<CommitmentSnapshot> result;
    std::optional<Id128> after;
    for (;;) {
        auto page = store_.list({owner_, std::nullopt, 128, after, GoalKind::Commitment});
        if (!page)
            return page.error();
        for (const auto &record : page.value().records) {
            if (record.state != GoalState::Erased && record.definition &&
                record.definition->kind == GoalKind::Commitment)
                result.push_back(snapshot(record));
        }
        if (!page.value().next)
            break;
        after = page.value().next;
        if (auto checked = check_context(context); !checked)
            return checked.error();
    }
    return result;
}

Result<std::vector<CommitmentSnapshot>>
SqliteCommitmentService::due(WallTimePoint cutoff, const OperationContext &context) const {
    if (auto checked = check_context(context); !checked)
        return checked.error();

    std::vector<CommitmentSnapshot> result;
    std::optional<GoalDueCursor> after;
    const auto goal_cutoff = to_goal_time(cutoff);
    for (;;) {
        auto page = store_.due({owner_, goal_cutoff, 128, after, GoalKind::Commitment});
        if (!page)
            return page.error();
        for (const auto &record : page.value().records)
            result.push_back(snapshot(record));
        if (!page.value().next)
            break;
        after = page.value().next;
        if (auto checked = check_context(context); !checked)
            return checked.error();
    }
    return result;
}

Result<CommitmentDueNotificationReceipt>
SqliteCommitmentService::notify_due(std::string id, std::uint64_t expected_revision,
                                   WallTimePoint due_at, EventId evidence,
                                   WallTimePoint notified_at, const OperationContext &context) {
    if (auto checked = check_context(context); !checked)
        return checked.error();
    if (expected_revision == 0)
        return commitment_error(ErrorCode::InvalidArgument, "commitment revision is required");
    if (auto checked = validate_evidence(evidence); !checked)
        return checked.error();

    auto key = key_for(owner_, id);
    if (!key)
        return key.error();
    auto current = read_commitment(store_, key.value());
    if (!current)
        return current.error();
    if (current.value().state != GoalState::Pending ||
        current.value().revision != expected_revision || !current.value().definition->due_at ||
        to_wall_time(*current.value().definition->due_at) != due_at)
        return commitment_error(ErrorCode::InvalidState, "commitment changed before notification");

    auto recorded = store_.record_due_notification(
        key.value(), expected_revision, to_goal_time(due_at), evidence, to_goal_time(notified_at));
    if (!recorded)
        return recorded.error();
    return CommitmentDueNotificationReceipt{snapshot(current.value()),
                                           recorded.value().notification.evidence,
                                           to_wall_time(recorded.value().notification.notified_at),
                                           recorded.value().idempotent_replay};
}

Result<CommitmentMutationReceipt>
SqliteCommitmentService::adjust(const CommitmentAdjustment &adjustment, EventId evidence,
                               const OperationContext &context) {
    if (auto checked = check_context(context); !checked)
        return checked.error();
    if (auto checked = validate_evidence(evidence); !checked)
        return checked.error();
    if (adjustment.id.empty() || adjustment.expected_revision == 0)
        return commitment_error(ErrorCode::InvalidArgument,
                                "commitment id and expected revision are required");
    if (!adjustment.title && !adjustment.due_at && !adjustment.expires_at)
        return commitment_error(ErrorCode::InvalidArgument, "commitment adjustment is empty");

    auto key = key_for(owner_, adjustment.id);
    if (!key)
        return key.error();
    auto current = read_commitment(store_, key.value());
    if (!current)
        return current.error();
    if (current.value().state != GoalState::Pending)
        return commitment_error(ErrorCode::InvalidState, "only pending commitments can be adjusted");

    GoalDefinition replacement = *current.value().definition;
    replacement.title = adjustment.title.value_or(replacement.title);
    if (adjustment.due_at)
        replacement.due_at = adjustment.due_at->has_value()
                                 ? std::optional<GoalTime>{to_goal_time(**adjustment.due_at)}
                                 : std::nullopt;
    if (adjustment.expires_at)
        replacement.expires_at = adjustment.expires_at->has_value()
                                     ? std::optional<GoalTime>{to_goal_time(**adjustment.expires_at)}
                                     : std::nullopt;
    replacement.source_event = evidence;

    auto changed = store_.correct(key.value(), adjustment.expected_revision, std::move(replacement));
    if (!changed)
        return changed.error();
    return CommitmentMutationReceipt{snapshot(changed.value()), evidence};
}

Result<CommitmentMutationReceipt>
SqliteCommitmentService::settle(std::string id, std::uint64_t expected_revision,
                               CommitmentLifecycleState state, EventId evidence,
                               const OperationContext &context) {
    if (auto checked = check_context(context); !checked)
        return checked.error();
    if (auto checked = validate_evidence(evidence); !checked)
        return checked.error();
    if (expected_revision == 0)
        return commitment_error(ErrorCode::InvalidArgument, "commitment revision is required");
    if (state != CommitmentLifecycleState::Fulfilled && state != CommitmentLifecycleState::Cancelled &&
        state != CommitmentLifecycleState::Expired)
        return commitment_error(ErrorCode::InvalidArgument, "invalid commitment settlement state");

    auto key = key_for(owner_, id);
    if (!key)
        return key.error();
    auto current = read_commitment(store_, key.value());
    if (!current)
        return current.error();
    if (current.value().state != GoalState::Pending)
        return commitment_error(ErrorCode::InvalidState, "commitment is already settled");

    GoalState goal_state = GoalState::Fulfilled;
    if (state == CommitmentLifecycleState::Cancelled)
        goal_state = GoalState::Cancelled;
    else if (state == CommitmentLifecycleState::Expired)
        goal_state = GoalState::Expired;

    const auto now = std::chrono::time_point_cast<std::chrono::milliseconds>(
        std::chrono::system_clock::now());
    auto settled = store_.settle(key.value(), expected_revision,
                                 GoalResolution{goal_state, evidence, now});
    if (!settled)
        return settled.error();
    return CommitmentMutationReceipt{snapshot(settled.value()), evidence};
}

} // namespace mira
