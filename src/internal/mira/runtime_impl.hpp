#pragma once

#include <mira/runtime.hpp>
#include <kairo/executor.hpp>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <future>
#include <mutex>
#include <stdexcept>
#include <unordered_map>
#include <utility>
#include <vector>

namespace mira {

class RuntimeStateCell final {
  public:
    [[nodiscard]] RuntimeState load() const noexcept {
        return value_.load(std::memory_order_acquire);
    }
    [[nodiscard]] bool transition(RuntimeState from, RuntimeState to) noexcept {
        return valid_runtime_transition(from, to) &&
               value_.compare_exchange_strong(from, to, std::memory_order_acq_rel,
                                              std::memory_order_acquire);
    }

  private:
    std::atomic<RuntimeState> value_{RuntimeState::Constructed};
};

inline Error make_error(ErrorCode code, std::string message, bool retryable = false) {
    Error result;
    result.code = code;
    result.domain = "mira.runtime";
    result.safe_message = std::move(message);
    result.retryable = retryable;
    return result;
}

[[nodiscard]] inline bool task_state_path_exists(TaskState from, TaskState to) {
    if (from == to)
        return true;
    std::array<bool, static_cast<std::size_t>(TaskState::Cancelled) + 1> visited{};
    std::vector<TaskState> frontier{from};
    visited[static_cast<std::size_t>(from)] = true;
    while (!frontier.empty()) {
        const auto current = frontier.back();
        frontier.pop_back();
        for (std::size_t index = 0; index < visited.size(); ++index) {
            const auto candidate = static_cast<TaskState>(index);
            if (visited[index] || !valid_task_transition(current, candidate))
                continue;
            if (candidate == to)
                return true;
            visited[index] = true;
            frontier.push_back(candidate);
        }
    }
    return false;
}

struct CommandHandle::State final {
    explicit State(CommandId command_id)
        : id(command_id), receipt_future(receipt.get_future().share()),
          outcome_future(outcome.get_future().share()) {}
    CommandId id;
    CommandKind kind = CommandKind::OpenSession;
    std::promise<CommandReceipt> receipt;
    std::promise<CommandOutcome> outcome;
    std::shared_future<CommandReceipt> receipt_future;
    std::shared_future<CommandOutcome> outcome_future;
    std::shared_future<void> submission_future;
};

class MiraRuntime::Impl final {
  public:
    struct SessionRecord final {
        SessionId id;
        SessionState state = SessionState::Opening;
        std::shared_ptr<IEnvironment> environment;
        PrincipalContext principal;
        std::uint64_t environment_epoch = 0;
    };

    struct TaskRecord final {
        struct PendingCompletion final {
            TaskState terminal;
            TaskCompletionEvidence evidence;
        };
        TaskSnapshot snapshot;
        std::string goal;
        SessionId session_id;
        TaskCompletionRecorder completion_recorder;
        std::optional<PendingCompletion> pending_completion;
        bool record_terminal = false;
        std::shared_ptr<const OperationId> execution{};

        void cancel(std::uint64_t sequence) {
            execution.reset();
            snapshot.state = TaskState::Cancelled;
            ++snapshot.epoch;
            snapshot.terminal_outcome = TaskOutcome{TaskState::Cancelled, std::nullopt};
            snapshot.control_sequence = sequence;
            snapshot.updated_at = Timestamp::now();
            pending_completion.reset();
            completion_recorder = {};
        }

        bool awaiting_start() const {
            return snapshot.state == TaskState::Idle && !pending_completion;
        }
    };

    struct OperationRecord final {
        OperationKey key;
        OperationState state = OperationState::Created;
    };

    explicit Impl(RuntimeConfig runtime_config)
        : config(runtime_config), runtime_id(RuntimeId::generate()) {}

    kairo::Executor executor;
    RuntimeConfig config;
    RuntimeId runtime_id;
    kairo::SerialExecutionContext control_context;
    RuntimeStateCell runtime_state;
    std::mutex admission_mutex;
    std::mutex finalizer_mutex;
    bool executor_initialized = false;             // Guarded by admission_mutex.
    std::optional<CommandHandle> shutdown_command; // Guarded by admission_mutex.
    std::optional<ShutdownReport> final_report;    // Guarded by finalizer_mutex.
    inline static thread_local const Impl *active_control = nullptr;
    std::atomic<std::uint64_t> control_sequence{0};

    mutable std::mutex records_mutex;
    std::optional<SessionId> environment_session; // Fixed once, guarded by records_mutex.
    std::unordered_map<SessionId, SessionRecord, StrongIdHash<SessionId>> sessions;
    std::unordered_map<TaskId, TaskRecord, StrongIdHash<TaskId>> tasks;
    std::unordered_map<OperationId, OperationRecord, StrongIdHash<OperationId>> operations;
    std::shared_ptr<TaskAgentRuntime> task_agents;
    std::shared_ptr<AgentRoleRuntime> agent_roles;
    std::mutex commands_mutex;
    std::vector<std::shared_ptr<CommandHandle::State>> commands;

    std::shared_ptr<CommandHandle::State> make_handle() {
        return std::make_shared<CommandHandle::State>(CommandId::generate());
    }

    static void set_receipt(const std::shared_ptr<CommandHandle::State> &state, CommandKind kind,
                            ReceiptStatus status, std::uint64_t sequence,
                            std::optional<Error> error = std::nullopt) noexcept {
        try {
            state->receipt.set_value(
                CommandReceipt{state->id, kind, status, sequence, std::move(error)});
        } catch (...) {
        }
    }

    static void set_outcome(const std::shared_ptr<CommandHandle::State> &state,
                            SettlementStatus status, std::optional<Error> error = std::nullopt,
                            std::optional<TaskSnapshot> task = std::nullopt) noexcept {
        try {
            state->outcome.set_value(
                CommandOutcome{state->id, status, std::move(error), std::move(task)});
        } catch (...) {
        }
    }

    template <typename Callback>
    Result<CommandHandle> enqueue(CommandKind kind, Callback callback) {
        std::lock_guard admission(admission_mutex);
        return enqueue_admitted(kind, std::move(callback));
    }

    // The admission lock spans dispatch AND future registration, so a finalizer
    // cannot miss an accepted command. Callbacks never hold that lock.
    template <typename Callback>
    Result<CommandHandle> enqueue_admitted(CommandKind kind, Callback callback) {
        const auto current = runtime_state.load();
        if (current != RuntimeState::Running && kind != CommandKind::ShutdownRuntime) {
            return make_error(ErrorCode::InvalidState, "runtime is not accepting this command");
        }
        auto handle_state = make_handle();
        handle_state->kind = kind;
        try {
            auto submission = executor.submit_on_with_handle(
                control_context, [this, kind, callback = std::move(callback), handle_state] {
                    struct ControlScope final {
                        const Impl *previous = active_control;
                        explicit ControlScope(const Impl *owner) { active_control = owner; }
                        ~ControlScope() { active_control = previous; }
                    } scope(this);
                    const auto sequence = ++control_sequence;
                    try {
                        callback(sequence, *handle_state);
                    } catch (const std::exception &exception) {
                        const auto failure = make_error(ErrorCode::Internal, exception.what());
                        set_receipt(handle_state, kind, ReceiptStatus::Accepted, sequence, failure);
                        set_outcome(handle_state, SettlementStatus::Failed, failure);
                    } catch (...) {
                        const auto failure =
                            make_error(ErrorCode::Internal, "command callback failed");
                        set_receipt(handle_state, kind, ReceiptStatus::Accepted, sequence, failure);
                        set_outcome(handle_state, SettlementStatus::Failed, failure);
                    }
                });
            auto submission_future = submission.future.share();
            if (!submission_future.valid()) {
                return make_error(ErrorCode::ResourceExhausted,
                                  "runtime command submission rejected", true);
            }
            if (submission_future.wait_for(std::chrono::milliseconds(0)) ==
                std::future_status::ready) {
                try {
                    submission_future.get();
                } catch (const kairo::CapacityExhaustedException &exception) {
                    auto failure = make_error(ErrorCode::ResourceExhausted, exception.what(), true);
                    set_receipt(handle_state, kind, ReceiptStatus::Rejected, 0, failure);
                    set_outcome(handle_state, SettlementStatus::Failed, failure);
                    return failure;
                } catch (const kairo::ExecutorStopping &exception) {
                    auto failure = make_error(ErrorCode::Unavailable, exception.what(), true);
                    set_receipt(handle_state, kind, ReceiptStatus::Rejected, 0, failure);
                    set_outcome(handle_state, SettlementStatus::Failed, failure);
                    return failure;
                } catch (const std::exception &) {
                    // The callback itself reports business failures through
                    // the Mira outcome; only facade admission/stopping is a
                    // submission error here.
                }
            }
            handle_state->submission_future = std::move(submission_future);
            {
                std::lock_guard lock(commands_mutex);
                commands.push_back(handle_state);
            }
            return CommandHandle(std::move(handle_state));
        } catch (const std::exception &exception) {
            return make_error(ErrorCode::ResourceExhausted, exception.what(), true);
        } catch (...) {
            return make_error(ErrorCode::ResourceExhausted, "runtime command submission rejected",
                              true);
        }
    }

    Result<CommandHandle> submit_shutdown_admitted() {
        auto command =
            enqueue_admitted(CommandKind::ShutdownRuntime, [this](std::uint64_t sequence,
                                                                  CommandHandle::State &state) {
                std::lock_guard lock(records_mutex);
                const auto handle = std::shared_ptr<CommandHandle::State>(&state, [](auto *) {});
                for (auto &[task_id, task] : tasks) {
                    if (!is_terminal(task.snapshot.state)) {
                        task.cancel(sequence);
                    }
                }
                std::optional<Error> failure;
                for (auto &[session_id, session] : sessions) {
                    if (is_terminal(session.state))
                        continue;
                    try {
                        auto released = session.environment->interrupt(make_control_context());
                        if (!released) {
                            if (!failure)
                                failure = released.error();
                            session.state = SessionState::Failed;
                        } else {
                            session.state = SessionState::Closed;
                        }
                    } catch (...) {
                        if (!failure)
                            failure = make_error(ErrorCode::Internal,
                                                 "environment interrupt threw during shutdown");
                        session.state = SessionState::Failed;
                    }
                }
                const auto target = failure ? RuntimeState::Failed : RuntimeState::Quiesced;
                if (!runtime_state.transition(RuntimeState::Stopping, target)) {
                    failure = make_error(ErrorCode::InvalidState,
                                         "runtime shutdown state transition rejected");
                }
                set_receipt(handle, CommandKind::ShutdownRuntime, ReceiptStatus::Accepted,
                            sequence);
                set_outcome(handle, failure ? SettlementStatus::Failed : SettlementStatus::Applied,
                            std::move(failure));
            });
        if (command)
            shutdown_command = command.value();
        return command;
    }

    Result<CommandHandle> request_shutdown_admitted() {
        const auto current = runtime_state.load();
        if (shutdown_command || current == RuntimeState::Stopped ||
            current == RuntimeState::Quiesced || current == RuntimeState::Stopping) {
            return make_error(ErrorCode::InvalidState, "runtime shutdown is already in progress");
        }
        if (!runtime_state.transition(current, RuntimeState::Stopping)) {
            return make_error(ErrorCode::InvalidState,
                              "runtime shutdown state transition rejected");
        }
        if (!executor_initialized) {
            return make_error(ErrorCode::InvalidState, "runtime was not initialized");
        }
        return submit_shutdown_admitted();
    }

    // Called only by the external finalizer after business admission closed.
    // A late facade rejection must settle handles whose callback never ran.
    void consume_commands() {
        std::vector<std::shared_ptr<CommandHandle::State>> pending;
        {
            std::lock_guard lock(commands_mutex);
            pending.swap(commands);
        }
        for (const auto &command : pending) {
            std::optional<Error> failure;
            try {
                if (!command->submission_future.valid()) {
                    failure =
                        make_error(ErrorCode::Internal, "command submission future is invalid");
                } else {
                    command->submission_future.get();
                }
            } catch (const kairo::CapacityExhaustedException &) {
                failure = make_error(ErrorCode::ResourceExhausted,
                                     "command submission was rejected", true);
            } catch (const kairo::ExecutorStopping &) {
                failure = make_error(ErrorCode::Unavailable, "command executor stopped", true);
            } catch (...) {
                failure = make_error(ErrorCode::Internal, "command submission failed");
            }
            if (failure) {
                set_receipt(command, command->kind, ReceiptStatus::Rejected, 0, failure);
                set_outcome(command, SettlementStatus::Failed, failure);
            }
        }
    }

    Result<CommandHandle> simple_task_command(CommandKind kind, TaskId task_id, TaskState target,
                                              bool only_idle = false) {
        return enqueue(kind, [this, kind, task_id, target, only_idle](std::uint64_t sequence,
                                                                      CommandHandle::State &state) {
            std::lock_guard lock(records_mutex);
            const auto handle = std::shared_ptr<CommandHandle::State>(&state, [](auto *) {});
            const auto found = tasks.find(task_id);
            if (found == tasks.end()) {
                const auto reason = make_error(ErrorCode::NotFound, "task was not found");
                set_receipt(handle, kind, ReceiptStatus::Rejected, sequence, reason);
                set_outcome(handle, SettlementStatus::Failed, reason);
                return;
            }
            auto &snapshot = found->second.snapshot;
            if ((only_idle && !found->second.awaiting_start()) ||
                (is_terminal(snapshot.state) && snapshot.state == target)) {
                set_receipt(handle, kind, ReceiptStatus::Accepted, sequence);
                set_outcome(handle, SettlementStatus::NoOp, std::nullopt, snapshot);
                return;
            }
            if (found->second.pending_completion && !is_terminal(snapshot.state) &&
                target != TaskState::Cancelled) {
                const auto reason = make_error(ErrorCode::ExecutionUncertain,
                                               "task completion is awaiting durable confirmation");
                set_receipt(handle, kind, ReceiptStatus::Rejected, sequence, reason);
                set_outcome(handle, SettlementStatus::Failed, reason, snapshot);
                return;
            }
            const auto via = [&](TaskState intermediate) {
                return valid_task_transition(snapshot.state, intermediate) &&
                       valid_task_transition(intermediate, target);
            };
            if (!valid_task_transition(snapshot.state, target) &&
                !(target == TaskState::Paused && via(TaskState::Pausing)) &&
                !(target == TaskState::Cancelled && via(TaskState::Cancelling))) {
                const auto reason =
                    make_error(ErrorCode::InvalidState, "task state transition is not allowed");
                set_receipt(handle, kind, ReceiptStatus::Rejected, sequence, reason);
                set_outcome(handle, SettlementStatus::Failed, reason, snapshot);
                return;
            }
            if (target == TaskState::Cancelled) {
                found->second.cancel(sequence);
            } else {
                const bool resuming = target == TaskState::Observing &&
                                      (snapshot.state == TaskState::Paused ||
                                       snapshot.state == TaskState::SuspendedForTakeover ||
                                       snapshot.state == TaskState::Recovering);
                if (resuming || target == TaskState::Paused || target == TaskState::Recovering) {
                    found->second.execution.reset();
                    ++snapshot.epoch;
                }
                snapshot.state = target;
                snapshot.control_sequence = sequence;
                snapshot.updated_at = Timestamp::now();
            }
            set_receipt(handle, kind, ReceiptStatus::Accepted, sequence);
            set_outcome(handle, SettlementStatus::Applied, std::nullopt, snapshot);
        });
    }

    Result<CommandHandle> complete_task(TaskId task_id, TaskOutcome outcome,
                                        bool only_idle = false) {
        return enqueue(CommandKind::CompleteTask, [this, task_id, outcome,
                                                   only_idle](std::uint64_t sequence,
                                                              CommandHandle::State &state) {
            std::unique_lock lock(records_mutex);
            const auto handle = std::shared_ptr<CommandHandle::State>(&state, [](auto *) {});
            const auto found = tasks.find(task_id);
            if (found == tasks.end()) {
                const auto reason = make_error(ErrorCode::NotFound, "task was not found");
                set_receipt(handle, CommandKind::CompleteTask, ReceiptStatus::Rejected, sequence,
                            reason);
                set_outcome(handle, SettlementStatus::Failed, reason);
                return;
            }
            auto &snapshot = found->second.snapshot;
            if (only_idle && !found->second.awaiting_start()) {
                set_receipt(handle, CommandKind::CompleteTask, ReceiptStatus::Accepted, sequence);
                set_outcome(handle, SettlementStatus::NoOp, std::nullopt, snapshot);
                return;
            }
            if (outcome.terminal_state != TaskState::Completed &&
                outcome.terminal_state != TaskState::Failed) {
                const auto reason =
                    make_error(ErrorCode::InvalidArgument,
                               "task completion requires the Completed or Failed terminal state");
                set_receipt(handle, CommandKind::CompleteTask, ReceiptStatus::Rejected, sequence,
                            reason);
                set_outcome(handle, SettlementStatus::Failed, reason, snapshot);
                return;
            }
            if (is_terminal(snapshot.state)) {
                // Terminal states are idempotent per state and never revive:
                // repeating the same settlement is a NoOp, a conflicting one
                // is rejected (RULE-03).
                const auto reason =
                    make_error(ErrorCode::InvalidState,
                               snapshot.state == outcome.terminal_state
                                   ? "task already settled in the requested terminal state"
                                   : "task already settled in a different terminal state");
                set_receipt(handle, CommandKind::CompleteTask,
                            snapshot.state == outcome.terminal_state ? ReceiptStatus::Accepted
                                                                     : ReceiptStatus::Rejected,
                            sequence, reason);
                set_outcome(handle,
                            snapshot.state == outcome.terminal_state ? SettlementStatus::NoOp
                                                                     : SettlementStatus::Failed,
                            reason, snapshot);
                return;
            }
            if (!task_state_path_exists(snapshot.state, outcome.terminal_state)) {
                const auto reason =
                    make_error(ErrorCode::InvalidState,
                               "no legal task transition path to the requested terminal state");
                set_receipt(handle, CommandKind::CompleteTask, ReceiptStatus::Rejected, sequence,
                            reason);
                set_outcome(handle, SettlementStatus::Failed, reason, snapshot);
                return;
            }
            auto &task = found->second;
            auto candidate = snapshot;
            candidate.state = outcome.terminal_state;
            ++candidate.epoch;
            candidate.terminal_outcome = outcome;
            candidate.control_sequence = sequence;
            candidate.updated_at = Timestamp::now();
            Result<void> recorded;
            if (task.completion_recorder)
                recorded = record_task_completion(task, candidate, lock);
            if (!recorded) {
                set_receipt(handle, CommandKind::CompleteTask, ReceiptStatus::Rejected, sequence,
                            recorded.error());
                set_outcome(handle, SettlementStatus::Failed, recorded.error(), snapshot);
                return;
            }
            task.execution.reset();
            snapshot = std::move(candidate);
            task.pending_completion.reset();
            task.completion_recorder = {};
            set_receipt(handle, CommandKind::CompleteTask, ReceiptStatus::Accepted, sequence);
            set_outcome(handle, SettlementStatus::Applied, std::nullopt, snapshot);
        });
    }

    Result<void> record_task_completion(TaskRecord &task, TaskSnapshot &candidate,
                                        std::unique_lock<std::mutex> &lock) {
        if (!task.record_terminal && candidate.state == TaskState::Failed) {
            if (task.pending_completion)
                return make_error(ErrorCode::ExecutionUncertain,
                                  "task completion is awaiting durable confirmation");
            return {};
        }
        if (!task.record_terminal && candidate.terminal_outcome->error)
            return make_error(ErrorCode::InvalidArgument,
                              "verified task completion cannot include an error");
        const auto session = sessions.find(task.session_id);
        if (session == sessions.end() ||
            (!task.record_terminal && session->second.state != SessionState::Autonomous))
            return make_error(ErrorCode::InvalidState, "session is not autonomous");
        if (task.pending_completion && task.pending_completion->terminal != candidate.state)
            return make_error(ErrorCode::ExecutionUncertain,
                              "another terminal outcome is awaiting durable confirmation");
        task.execution.reset();
        if (!task.pending_completion)
            task.pending_completion = TaskRecord::PendingCompletion{
                candidate.state, {candidate.updated_at.wall, candidate.control_sequence}};
        if (!task.record_terminal)
            candidate.completion_evidence = task.pending_completion->evidence;
        const auto tenant = session->second.principal.tenant_id;
        const auto user = session->second.principal.user_id;
        // Only this serial lane can mutate the record. Synchronous operation
        // admission is fenced by pending_completion while readers remain live.
        lock.unlock();
        Result<void> recorded;
        try {
            recorded = task.completion_recorder(candidate, tenant, user);
        } catch (...) {
            recorded = make_error(ErrorCode::Internal, "task completion recorder failed");
        }
        lock.lock();
        return recorded;
    }
};

} // namespace mira
