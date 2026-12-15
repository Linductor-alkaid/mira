#include <mira/goal_dispatch_poller.hpp>

#include <mira/environment.hpp>

#include <kairo/executor.hpp>

#include <array>
#include <atomic>
#include <mutex>

namespace mira {
namespace {
Error poll_error(ErrorCode code, const char *message) {
    Error error;
    error.code = code;
    error.domain = "mira.goal_dispatch_poller";
    error.safe_message = message;
    return error;
}

GoalTime dispatch_now() {
    return std::chrono::time_point_cast<std::chrono::milliseconds>(
        std::chrono::system_clock::now());
}

std::optional<Error> consume_timer(std::future<void> &future, bool closing = false) {
    if (!future.valid())
        return {};
    try {
        future.get();
    } catch (const kairo::TaskCancelled &) {
        if (!closing)
            return poll_error(ErrorCode::Cancelled, "goal dispatch timer was cancelled");
    } catch (...) {
        return poll_error(ErrorCode::Unavailable, "goal dispatch timer did not complete");
    }
    return {};
}

thread_local const void *executing_poller = nullptr;
} // namespace

struct GoalDispatchPoller::State final : std::enable_shared_from_this<State> {
    State(kairo::Executor &owner_executor, std::shared_ptr<SqliteGoalStore> goal_store,
          GoalOwner goal_owner, GoalDispatchSubmitter task_submitter,
          GoalDispatchPollerOptions limits, RecurringGoalDispatchSubmitter recurring_submitter)
        : executor(owner_executor), store(std::move(goal_store)), owner(goal_owner),
          submit(std::move(task_submitter)), submit_recurring(std::move(recurring_submitter)),
          options(std::move(limits)) {}

    Result<kairo::TimerSubmission<void>> arm(std::chrono::milliseconds delay) {
        try {
            auto scheduled = executor.submit_delayed_cancellable(
                delay.count(), [weak = weak_from_this()](kairo::StopToken stop) {
                    if (const auto state = weak.lock())
                        state->tick(stop);
                });
            if (scheduled.handle.valid() && scheduled.future.valid())
                return scheduled;
            if (auto error = consume_timer(scheduled.future))
                return *error;
        } catch (...) {
            return poll_error(ErrorCode::ResourceExhausted,
                              "Executor rejected goal dispatch timer");
        }
        return poll_error(ErrorCode::Unavailable, "Executor did not arm the goal dispatch timer");
    }

    static void report_failure(GoalDispatchPollerStatus &report, Error error) {
        ++report.failures;
        report.last_error = std::move(error);
    }

    static bool ready(const OperationContext &context, GoalDispatchPollerStatus &report) {
        if (context.cancelled())
            return false;
        if (!context.expired(Timestamp::now()))
            return true;
        report_failure(report,
                       poll_error(ErrorCode::DeadlineExceeded, "goal dispatch scan expired"));
        return false;
    }

    template <typename Cursor, typename Query, typename GetPosition, typename Dispatch>
    void scan_page(std::optional<Cursor> &position, const OperationContext &context,
                   GoalDispatchPollerStatus &report, Query query, GetPosition get_position,
                   Dispatch dispatch) {
        if (!ready(context, report))
            return;
        const auto page = query();
        if (!page) {
            report_failure(report, page.error());
            return;
        }
        for (const auto &record : page.value().records) {
            if (!ready(context, report))
                return;
            // Keep this position if the attempted item consumes the rest of the scan.
            position = get_position(record);
            dispatch(record);
        }
        position = page.value().next;
    }

    Result<bool> start_recorded(std::string_view title, const GoalDispatchReceipt &,
                                const OperationContext &context, GoalDispatchPollerStatus &report) {
        if (!options.start_task || !ready(context, report))
            return false;
        return options.start_task(title, context);
    }

    Result<bool> start_recorded(std::string_view title,
                                const GoalOccurrenceDispatchReceipt &receipt,
                                const OperationContext &context, GoalDispatchPollerStatus &report) {
        if (!options.start_occurrence) {
            if (!options.start_task || !ready(context, report))
                return false;
            return options.start_task(title, context);
        }
        if (!ready(context, report))
            return false;
        return options.start_occurrence(title, receipt, context);
    }

    template <typename Prepared, typename Admit, typename Reconcile, typename Record>
    void handoff(const Prepared &prepared, std::string_view title, const OperationContext &context,
                 GoalDispatchPollerStatus &report, Admit admit, const Reconcile &reconcile,
                 Record record) {
        if (!prepared) {
            report_failure(report, prepared.error());
            return;
        }
        const auto &attempt = prepared.value();
        if (attempt.receipt.submission || !ready(context, report))
            return;
        auto dispatch_context = context;
        const auto &key = attempt.receipt.key;
        dispatch_context.operation = key.operation;
        try {
            const auto submitted = [&]() -> Result<std::optional<GoalDispatchSubmission>> {
                if (reconcile && !attempt.newly_prepared)
                    return reconcile(key, dispatch_context);
                auto receipt = admit(key, dispatch_context);
                if (!receipt)
                    return receipt.error();
                return std::optional{std::move(receipt).value()};
            }();
            if (!submitted) {
                report_failure(report, submitted.error());
                return;
            }
            if (!submitted.value()) {
                ++report.unresolved_reconciliations;
                return;
            }
            // A confirmed submission must be recorded even if this scan is stopping.
            const auto recorded = record(key, *submitted.value());
            if (!recorded) {
                report_failure(report, recorded.error());
                return;
            }
            ++report.submitted;
            dispatch_context.task = submitted.value()->task;
            dispatch_context.session = submitted.value()->session;
            const auto started = start_recorded(title, recorded.value(), dispatch_context, report);
            if (!started) {
                if (!dispatch_context.cancelled() || started.error().code != ErrorCode::Cancelled)
                    report_failure(report, started.error());
            } else if (started.value()) {
                ++report.started;
            }
        } catch (...) {
            report_failure(report, poll_error(ErrorCode::Internal, "goal dispatch handoff failed"));
        }
    }

    template <typename Check, typename Read, typename Record>
    static bool ready_to_prepare(const Check &check, Read read, const Record &record,
                                 const OperationContext &context,
                                 GoalDispatchPollerStatus &report) {
        if (!check)
            return true;
        const auto existing = read();
        if (!existing) {
            report_failure(report, existing.error());
            return false;
        }
        if (!existing.value()) {
            if (const auto allowed = check(record, context); !allowed) {
                report_failure(report, allowed.error());
                return false;
            }
        }
        return ready(context, report);
    }

    void poll_goals(const OperationContext &context, GoalDispatchPollerStatus &report) {
        if (!submit)
            return;
        const auto cutoff = dispatch_now();
        if (cursor && cursor->due_at > cutoff)
            cursor.reset();
        scan_page(
            cursor, context, report,
            [&] {
                return store->due_for_dispatch(
                    {owner, cutoff, options.page_size, cursor, options.one_shot_kind});
            },
            [](const GoalRecord &goal) {
                return GoalDueCursor{*goal.definition->due_at, goal.key.id};
            },
            [&](const GoalRecord &goal) {
                if (!ready_to_prepare(
                        options.before_prepare, [&] { return store->read_dispatch(goal.key); },
                        goal, context, report))
                    return;
                handoff(
                    store->prepare_dispatch_attempt(goal.key, goal.revision, dispatch_now()),
                    goal.definition->title, context, report,
                    [&](const GoalDispatchKey &key, const OperationContext &dispatch_context) {
                        return submit(goal, key, dispatch_context);
                    },
                    options.reconcile_submission,
                    [&](const GoalDispatchKey &key, const GoalDispatchSubmission &submission) {
                        return store->record_dispatch_submission(key, submission);
                    });
            });
    }

    void poll_recurring(const OperationContext &context, GoalDispatchPollerStatus &report) {
        if (!submit_recurring)
            return;
        const auto cutoff = dispatch_now();
        if (recurring_cursor && recurring_cursor->scheduled_at > cutoff)
            recurring_cursor.reset();
        scan_page(
            recurring_cursor, context, report,
            [&] { return store->due_plans({owner, cutoff, options.page_size, recurring_cursor}); },
            [](const RecurringPlanRecord &plan) {
                return RecurringDueCursor{*plan.next_at, plan.key.id};
            },
            [&](const RecurringPlanRecord &plan) {
                const GoalOccurrenceKey occurrence{plan.key, plan.revision, *plan.next_at};
                if (!ready_to_prepare(
                        options.before_prepare_occurrence,
                        [&] { return store->read_occurrence_dispatch(occurrence); }, plan, context,
                        report))
                    return;
                handoff(
                    store->prepare_occurrence_dispatch_attempt(occurrence, dispatch_now()),
                    plan.definition->title, context, report,
                    [&](const GoalOccurrenceDispatchKey &key,
                        const OperationContext &dispatch_context) {
                        return submit_recurring(plan, key, dispatch_context);
                    },
                    options.reconcile_recurring_submission,
                    [&](const GoalOccurrenceDispatchKey &key,
                        const GoalDispatchSubmission &submission) {
                        return store->record_occurrence_submission(key, submission);
                    });
            });
    }

    enum class Fulfillment { Pending, Fulfilled, Continued };

    Result<Fulfillment> reconcile_completion(const GoalDispatchKey &key,
                                             const OperationContext &context) {
        const auto result =
            store->reconcile_dispatch_completion(key, *options.completion_events, context);
        if (!result)
            return result.error();
        if (result.value())
            return Fulfillment::Fulfilled;
        if (!options.publish_completion && !options.recover_interrupted)
            return Fulfillment::Pending;

        const auto dispatch = store->read_dispatch(key.goal);
        if (!dispatch)
            return dispatch.error();
        if (!dispatch.value() || dispatch.value()->key != key || !dispatch.value()->submission)
            return Fulfillment::Pending;
        if (context.cancelled())
            return poll_error(ErrorCode::Cancelled, "goal completion reconciliation was cancelled");
        if (context.expired(Timestamp::now()))
            return poll_error(ErrorCode::DeadlineExceeded,
                              "goal completion reconciliation expired");

        const auto &submission = *dispatch.value()->submission;
        auto task_context = context;
        task_context.operation = key.operation;
        task_context.session = submission.session;
        task_context.task = submission.task;
        if (options.publish_completion) {
            const auto published = options.publish_completion(key, submission, task_context);
            if (!published)
                return published.error();
            if (published.value()) {
                const auto fulfilled =
                    store->reconcile_dispatch_completion(key, *options.completion_events, context);
                if (!fulfilled)
                    return fulfilled.error();
                if (fulfilled.value())
                    return Fulfillment::Fulfilled;
                return poll_error(ErrorCode::Unavailable,
                                  "published completion is unavailable for the dispatched goal");
            }
        }
        if (!options.recover_interrupted)
            return Fulfillment::Pending;
        const auto recovered = options.recover_interrupted(key, submission, task_context);
        if (!recovered)
            return recovered.error();
        return recovered.value() ? Fulfillment::Continued : Fulfillment::Pending;
    }

    void poll_fulfillments(const OperationContext &context, GoalDispatchPollerStatus &report) {
        if (!options.completion_events)
            return;
        scan_page(
            fulfillment_cursor, context, report,
            [&] {
                return store->pending_fulfillments(
                    {owner, options.page_size, fulfillment_cursor, options.one_shot_kind});
            },
            [](const GoalDispatchKey &key) { return key.goal.id; },
            [&](const GoalDispatchKey &key) {
                try {
                    const auto result = reconcile_completion(key, context);
                    if (!result) {
                        if (!context.cancelled() || result.error().code != ErrorCode::Cancelled)
                            report_failure(report, result.error());
                    } else if (result.value() == Fulfillment::Fulfilled) {
                        ++report.fulfilled;
                    } else if (result.value() == Fulfillment::Continued) {
                        ++report.continued;
                    }
                } catch (...) {
                    report_failure(report, poll_error(ErrorCode::Internal,
                                                      "goal completion reconciliation failed"));
                }
            });
    }

    void poll_occurrence_recoveries(const OperationContext &context,
                                    GoalDispatchPollerStatus &report) {
        scan_page(
            occurrence_recovery_cursor, context, report,
            [&] {
                return store->pending_occurrence_recoveries(owner, options.page_size,
                                                            occurrence_recovery_cursor);
            },
            [](const GoalOccurrenceDispatchReceipt &receipt) { return receipt.key.occurrence; },
            [&](const GoalOccurrenceDispatchReceipt &receipt) {
                try {
                    auto source = context;
                    source.operation = receipt.key.operation;
                    source.session = receipt.submission->session;
                    source.task = receipt.submission->task;
                    if (options.reconcile_occurrence_completion) {
                        const auto completed =
                            options.reconcile_occurrence_completion(receipt, source);
                        if (!completed) {
                            if (!context.cancelled() ||
                                completed.error().code != ErrorCode::Cancelled)
                                report_failure(report, completed.error());
                            return;
                        }
                        if (completed.value()) {
                            ++report.completed_occurrences;
                            return;
                        }
                    }
                    if (!options.recover_occurrence)
                        return;
                    const auto recovered = options.recover_occurrence(receipt, source);
                    if (!recovered) {
                        if (!context.cancelled() || recovered.error().code != ErrorCode::Cancelled)
                            report_failure(report, recovered.error());
                    } else if (recovered.value()) {
                        ++report.continued;
                    }
                } catch (...) {
                    report_failure(report, poll_error(ErrorCode::Internal,
                                                      "recurring dispatch recovery failed"));
                }
            });
    }

    void poll(const OperationContext &context, GoalDispatchPollerStatus &report) {
        using Scanner = void (State::*)(const OperationContext &, GoalDispatchPollerStatus &);
        std::array<Scanner, 4> scanners{&State::poll_goals, &State::poll_recurring};
        std::size_t count = 2;
        if (options.completion_events)
            scanners[count++] = &State::poll_fulfillments;
        if (options.recover_occurrence || options.reconcile_occurrence_completion)
            scanners[count++] = &State::poll_occurrence_recoveries;
        const auto first = next_scan;
        next_scan = (next_scan + 1) % count;
        for (std::size_t offset = 0; offset < count; ++offset) {
            const auto scan = scanners[(first + offset) % count];
            (this->*scan)(context, report);
            if (context.cancelled_or_expired(Timestamp::now()))
                break;
        }
    }

    void tick(kairo::StopToken stop) {
        struct ActiveTick final {
            const void *prior;
            ~ActiveTick() { executing_poller = prior; }
        } active_tick{executing_poller};
        executing_poller = this;
        std::future<void> previous;
        {
            const std::lock_guard lock(mutex);
            if (stopping.load())
                return;
            previous = std::move(previous_tick);
        }
        GoalDispatchPollerStatus report;
        if (auto error = consume_timer(previous)) {
            ++report.failures;
            report.last_error = std::move(error);
        }
        auto context = make_control_context();
        context.deadline = context.started_at.monotonic + options.scan_timeout;
        context.cancellation_requested = [this, stop] {
            return stopping.load() || stop.stop_requested();
        };
        try {
            if (!context.cancelled())
                poll(context, report);
        } catch (...) {
            ++report.failures;
            report.last_error = poll_error(ErrorCode::Internal, "goal dispatch scan failed");
        }

        const std::lock_guard lock(mutex);
        ++diagnostics.scans;
        diagnostics.submitted += report.submitted;
        diagnostics.fulfilled += report.fulfilled;
        diagnostics.completed_occurrences += report.completed_occurrences;
        diagnostics.continued += report.continued;
        diagnostics.started += report.started;
        diagnostics.unresolved_reconciliations += report.unresolved_reconciliations;
        diagnostics.failures += report.failures;
        if (report.last_error)
            diagnostics.last_error = std::move(report.last_error);
        if (context.cancelled()) {
            diagnostics.running = false;
            return;
        }
        auto next = arm(options.interval);
        if (!next) {
            diagnostics.running = false;
            diagnostics.last_error = next.error();
            ++diagnostics.failures;
            return;
        }
        // The next tick's entry consumes this future after the current callable returns.
        previous_tick = std::move(timer.future);
        timer = std::move(next).value();
    }

    kairo::Executor &executor;
    const std::shared_ptr<SqliteGoalStore> store;
    const GoalOwner owner;
    const GoalDispatchSubmitter submit;
    const RecurringGoalDispatchSubmitter submit_recurring;
    const GoalDispatchPollerOptions options;
    std::mutex mutex;
    std::mutex close_mutex;
    std::atomic<bool> stopping{false};
    kairo::TimerSubmission<void> timer;
    std::future<void> previous_tick;
    GoalDispatchPollerStatus diagnostics;
    std::optional<GoalDueCursor> cursor;
    std::optional<RecurringDueCursor> recurring_cursor;
    std::optional<Id128> fulfillment_cursor;
    std::optional<GoalOccurrenceKey> occurrence_recovery_cursor;
    std::size_t next_scan = 0;
};

GoalDispatchPoller::GoalDispatchPoller(std::shared_ptr<State> state) : state_(std::move(state)) {}

GoalDispatchPoller::~GoalDispatchPoller() { (void)close(); }

Result<std::unique_ptr<GoalDispatchPoller>>
GoalDispatchPoller::start(kairo::Executor &executor, std::shared_ptr<SqliteGoalStore> store,
                          GoalOwner owner, GoalDispatchSubmitter submit,
                          GoalDispatchPollerOptions options,
                          RecurringGoalDispatchSubmitter submit_recurring) {
    if (!store ||
        (!submit && !submit_recurring && !options.completion_events &&
         !options.recover_occurrence && !options.reconcile_occurrence_completion) ||
        owner.tenant.is_nil() || owner.user.is_nil() || options.page_size == 0 ||
        options.page_size > 128 ||
        (options.one_shot_kind && *options.one_shot_kind > GoalKind::Commitment) ||
        options.interval.count() <= 0 || options.interval > std::chrono::hours{1} ||
        options.scan_timeout.count() <= 0 || options.scan_timeout > std::chrono::minutes{1})
        return poll_error(ErrorCode::InvalidArgument, "invalid goal dispatch poller configuration");
    if ((options.publish_completion || options.recover_interrupted) && !options.completion_events)
        return poll_error(ErrorCode::InvalidArgument, "goal reconciliation needs an event store");
    if ((options.reconcile_submission && !submit) ||
        (options.reconcile_recurring_submission && !submit_recurring))
        return poll_error(ErrorCode::InvalidArgument,
                          "goal submission reconciliation needs its submission callback");
    auto state = std::make_shared<State>(executor, std::move(store), owner, std::move(submit),
                                         std::move(options), std::move(submit_recurring));
    auto poller = std::unique_ptr<GoalDispatchPoller>(new GoalDispatchPoller(state));
    const std::lock_guard lock(state->mutex);
    auto first = state->arm(std::chrono::milliseconds{1});
    if (!first)
        return first.error();
    state->timer = std::move(first).value();
    state->diagnostics.running = true;
    return poller;
}

GoalDispatchPollerStatus GoalDispatchPoller::status() const {
    const std::lock_guard lock(state_->mutex);
    auto &future = state_->timer.future;
    if (future.valid() && future.wait_for(std::chrono::seconds{0}) == std::future_status::ready) {
        if (auto stalled = consume_timer(future)) {
            ++state_->diagnostics.failures;
            state_->diagnostics.last_error = std::move(stalled);
        }
        state_->diagnostics.running = false;
    }
    return state_->diagnostics;
}

Result<void> GoalDispatchPoller::close() {
    if (executing_poller == state_.get()) {
        state_->stopping.store(true);
        return poll_error(ErrorCode::InvalidState,
                          "goal dispatch close must run outside its callback");
    }
    const std::lock_guard close_lock(state_->close_mutex);
    kairo::TimerSubmission<void> timer;
    std::future<void> previous;
    {
        const std::lock_guard lock(state_->mutex);
        state_->stopping.store(true);
        state_->diagnostics.running = false;
        timer = std::move(state_->timer);
        previous = std::move(state_->previous_tick);
    }
    std::optional<Error> failure;
    if (timer.handle.valid() && timer.handle.cancel() == kairo::TimerOperationResult::InternalError)
        failure = poll_error(ErrorCode::Internal, "goal dispatch timer cancellation failed");
    const auto current_result = consume_timer(timer.future, true);
    const auto previous_result = consume_timer(previous, true);
    if (current_result)
        return *current_result;
    if (previous_result)
        return *previous_result;
    if (failure)
        return *failure;
    return {};
}

} // namespace mira
