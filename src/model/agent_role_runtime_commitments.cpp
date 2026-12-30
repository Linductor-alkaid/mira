#include <mira/agent_role_runtime.hpp>

#include <kairo/executor.hpp>

namespace mira {
namespace {

Error role_error(ErrorCode code, std::string message) {
    Error error;
    error.code = code;
    error.domain = "mira.agent_role_runtime";
    error.safe_message = std::move(message);
    return error;
}

const char *commitment_state_name(CommitmentLifecycleState state) noexcept {
    switch (state) {
    case CommitmentLifecycleState::Pending:
        return "pending";
    case CommitmentLifecycleState::Fulfilled:
        return "fulfilled";
    case CommitmentLifecycleState::Cancelled:
        return "cancelled";
    case CommitmentLifecycleState::Expired:
        return "expired";
    case CommitmentLifecycleState::Erased:
        return "erased";
    }
    return "unknown";
}

} // namespace

JsonValue commitment_json(const CommitmentSnapshot &commitment) {
    JsonValue::Object object{{"id", commitment.id},
                             {"revision", static_cast<std::int64_t>(commitment.revision)},
                             {"state", commitment_state_name(commitment.state)},
                             {"title", commitment.title},
                             {"autonomous", commitment.autonomous},
                             {"recurring", commitment.recurring}};
    if (commitment.calendar) {
        const auto &rule = *commitment.calendar;
        object.emplace_back("time_zone", rule.time_zone);
        for (int day = 1; day <= 7; ++day) {
            if (rule.weekdays == (1U << (day - 1))) {
                object.emplace_back("weekday", day);
                break;
            }
        }
        const auto minutes = static_cast<std::int64_t>(rule.local_time_of_day.count());
        object.emplace_back("local_hour", minutes / 60);
        object.emplace_back("local_minute", minutes % 60);
        object.emplace_back("rules_until_unix_nanos", wall_nanos(rule.valid_until));
        if (!commitment.due_at && commitment.state == CommitmentLifecycleState::Pending)
            object.emplace_back("calendar_paused", true);
    }
    if (commitment.due_at)
        object.emplace_back(
            "due_at_unix_nanos",
            static_cast<std::int64_t>(commitment.due_at->time_since_epoch().count()));
    else
        object.emplace_back("due_at_unix_nanos", JsonValue{});
    if (commitment.expires_at)
        object.emplace_back(
            "expires_at_unix_nanos",
            static_cast<std::int64_t>(commitment.expires_at->time_since_epoch().count()));
    else
        object.emplace_back("expires_at_unix_nanos", JsonValue{});
    return JsonValue{std::move(object)};
}

namespace {
Result<std::uint64_t> required_revision(const JsonValue &args) {
    const auto *revision = args.find("revision");
    if (!revision || !revision->as_integer() || *revision->as_integer() <= 0)
        return role_error(ErrorCode::InvalidArgument, "commitment revision must be positive");
    return static_cast<std::uint64_t>(*revision->as_integer());
}

Result<std::optional<WallTimePoint>> optional_timestamp(const JsonValue &value,
                                                        std::string_view name) {
    if (value.is_null())
        return std::optional<WallTimePoint>{};
    const auto nanos = value.as_integer();
    if (!nanos || *nanos <= 0)
        return role_error(ErrorCode::InvalidArgument,
                          std::string(name) +
                              " must be a positive unix nanosecond timestamp or null");
    return std::optional<WallTimePoint>{WallTimePoint{std::chrono::nanoseconds{*nanos}}};
}

} // namespace

Result<JsonValue> AgentRoleRuntime::list_commitments(const OperationContext &context) const {
    if (!commitments_)
        return role_error(ErrorCode::InvalidState, "commitment service is not configured");
    auto listed = commitments_->list(context);
    if (!listed)
        return listed.error();
    JsonValue::Array records;
    records.reserve(listed.value().size());
    for (const auto &commitment : listed.value())
        records.emplace_back(commitment_json(commitment));
    return JsonValue{JsonValue::Object{{"commitments", std::move(records)}}};
}

Result<JsonValue> AgentRoleRuntime::commitment_result(Result<CommitmentMutationReceipt> result) {
    if (!result)
        return result.error();
    // The tool receipt supersedes any recalled snapshot in this turn. A retained
    // reference will resolve against the owner again on the next association.
    {
        const std::lock_guard lock(mutex_);
        decision_active_.context_items.erase(goal_context_id(result.value().commitment));
    }
    // A last-occurrence skip can exhaust the snapshot. Return the current revision.
    resume_calendar(result.value().commitment);
    restore_commitment_due_schedule();
    return JsonValue{JsonValue::Object{{"commitment", commitment_json(result.value().commitment)},
                                       {"evidence", result.value().evidence.to_string()}}};
}

Result<JsonValue> AgentRoleRuntime::create_commitment(const JsonValue &args,
                                                      const OperationContext &context) {
    const auto *title = args.find("title");
    if (!title || !title->as_string())
        return role_error(ErrorCode::InvalidArgument, "commitment title is required");
    std::optional<WallTimePoint> at;
    if (const auto *due = args.find("due_at_unix_nanos")) {
        if (!due->as_integer())
            return role_error(ErrorCode::InvalidArgument, "expected a Unix timestamp");
        at = WallTimePoint{std::chrono::nanoseconds{*due->as_integer()}};
    }
    std::optional<std::chrono::milliseconds> interval;
    if (const auto *repeat = args.find("interval_ms")) {
        if (!repeat->as_integer())
            return role_error(ErrorCode::InvalidArgument, "interval_ms must be an integer");
        interval = std::chrono::milliseconds{*repeat->as_integer()};
    }
    const bool autonomous =
        args.find("autonomous") && args.find("autonomous")->as_boolean() == true;
    const auto *zone = args.find("time_zone");
    const auto *day = args.find("weekday");
    const auto *hour = args.find("local_hour");
    const auto *minute = args.find("local_minute");
    std::optional<GoalCalendarRule> calendar;
    if (zone || day || hour || minute) {
        if (interval || !zone || !zone->as_string() || !day || !hour || !minute)
            return role_error(ErrorCode::InvalidArgument,
                              "weekly review needs time_zone, weekday, local_hour and "
                              "local_minute, not interval_ms");
        const auto weekday = day->as_integer().value_or(0);
        const auto h = hour->as_integer().value_or(-1);
        const auto m = minute->as_integer().value_or(-1);
        if (weekday < 1 || weekday > 7 || h < 0 || h > 23 || m < 0 || m > 59)
            return role_error(ErrorCode::InvalidArgument, "invalid local weekday or time");
        const auto rule = time_zones_.find(*zone->as_string());
        if (rule == time_zones_.end())
            return role_error(ErrorCode::InvalidArgument, "time zone rules unavailable");
        calendar = rule->second;
        calendar->weekdays = static_cast<std::uint8_t>(1U << (weekday - 1));
        calendar->local_time_of_day = std::chrono::minutes{h * 60 + m};
    } else if (!at && !autonomous) {
        return role_error(ErrorCode::InvalidArgument, "commitment due time is required");
    }
    return commitment_result(commitments_->create(*title->as_string(), at, interval,
                                                  EventId::generate(), context, std::move(calendar),
                                                  autonomous));
}

Result<JsonValue> AgentRoleRuntime::adjust_commitment(const JsonValue &args,
                                                      const OperationContext &context) {
    if (!commitments_)
        return role_error(ErrorCode::InvalidState, "commitment service is not configured");
    const auto *id = args.find("id");
    if (!id || !id->as_string() || id->as_string()->empty())
        return role_error(ErrorCode::InvalidArgument, "commitment id is required");
    auto revision = required_revision(args);
    if (!revision)
        return revision.error();

    CommitmentAdjustment adjustment;
    adjustment.id = *id->as_string();
    adjustment.expected_revision = revision.value();
    if (const auto *at = args.find("occurrence_at_unix_nanos")) {
        if (!at->as_integer() || *at->as_integer() <= 0)
            return role_error(ErrorCode::InvalidArgument, "expected the current occurrence time");
        adjustment.occurrence_at = WallTimePoint{std::chrono::nanoseconds{*at->as_integer()}};
    }
    if (const auto *title = args.find("title")) {
        if (!title->as_string() || title->as_string()->empty())
            return role_error(ErrorCode::InvalidArgument, "commitment title must be non-empty");
        adjustment.title = *title->as_string();
    }
    if (const auto *due = args.find("due_at_unix_nanos")) {
        auto parsed = optional_timestamp(*due, "due_at_unix_nanos");
        if (!parsed)
            return parsed.error();
        adjustment.due_at = parsed.value();
    }
    if (const auto *expires = args.find("expires_at_unix_nanos")) {
        auto parsed = optional_timestamp(*expires, "expires_at_unix_nanos");
        if (!parsed)
            return parsed.error();
        adjustment.expires_at = parsed.value();
    }
    return changed_goal(commitments_->adjust(adjustment, EventId::generate(), context), args,
                        context);
}

Result<JsonValue> AgentRoleRuntime::settle_commitment(const JsonValue &args,
                                                      CommitmentLifecycleState state,
                                                      const OperationContext &context) {
    if (!commitments_)
        return role_error(ErrorCode::InvalidState, "commitment service is not configured");
    const auto *id = args.find("id");
    if (!id || !id->as_string() || id->as_string()->empty())
        return role_error(ErrorCode::InvalidArgument, "commitment id is required");
    auto revision = required_revision(args);
    if (!revision)
        return revision.error();
    return changed_goal(commitments_->settle(*id->as_string(), revision.value(), state,
                                             EventId::generate(), context),
                        args, context);
}

void GoalVersion::append_to(JsonValue::Object &fields) const {
    fields.emplace_back("commitment_id", id);
    fields.emplace_back("revision", static_cast<std::int64_t>(revision));
    if (occurrence)
        fields.emplace_back("occurrence_at_unix_nanos", *occurrence);
}

std::optional<GoalVersion> GoalVersion::parse(const JsonValue &args) {
    const auto *id = args.find("commitment_id");
    auto revision = required_revision(args);
    if (!id || !id->as_string() || !revision)
        return {};
    GoalVersion version{*id->as_string(), revision.value()};
    if (const auto *at = args.find("occurrence_at_unix_nanos")) {
        version.occurrence = at->as_integer();
        if (!version.occurrence)
            return {};
    }
    return version;
}

Result<std::optional<GoalVersion>>
AgentRoleRuntime::goal_version(const JsonValue &args, const OperationContext &context) const {
    if (!args.find("commitment_id") && !args.find("revision") &&
        !args.find("occurrence_at_unix_nanos"))
        return std::optional<GoalVersion>{};
    auto version = GoalVersion::parse(args);
    if (!commitments_ || !version)
        return role_error(ErrorCode::InvalidArgument, "supply commitment_id and revision together");
    auto current = commitments_->current(*version, context);
    if (!current)
        return current.error();
    if (!current.value())
        return role_error(ErrorCode::InvalidState, "review current goal version and occurrence");
    return version;
}

Result<JsonValue> AgentRoleRuntime::changed_goal(Result<CommitmentMutationReceipt> change,
                                                 const JsonValue &args,
                                                 const OperationContext &context) {
    if (!change)
        return change.error();
    const auto &goal = change.value().commitment;
    const auto revision = required_revision(args).value();
    if (auto tasks = task_runtime_.lock())
        tasks->withdraw({goal.id, revision});
    const auto *notify = args.find("notify");
    auto recorded =
        append_event("MiraGoalNotificationDecision",
                     JsonValue::Object{{"commitment_id", goal.id},
                                       {"previous_revision", static_cast<std::int64_t>(revision)},
                                       {"evidence", change.value().evidence.to_string()},
                                       {"notify", notify ? *notify : JsonValue{}}},
                     context);
    auto result = commitment_result(std::move(change));
    if (!recorded)
        return recorded.error();
    return result;
}

void AgentRoleRuntime::review_goals() {
    if (!commitments_)
        return;
    auto listed = commitments_->list({});
    if (!listed) {
        (void)append_event("MiraGoalReviewFailed",
                           JsonValue::Object{{"reason", listed.error().safe_message}}, {});
        return;
    }
    std::map<GoalVersion, const CommitmentSnapshot *> pending;
    for (const auto &goal : listed.value()) {
        if (goal.state != CommitmentLifecycleState::Pending ||
            (goal.expires_at && *goal.expires_at <= Timestamp::now().wall))
            continue;
        GoalVersion key{goal.id, goal.revision};
        if (goal.autonomous)
            pending.emplace(key, &goal);
        auto include_work = [&](const auto &records) {
            for (auto it = records.lower_bound(key);
                 it != records.end() && it->first.id == goal.id &&
                 it->first.revision == goal.revision;
                 ++it)
                pending.emplace(it->first, &goal);
        };
        include_work(prior_tasks_);
        include_work(deliveries_);
    }
    for (const auto &[version, goal] : pending) {
        auto found = deliveries_.find(version);
        auto prior = prior_tasks_.find(version);
        JsonValue::Object review{{"goal", commitment_json(*goal)}};
        if (version.occurrence)
            review.emplace_back("occurrence_at_unix_nanos", *version.occurrence);
        if (prior != prior_tasks_.end())
            review.emplace_back("prior_task_id", prior->second.to_string());
        std::optional<std::string> id;
        if (found != deliveries_.end()) {
            const auto &delivery = found->second;
            review.emplace_back("operation_id", delivery.operation.to_string());
            review.emplace_back("delivery", delivery.delivered ? "delivered" : "unresolved");
            id = "delivery:" + delivery.operation.to_string() +
                 (delivery.delivered ? ":delivered" : ":unresolved");
        }
        if (auto sent =
                send_message(AgentRole::Decision, "decision",
                             "Review pending goal: " + to_json_string(JsonValue{std::move(review)}),
                             {}, {}, task_runtime_.lock(), id);
            !sent)
            (void)append_event("MiraGoalReviewFailed",
                               JsonValue::Object{{"commitment_id", version.id},
                                                 {"reason", sent.error().safe_message}},
                               {});
    }
    deliveries_.clear();
    prior_tasks_.clear();
}

void AgentRoleRuntime::restore_commitment_due_schedule() {
    if (!commitments_)
        return;
    std::uint64_t generation;
    {
        const std::lock_guard lock(mutex_);
        if (closed_)
            return;
        generation = ++commitment_due_generation_;
    }
    dispatch_commitments_due(generation);
}

void AgentRoleRuntime::dispatch_commitments_due(std::uint64_t generation) {
    {
        const std::lock_guard lock(mutex_);
        if (closed_ || generation != commitment_due_generation_)
            return;
    }
    if (!commitments_)
        return;

    const auto now = Timestamp::now().wall;
    auto due = commitments_->due(now, {});
    if (!due) {
        (void)append_event("MiraCommitmentDueDiscoveryFailed",
                           JsonValue::Object{{"reason", due.error().safe_message}}, {});
        arm_next_commitment_due_timer(generation, now);
        return;
    }
    bool advanced = false;
    for (const auto &commitment : due.value()) {
        if (!commitment.due_at)
            continue;
        // Advancing a plan removes this occurrence from due(). Persist the message
        // first. On restart the same occurrence ID reuses the original delivery.
        auto evidence = EventId::generate();
        if (commitment.recurring) {
            evidence = EventId{context_asset_id_from_seed(
                                   "mira.occurrence:" + runtime_id_.to_string() + ":" +
                                   commitment.id + ":" + std::to_string(commitment.revision) + ":" +
                                   std::to_string(wall_nanos(*commitment.due_at)))
                                   .value};
            if (auto sent = queue_commitment_due_message(commitment, evidence, now); !sent) {
                (void)append_event("MiraCommitmentDueNotificationDispatchFailed",
                                   JsonValue::Object{{"commitment_id", commitment.id},
                                                     {"reason", sent.error().safe_message}},
                                   {});
                continue;
            }
        }
        auto notified = commitments_->notify_due(commitment.id, commitment.revision,
                                                 *commitment.due_at, evidence, now, {});
        if (!notified) {
            (void)append_event("MiraCommitmentDueNotificationSkipped",
                               JsonValue::Object{{"commitment_id", commitment.id},
                                                 {"reason", notified.error().safe_message}},
                               {});
            continue;
        }
        const auto &receipt = notified.value();
        if (commitment.recurring) {
            advanced = true;
        } else if (auto queued = queue_commitment_due_message(receipt.commitment, receipt.evidence,
                                                              receipt.notified_at);
                   !queued) {
            (void)append_event("MiraCommitmentDueNotificationDispatchFailed",
                               JsonValue::Object{{"commitment_id", commitment.id},
                                                 {"reason", queued.error().safe_message}},
                               {});
            continue;
        }
        if (auto delivered = dispatch_scheduled(receipt.evidence.to_string()); !delivered) {
            (void)append_event("MiraCommitmentDueNotificationDispatchFailed",
                               JsonValue::Object{{"commitment_id", commitment.id},
                                                 {"evidence", receipt.evidence.to_string()},
                                                 {"reason", delivered.error().safe_message}},
                               {});
        }
    }
    arm_next_commitment_due_timer(generation, now, advanced);
}

bool AgentRoleRuntime::resume_calendar(CommitmentSnapshot &commitment) {
    if (!commitment.calendar || commitment.due_at ||
        commitment.state != CommitmentLifecycleState::Pending)
        return false;
    const auto zone = time_zones_.find(commitment.calendar->time_zone);
    if (zone == time_zones_.end())
        return false;
    CommitmentAdjustment change;
    change.calendar_extension = continue_goal_calendar(*commitment.calendar, zone->second);
    if (!change.calendar_extension)
        return false;
    change.id = commitment.id;
    change.expected_revision = commitment.revision;
    auto resumed = commitments_->adjust(change, EventId::generate(), {});
    if (!resumed) {
        (void)append_event("MiraCommitmentDueScheduleFailed",
                           JsonValue::Object{{"commitment_id", commitment.id},
                                             {"reason", resumed.error().safe_message}},
                           {});
        return false;
    }
    commitment = std::move(resumed.value().commitment);
    return true;
}

void AgentRoleRuntime::arm_next_commitment_due_timer(std::uint64_t generation,
                                                     WallTimePoint scanned_at, bool advanced) {
    if (!commitments_)
        return;
    auto listed = commitments_->list({});
    if (!listed) {
        (void)append_event("MiraCommitmentDueScheduleFailed",
                           JsonValue::Object{{"reason", listed.error().safe_message}}, {});
        return;
    }

    const auto now = Timestamp::now().wall;
    std::optional<WallTimePoint> next_due;
    for (auto &commitment : listed.value()) {
        // A newly covered overdue occurrence was not visible to the preceding due scan.
        const bool resumed = resume_calendar(commitment);
        if (commitment.state != CommitmentLifecycleState::Pending || !commitment.due_at ||
            (*commitment.due_at <= scanned_at && !resumed && !(advanced && commitment.recurring)))
            continue;
        if (!next_due || *commitment.due_at < *next_due)
            next_due = commitment.due_at;
    }

    std::optional<ScheduledTimer> previous;
    {
        const std::lock_guard lock(mutex_);
        // A decision may already have adjusted the plan and armed a newer timer.
        if (closed_ || generation != commitment_due_generation_)
            return;
        generation = ++commitment_due_generation_;
        if (commitment_due_timer_)
            previous = std::move(commitment_due_timer_);
        commitment_due_timer_.reset();
    }
    if (previous)
        (void)previous->handle.cancel();
    if (!next_due)
        return;

    auto delay = std::chrono::duration_cast<std::chrono::milliseconds>(*next_due - now);
    if (delay <= std::chrono::milliseconds::zero())
        delay = std::chrono::milliseconds{1};
    try {
        auto submission = executor_.submit_delayed(
            delay.count(), [weak = weak_from_this(), generation] {
                if (auto owner = weak.lock())
                    owner->dispatch_commitments_due(generation);
            });
        std::lock_guard lock(mutex_);
        if (closed_ || generation != commitment_due_generation_) {
            (void)submission.handle.cancel();
            return;
        }
        commitment_due_timer_ =
            ScheduledTimer{std::move(submission.handle), submission.future.share()};
    } catch (...) {
        (void)append_event("MiraCommitmentDueScheduleFailed",
                           JsonValue::Object{{"reason", "Executor rejected commitment due timer"}},
                           {});
    }
}

Result<void> AgentRoleRuntime::queue_commitment_due_message(const CommitmentSnapshot &commitment,
                                                            EventId evidence,
                                                            WallTimePoint notified_at) {
    if (commitment.id.empty() || evidence.is_nil() || !commitment.due_at)
        return role_error(ErrorCode::InvalidArgument, "invalid commitment due notification");
    const auto content =
        std::string{"Commitment due notification. Mira must decide whether to "
                    "act, adjust, cancel, or leave it unresolved.\n"} +
        to_json_string(
            JsonValue{JsonValue::Object{{"commitment", commitment_json(commitment)},
                                        {"notification_evidence", evidence.to_string()},
                                        {"notified_at_unix_nanos", wall_nanos(notified_at)}}});
    return send_message(AgentRole::Decision, "decision", content, std::nullopt, {},
                        task_runtime_.lock(), evidence.to_string(),
                        std::string{kCommitmentDueSource});
}

} // namespace mira
