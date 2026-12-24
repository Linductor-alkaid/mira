#include <mira/runtime.hpp>
#include <mira/task_agent_runtime.hpp>
#include <mira/runtime_impl.hpp>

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
namespace {

template <typename T>
Result<T> wait_result(const std::shared_future<T> &future, std::chrono::milliseconds timeout) {
    if (!future.valid())
        return make_error(ErrorCode::InvalidState, "command handle is invalid");
    if (future.wait_for(timeout) != std::future_status::ready) {
        return make_error(ErrorCode::DeadlineExceeded, "command handle wait timed out", true);
    }
    return future.get();
}


} // namespace

CommandId CommandHandle::id() const noexcept { return state_ ? state_->id : CommandId{}; }

Result<CommandReceipt> CommandHandle::receipt(std::chrono::milliseconds timeout) const {
    if (!state_)
        return make_error(ErrorCode::InvalidState, "command handle is invalid");
    return wait_result(state_->receipt_future, timeout);
}

Result<CommandOutcome> CommandHandle::outcome(std::chrono::milliseconds timeout) const {
    if (!state_)
        return make_error(ErrorCode::InvalidState, "command handle is invalid");
    return wait_result(state_->outcome_future, timeout);
}



MiraRuntime::MiraRuntime(RuntimeConfig config) : impl_(std::make_unique<Impl>(config)) {}

MiraRuntime::~MiraRuntime() {
    try {
        (void)finish_shutdown();
    } catch (...) {
    }
}

Result<void> MiraRuntime::initialize() {
    std::lock_guard admission(impl_->admission_mutex);
    if (!impl_->runtime_state.transition(RuntimeState::Constructed, RuntimeState::Initializing)) {
        return make_error(ErrorCode::InvalidState, "runtime was already initialized or stopped");
    }
    std::optional<Error> failure;
    if (impl_->config.worker_threads == 0 || impl_->config.executor_queue_capacity == 0 ||
        impl_->config.max_in_flight == 0) {
        failure = make_error(ErrorCode::InvalidArgument, "runtime limits must be positive");
    } else {
        kairo::ExecutorConfig executor_config;
        executor_config.min_threads = impl_->config.worker_threads;
        executor_config.max_threads = impl_->config.worker_threads;
        executor_config.queue_capacity = impl_->config.executor_queue_capacity;
        executor_config.task_graph_retention_capacity = impl_->config.max_in_flight;
        executor_config.max_in_flight_tasks = impl_->config.max_in_flight;
        try {
            impl_->executor_initialized =
                static_cast<bool>(impl_->executor.initialize(executor_config));
            if (!impl_->executor_initialized) {
                failure =
                    make_error(ErrorCode::Unavailable, "executor initialization failed", true);
            }
        } catch (...) {
            failure = make_error(ErrorCode::Unavailable, "executor initialization threw", true);
        }
    }
    const auto target = failure ? RuntimeState::Failed : RuntimeState::Running;
    if (!impl_->runtime_state.transition(RuntimeState::Initializing, target)) {
        return make_error(ErrorCode::InvalidState,
                          "runtime initialization state transition rejected");
    }
    if (failure)
        return *failure;
    return Result<void>{};
}

Result<void> MiraRuntime::configure_task_agent_runtime(TaskAgentRuntimeConfig config) {
    if (config.profile.is_nil() || !config.events || !config.artifacts ||
        config.providers.empty() || !config.router.find(config.profile)) {
        return make_error(
            ErrorCode::InvalidArgument,
            "task agent runtime requires profile, model providers, event and artifact services");
    }
    std::lock_guard admission(impl_->admission_mutex);
    if (impl_->runtime_state.load() != RuntimeState::Running) {
        return make_error(ErrorCode::InvalidState,
                          "task agent runtime can only be configured while Mira is running");
    }
    if (impl_->task_agents) {
        return make_error(ErrorCode::AlreadyExists, "task agent runtime is already configured");
    }
    try {
        impl_->task_agents = std::make_shared<TaskAgentRuntime>(
            *this, impl_->executor, impl_->runtime_id, std::move(config));
    } catch (const std::exception &exception) {
        return make_error(ErrorCode::Internal, exception.what());
    } catch (...) {
        return make_error(ErrorCode::Internal, "task agent runtime construction failed");
    }
    return {};
}

Result<void> MiraRuntime::configure_agent_role_runtime(AgentRoleRuntimeConfig config) {
    if (!config.events)
        return make_error(ErrorCode::InvalidArgument,
                          "agent role runtime requires an event store");
    if (config.loop) {
        if (config.loop->profile.is_nil() || !config.loop->router.find(config.loop->profile) ||
            config.loop->providers.empty())
            return make_error(ErrorCode::InvalidArgument,
                              "agent role loop requires a registered profile and provider");
    }
    std::lock_guard admission(impl_->admission_mutex);
    if (impl_->runtime_state.load() != RuntimeState::Running) {
        return make_error(ErrorCode::InvalidState,
                          "agent role runtime can only be configured while Mira is running");
    }
    if (impl_->agent_roles)
        return make_error(ErrorCode::AlreadyExists, "agent role runtime is already configured");
    try {
        impl_->agent_roles = std::make_shared<AgentRoleRuntime>(
            *this, impl_->executor, impl_->runtime_id, std::move(config));
    } catch (const std::exception &exception) {
        return make_error(ErrorCode::Internal, exception.what());
    } catch (...) {
        return make_error(ErrorCode::Internal, "agent role runtime construction failed");
    }
    return {};
}

bool MiraRuntime::agent_role_runtime_configured() const noexcept {
    std::lock_guard admission(impl_->admission_mutex);
    return static_cast<bool>(impl_->agent_roles);
}

Result<ExternalAgentReceipt>
MiraRuntime::accept_external_agent_message(ExternalAgentMessage message,
                                           const OperationContext &context) {
    std::shared_ptr<AgentRoleRuntime> owner;
    {
        std::lock_guard admission(impl_->admission_mutex);
        owner = impl_->agent_roles;
    }
    if (!owner)
        return make_error(ErrorCode::InvalidState, "agent role runtime is not configured");
    return owner->accept_external(std::move(message), context);
}

Result<void> MiraRuntime::offer_agent_signal_to_decision(DecisionAgentSignal signal,
                                                          const OperationContext &context) {
    std::shared_ptr<AgentRoleRuntime> owner;
    {
        std::lock_guard admission(impl_->admission_mutex);
        owner = impl_->agent_roles;
    }
    if (!owner)
        return make_error(ErrorCode::InvalidState, "agent role runtime is not configured");
    return owner->offer_to_decision(std::move(signal), context);
}

Result<std::shared_future<Result<ConversationLoopResult>>>
MiraRuntime::advance_outward_agent(std::string input_id, const OperationContext &context) {
    std::shared_ptr<AgentRoleRuntime> owner;
    {
        std::lock_guard admission(impl_->admission_mutex);
        owner = impl_->agent_roles;
    }
    if (!owner)
        return make_error(ErrorCode::InvalidState, "agent role runtime is not configured");
    return owner->advance_outward(std::move(input_id), context);
}

Result<std::shared_future<Result<ConversationLoopResult>>>
MiraRuntime::advance_decision_agent(std::string input_id, const OperationContext &context) {
    std::shared_ptr<AgentRoleRuntime> owner;
    {
        std::lock_guard admission(impl_->admission_mutex);
        owner = impl_->agent_roles;
    }
    if (!owner)
        return make_error(ErrorCode::InvalidState, "agent role runtime is not configured");
    return owner->advance_decision(std::move(input_id), context);
}

Result<TaskAgentActivation>
MiraRuntime::dispatch_decision_task(TaskAgentActivationRequest request) {
    std::shared_ptr<AgentRoleRuntime> owner;
    {
        std::lock_guard admission(impl_->admission_mutex);
        owner = impl_->agent_roles;
    }
    if (!owner)
        return make_error(ErrorCode::InvalidState, "agent role runtime is not configured");
    return owner->dispatch_decision_task(std::move(request));
}

Result<void> MiraRuntime::offer_memory_agent_record(AgentRole source, std::string record_id,
                                                    std::string summary,
                                                    const OperationContext &context) {
    std::shared_ptr<AgentRoleRuntime> owner;
    {
        std::lock_guard admission(impl_->admission_mutex);
        owner = impl_->agent_roles;
    }
    if (!owner)
        return make_error(ErrorCode::InvalidState, "agent role runtime is not configured");
    return owner->offer_to_memory(source, std::move(record_id), std::move(summary), context);
}

AgentRoleContextSnapshot MiraRuntime::agent_role_context(AgentRole role) const {
    std::shared_ptr<AgentRoleRuntime> owner;
    {
        std::lock_guard admission(impl_->admission_mutex);
        owner = impl_->agent_roles;
    }
    if (!owner)
        return AgentRoleContextSnapshot{role, 0, {}};
    return owner->context_snapshot(role);
}

Result<void> MiraRuntime::close_agent_role_runtime(std::chrono::milliseconds timeout) {
    std::shared_ptr<AgentRoleRuntime> owner;
    {
        std::lock_guard admission(impl_->admission_mutex);
        owner = impl_->agent_roles;
    }
    if (!owner)
        return {};
    return owner->close(timeout);
}

Result<void> MiraRuntime::cancel_agent_role_turns() {
    std::shared_ptr<AgentRoleRuntime> owner;
    {
        std::lock_guard admission(impl_->admission_mutex);
        owner = impl_->agent_roles;
    }
    if (!owner)
        return {};
    return owner->request_cancel();
}

Result<void> MiraRuntime::request_agent_role_human_takeover() {
    std::shared_ptr<AgentRoleRuntime> owner;
    {
        std::lock_guard admission(impl_->admission_mutex);
        owner = impl_->agent_roles;
    }
    if (!owner)
        return {};
    return owner->request_human_takeover();
}

Result<void> MiraRuntime::release_agent_role_human_takeover() {
    std::shared_ptr<AgentRoleRuntime> owner;
    {
        std::lock_guard admission(impl_->admission_mutex);
        owner = impl_->agent_roles;
    }
    if (!owner)
        return {};
    return owner->release_human_takeover();
}

Result<TaskAgentActivation> MiraRuntime::activate_task_agent(TaskAgentActivationRequest request) {
    std::shared_ptr<TaskAgentRuntime> owner;
    {
        std::lock_guard admission(impl_->admission_mutex);
        owner = impl_->task_agents;
    }
    if (!owner) {
        return make_error(ErrorCode::InvalidState, "task agent runtime is not configured");
    }
    return owner->activate(std::move(request));
}

Result<TaskAgentActivation> MiraRuntime::activate_task_agent(TaskId task_id,
                                                             OperationContext context) {
    return activate_task_agent(
        TaskAgentActivationRequest{task_id, TaskAgentTrigger::Immediate, std::move(context)});
}

bool MiraRuntime::task_agent_runtime_configured() const noexcept {
    std::lock_guard admission(impl_->admission_mutex);
    return static_cast<bool>(impl_->task_agents);
}

Result<void> MiraRuntime::close_task_agent_runtime(std::chrono::milliseconds timeout) {
    std::shared_ptr<TaskAgentRuntime> owner;
    {
        std::lock_guard admission(impl_->admission_mutex);
        owner = impl_->task_agents;
    }
    if (!owner)
        return {};
    return owner->close(timeout);
}

Result<SessionId> MiraRuntime::initialize(std::shared_ptr<IEnvironment> environment,
                                          std::chrono::milliseconds command_wait,
                                          PrincipalContext principal) {
    if (!environment || command_wait <= std::chrono::milliseconds::zero())
        return make_error(ErrorCode::InvalidArgument,
                          "environment and positive command wait required");
    if (auto initialized = initialize(); !initialized)
        return initialized.error();
    const auto opened = open_session(std::move(environment), {.principal = std::move(principal)});
    const auto fail = [this](Error error) -> Result<SessionId> {
        if (!finish_shutdown().clean)
            return make_error(ErrorCode::Internal, "environment binding and shutdown failed");
        return error;
    };
    if (!opened)
        return fail(opened.error());
    const auto applied = opened.value().command.outcome(command_wait);
    if (!applied)
        return fail(applied.error());
    if (applied.value().status != SettlementStatus::Applied)
        return fail(applied.value().error.value_or(
            make_error(ErrorCode::InvalidState, "environment binding failed")));
    std::lock_guard lock(impl_->records_mutex);
    impl_->environment_session = opened.value().id;
    return opened.value().id;
}

Result<TaskSubmission> MiraRuntime::submit_task(TaskSpec task) {
    std::optional<SessionId> bound;
    {
        std::lock_guard lock(impl_->records_mutex);
        bound = impl_->environment_session;
    }
    if (!bound)
        return make_error(ErrorCode::InvalidState, "runtime has no bound environment");
    return submit_task(*bound, std::move(task));
}

Result<SessionSubmission> MiraRuntime::open_session(std::shared_ptr<IEnvironment> environment,
                                                    SessionConfig config) {
    if (!environment)
        return make_error(ErrorCode::InvalidArgument, "environment must not be null");
    if (config.stable_id && config.stable_id->is_nil())
        return make_error(ErrorCode::InvalidArgument, "stable session ID must not be nil");
    const auto session_id = config.stable_id ? *config.stable_id : SessionId::generate();
    auto command = impl_->enqueue(
        CommandKind::OpenSession, [this, session_id, environment = std::move(environment),
                                   config](std::uint64_t sequence, CommandHandle::State &state) {
            std::lock_guard lock(impl_->records_mutex);
            if (impl_->sessions.contains(session_id)) {
                const auto reason = make_error(ErrorCode::AlreadyExists, "session ID collision");
                Impl::set_receipt(std::shared_ptr<CommandHandle::State>(&state, [](auto *) {}),
                                  CommandKind::OpenSession, ReceiptStatus::Rejected, sequence,
                                  reason);
                Impl::set_outcome(std::shared_ptr<CommandHandle::State>(&state, [](auto *) {}),
                                  SettlementStatus::Failed, reason);
                return;
            }
            impl_->sessions.emplace(session_id,
                                    Impl::SessionRecord{session_id, SessionState::Autonomous,
                                                        environment, config.principal, 0});
            Impl::set_receipt(std::shared_ptr<CommandHandle::State>(&state, [](auto *) {}),
                              CommandKind::OpenSession, ReceiptStatus::Accepted, sequence);
            Impl::set_outcome(std::shared_ptr<CommandHandle::State>(&state, [](auto *) {}),
                              SettlementStatus::Applied);
        });
    if (!command)
        return command.error();
    return SessionSubmission{session_id, std::move(command).value()};
}

Result<TaskSubmission> MiraRuntime::submit_task(SessionId session_id, TaskSpec task) {
    return submit_task_impl(session_id, std::move(task), {}, {});
}

Result<TaskSubmission> MiraRuntime::submit_task(SessionId session_id, TaskSpec task,
                                                TaskAdmissionRecorder recorder) {
    if (!recorder || !task.admission_operation)
        return make_error(ErrorCode::InvalidArgument,
                          "durable admission requires a recorder and a stable operation");
    return submit_task_impl(session_id, std::move(task), std::move(recorder), {});
}

Result<TaskSubmission> MiraRuntime::submit_task(SessionId session_id, TaskSpec task,
                                                TaskAdmissionRecorder admission,
                                                TaskCompletionRecorder completion) {
    if (!admission || !completion || !task.admission_operation)
        return make_error(ErrorCode::InvalidArgument,
                          "durable task submission requires both recorders and a stable operation");
    return submit_task_impl(session_id, std::move(task), std::move(admission),
                            std::move(completion));
}

Result<TaskSubmission> MiraRuntime::submit_task_impl(SessionId session_id, TaskSpec task,
                                                     TaskAdmissionRecorder recorder,
                                                     TaskCompletionRecorder completion,
                                                     bool record_terminal) {
    if (task.goal.empty())
        return make_error(ErrorCode::InvalidArgument, "task goal must not be empty");
    if (task.admission_operation && task.admission_operation->is_nil())
        return make_error(ErrorCode::InvalidArgument, "task admission operation must not be nil");
    const auto task_id = TaskId::generate();
    auto command = impl_->enqueue(
        CommandKind::SubmitTask,
        [this, session_id, task_id, task = std::move(task), recorder = std::move(recorder),
         completion = std::move(completion),
         record_terminal](std::uint64_t sequence, CommandHandle::State &state) {
            std::unique_lock lock(impl_->records_mutex);
            const auto session = impl_->sessions.find(session_id);
            const auto handle = std::shared_ptr<CommandHandle::State>(&state, [](auto *) {});
            if (session == impl_->sessions.end() ||
                session->second.state != SessionState::Autonomous) {
                const auto reason =
                    make_error(ErrorCode::InvalidState, "session is not autonomous");
                Impl::set_receipt(handle, CommandKind::SubmitTask, ReceiptStatus::Rejected,
                                  sequence, reason);
                Impl::set_outcome(handle, SettlementStatus::Failed, reason);
                return;
            }
            if (impl_->tasks.contains(task_id)) {
                const auto reason = make_error(ErrorCode::AlreadyExists, "task ID collision");
                Impl::set_receipt(handle, CommandKind::SubmitTask, ReceiptStatus::Rejected,
                                  sequence, reason);
                Impl::set_outcome(handle, SettlementStatus::Failed, reason);
                return;
            }
            TaskSnapshot snapshot;
            snapshot.id = task_id;
            snapshot.session_id = session_id;
            snapshot.state = TaskState::Idle;
            snapshot.updated_at = Timestamp::now();
            snapshot.control_sequence = sequence;
            // The user constraints of the task are the ones it was created with
            // (M28/DEC-068 §4.5); later constraints travel through the loop input
            // seam.
            snapshot.user_constraints = task.user_constraints;
            snapshot.admission_operation = task.admission_operation;
            if (recorder) {
                const auto tenant = session->second.principal.tenant_id;
                const auto user = session->second.principal.user_id;
                lock.unlock();
                Result<void> recorded;
                try {
                    recorded = recorder(snapshot, tenant, user);
                } catch (...) {
                    recorded = make_error(ErrorCode::Internal, "task admission recorder failed");
                }
                if (!recorded) {
                    Impl::set_receipt(handle, CommandKind::SubmitTask, ReceiptStatus::Rejected,
                                      sequence, recorded.error());
                    Impl::set_outcome(handle, SettlementStatus::Failed, recorded.error());
                    return;
                }
                lock.lock();
            }
            impl_->tasks.emplace(
                task_id,
                Impl::TaskRecord{snapshot, task.goal, session_id, completion, {}, record_terminal});
            Impl::set_receipt(handle, CommandKind::SubmitTask, ReceiptStatus::Accepted, sequence);
            Impl::set_outcome(handle, SettlementStatus::Applied, std::nullopt, snapshot);
        });
    if (!command)
        return command.error();
    return TaskSubmission{task_id, std::move(command).value()};
}

Result<TaskSubmission> MiraRuntime::submit_task_with_settlement(SessionId session, TaskSpec task,
                                                                TaskCompletionRecorder completion) {
    return submit_task_impl(session, std::move(task), {}, std::move(completion), true);
}

Result<CommandHandle> MiraRuntime::pause_task(TaskId task_id) {
    return impl_->simple_task_command(CommandKind::PauseTask, task_id, TaskState::Paused);
}

Result<CommandHandle> MiraRuntime::resume_task(TaskId task_id) {
    return impl_->simple_task_command(CommandKind::ResumeTask, task_id, TaskState::Observing);
}

Result<CommandHandle> MiraRuntime::cancel_task(TaskId task_id) {
    return impl_->simple_task_command(CommandKind::CancelTask, task_id, TaskState::Cancelled);
}

Result<CommandHandle> MiraRuntime::begin_task_recovery(TaskId task_id) {
    return impl_->simple_task_command(CommandKind::BeginTaskRecovery, task_id,
                                      TaskState::Recovering);
}

Result<CommandHandle> MiraRuntime::complete_task(TaskId task_id, TaskOutcome outcome) {
    return impl_->complete_task(task_id, outcome);
}

Result<CommandHandle> MiraRuntime::reject_task_start(TaskId task_id, Error reason) {
    if (reason.code == ErrorCode::Cancelled)
        return impl_->simple_task_command(CommandKind::CancelTask, task_id, TaskState::Cancelled,
                                          true);
    return impl_->complete_task(task_id, {TaskState::Failed, std::move(reason)}, true);
}

Result<CommandHandle> MiraRuntime::request_human_takeover(SessionId session_id) {
    return impl_->enqueue(CommandKind::RequestTakeover, [this,
                                                         session_id](std::uint64_t sequence,
                                                                     CommandHandle::State &state) {
        std::lock_guard lock(impl_->records_mutex);
        const auto found = impl_->sessions.find(session_id);
        const auto handle = std::shared_ptr<CommandHandle::State>(&state, [](auto *) {});
        if (found == impl_->sessions.end()) {
            const auto reason = make_error(ErrorCode::NotFound, "session was not found");
            Impl::set_receipt(handle, CommandKind::RequestTakeover, ReceiptStatus::Rejected,
                              sequence, reason);
            Impl::set_outcome(handle, SettlementStatus::Failed, reason);
            return;
        }
        auto &session = found->second;
        if (session.state == SessionState::HumanControlled ||
            session.state == SessionState::TakeoverPending) {
            Impl::set_receipt(handle, CommandKind::RequestTakeover, ReceiptStatus::Accepted,
                              sequence);
            Impl::set_outcome(handle, SettlementStatus::NoOp);
            return;
        }
        if (!valid_session_transition(session.state, SessionState::TakeoverPending)) {
            const auto reason =
                make_error(ErrorCode::InvalidState, "session cannot enter takeover");
            Impl::set_receipt(handle, CommandKind::RequestTakeover, ReceiptStatus::Rejected,
                              sequence, reason);
            Impl::set_outcome(handle, SettlementStatus::Failed, reason);
            return;
        }
        session.state = SessionState::TakeoverPending;
        for (auto &[task_id, task] : impl_->tasks) {
            if (task.session_id != session_id || is_terminal(task.snapshot.state))
                continue;
            if (valid_task_transition(task.snapshot.state, TaskState::TakeoverSettling)) {
                task.execution.reset();
                task.snapshot.state = TaskState::TakeoverSettling;
                task.snapshot.epoch++;
                task.snapshot.state = TaskState::SuspendedForTakeover;
                task.snapshot.control_sequence = sequence;
                task.snapshot.updated_at = Timestamp::now();
            }
        }
        session.state = SessionState::HumanControlled;
        // Takeover must converge autonomous activity, not just block new
        // actions: the best-effort platform release drops in-flight input and
        // unblocks environment waits (AGENTS.md Human Takeover contract).
        // Idempotent by the IEnvironment::interrupt contract, so a NoOp
        // environment is unaffected.
        static_cast<void>(session.environment->interrupt(make_control_context()));
        Impl::set_receipt(handle, CommandKind::RequestTakeover, ReceiptStatus::Accepted, sequence);
        Impl::set_outcome(handle, SettlementStatus::Applied);
    });
}

Result<CommandHandle> MiraRuntime::release_human_takeover(SessionId session_id) {
    return impl_->enqueue(CommandKind::ReleaseTakeover, [this,
                                                         session_id](std::uint64_t sequence,
                                                                     CommandHandle::State &state) {
        std::lock_guard lock(impl_->records_mutex);
        const auto found = impl_->sessions.find(session_id);
        const auto handle = std::shared_ptr<CommandHandle::State>(&state, [](auto *) {});
        if (found == impl_->sessions.end()) {
            const auto reason = make_error(ErrorCode::NotFound, "session was not found");
            Impl::set_receipt(handle, CommandKind::ReleaseTakeover, ReceiptStatus::Rejected,
                              sequence, reason);
            Impl::set_outcome(handle, SettlementStatus::Failed, reason);
            return;
        }
        auto &session = found->second;
        if (session.state == SessionState::Autonomous) {
            Impl::set_receipt(handle, CommandKind::ReleaseTakeover, ReceiptStatus::Accepted,
                              sequence);
            Impl::set_outcome(handle, SettlementStatus::NoOp);
            return;
        }
        if (session.state != SessionState::HumanControlled ||
            !valid_session_transition(session.state, SessionState::Resuming)) {
            const auto reason =
                make_error(ErrorCode::InvalidState, "session is not human controlled");
            Impl::set_receipt(handle, CommandKind::ReleaseTakeover, ReceiptStatus::Rejected,
                              sequence, reason);
            Impl::set_outcome(handle, SettlementStatus::Failed, reason);
            return;
        }
        session.state = SessionState::Resuming;
        ++session.environment_epoch;
        for (auto &[task_id, task] : impl_->tasks) {
            if (task.session_id != session_id ||
                task.snapshot.state != TaskState::SuspendedForTakeover)
                continue;
            task.snapshot.state = TaskState::Observing;
            task.snapshot.epoch++;
            task.snapshot.environment_epoch = session.environment_epoch;
            task.snapshot.control_sequence = sequence;
            task.snapshot.updated_at = Timestamp::now();
        }
        session.state = SessionState::Autonomous;
        Impl::set_receipt(handle, CommandKind::ReleaseTakeover, ReceiptStatus::Accepted, sequence);
        Impl::set_outcome(handle, SettlementStatus::Applied);
    });
}

Result<CommandHandle> MiraRuntime::close_session(SessionId session_id) {
    return impl_->enqueue(CommandKind::CloseSession, [this,
                                                      session_id](std::uint64_t sequence,
                                                                  CommandHandle::State &state) {
        std::lock_guard lock(impl_->records_mutex);
        const auto found = impl_->sessions.find(session_id);
        const auto handle = std::shared_ptr<CommandHandle::State>(&state, [](auto *) {});
        if (found == impl_->sessions.end()) {
            const auto reason = make_error(ErrorCode::NotFound, "session was not found");
            Impl::set_receipt(handle, CommandKind::CloseSession, ReceiptStatus::Rejected, sequence,
                              reason);
            Impl::set_outcome(handle, SettlementStatus::Failed, reason);
            return;
        }
        auto &session = found->second;
        if (session.state == SessionState::Closed) {
            Impl::set_receipt(handle, CommandKind::CloseSession, ReceiptStatus::Accepted, sequence);
            Impl::set_outcome(handle, SettlementStatus::NoOp);
            return;
        }
        if (!valid_session_transition(session.state, SessionState::Closing)) {
            const auto reason = make_error(ErrorCode::InvalidState, "session cannot be closed");
            Impl::set_receipt(handle, CommandKind::CloseSession, ReceiptStatus::Rejected, sequence,
                              reason);
            Impl::set_outcome(handle, SettlementStatus::Failed, reason);
            return;
        }
        session.state = SessionState::Closing;
        for (auto &[task_id, task] : impl_->tasks) {
            if (task.session_id != session_id || is_terminal(task.snapshot.state))
                continue;
            task.cancel(sequence);
        }
        // Interrupt is best effort at close; an already stopped environment
        // is expected and must not fail the close command.
        static_cast<void>(session.environment->interrupt(make_control_context()));
        session.state = SessionState::Closed;
        Impl::set_receipt(handle, CommandKind::CloseSession, ReceiptStatus::Accepted, sequence);
        Impl::set_outcome(handle, SettlementStatus::Applied);
    });
}

Result<CommandHandle> MiraRuntime::request_shutdown() {
    std::lock_guard admission(impl_->admission_mutex);
    return impl_->request_shutdown_admitted();
}

Result<MiraRuntime::TaskExecution> MiraRuntime::claim_task(const OperationContext &execution) {
    if (Impl::active_control == impl_.get())
        return make_error(ErrorCode::InvalidState, "cannot wait on the current control lane");
    if (execution.cancelled())
        return make_error(ErrorCode::Cancelled, "task start was cancelled");
    const auto limit = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    const auto deadline = std::min(limit, execution.deadline.value_or(limit));
    auto work = std::make_shared<std::optional<TaskExecution>>();
    constexpr auto kind = CommandKind::StartTask;
    auto command =
        impl_->enqueue(kind, [this, deadline, id = execution.task, session = execution.session,
                              epoch = execution.task_epoch, operation = execution.operation,
                              work](std::uint64_t sequence, CommandHandle::State &state) {
            std::lock_guard lock(impl_->records_mutex);
            const auto handle = std::shared_ptr<CommandHandle::State>(&state, [](auto *) {});
            const auto found = impl_->tasks.find(id);
            if (std::chrono::steady_clock::now() >= deadline) {
                const auto reason = make_error(ErrorCode::DeadlineExceeded, "task start expired");
                Impl::set_receipt(handle, kind, ReceiptStatus::Rejected, sequence, reason);
                Impl::set_outcome(handle, SettlementStatus::Failed, reason);
                return;
            }
            if (found == impl_->tasks.end() || !found->second.awaiting_start() ||
                found->second.session_id != session || found->second.snapshot.epoch != epoch ||
                !valid_task_transition(found->second.snapshot.state, TaskState::Observing)) {
                const auto reason =
                    make_error(ErrorCode::InvalidState, "task is not awaiting this execution");
                Impl::set_receipt(handle, kind, ReceiptStatus::Rejected, sequence, reason);
                Impl::set_outcome(handle, SettlementStatus::Failed, reason);
                return;
            }
            auto &task = found->second;
            auto &snapshot = task.snapshot;
            auto active = std::make_shared<const OperationId>(operation);
            work->emplace(task.goal, snapshot.user_constraints, active);
            task.execution = std::move(active);
            snapshot.state = TaskState::Observing;
            snapshot.control_sequence = sequence;
            snapshot.updated_at = Timestamp::now();
            Impl::set_receipt(handle, kind, ReceiptStatus::Accepted, sequence);
            Impl::set_outcome(handle, SettlementStatus::Applied);
        });
    if (!command)
        return command.error();
    const auto &outcome = command.value().state_->outcome_future;
    if (outcome.wait_until(deadline) != std::future_status::ready) {
        // The control lane checks the same deadline under this lock. A committed claim wins.
        std::lock_guard lock(impl_->records_mutex);
        if (!*work)
            return make_error(ErrorCode::DeadlineExceeded, "task start expired");
    } else if (const auto &failure = outcome.get().error)
        return *failure;
    return std::move(work->value());
}

Result<OperationKey> MiraRuntime::begin_operation(TaskId task_id, StepId step_id) {
    std::lock_guard admission(impl_->admission_mutex);
    if (impl_->runtime_state.load() != RuntimeState::Running) {
        return make_error(ErrorCode::InvalidState, "runtime is not accepting operations");
    }
    std::lock_guard lock(impl_->records_mutex);
    const auto found = impl_->tasks.find(task_id);
    if (found == impl_->tasks.end())
        return make_error(ErrorCode::NotFound, "task was not found");
    if (is_terminal(found->second.snapshot.state))
        return make_error(ErrorCode::InvalidState, "task is terminal");
    if (found->second.pending_completion)
        return make_error(ErrorCode::ExecutionUncertain,
                          "task completion is awaiting durable confirmation");
    const auto state = found->second.snapshot.state;
    if (state == TaskState::Paused || state == TaskState::SuspendedForTakeover) {
        // Paused and taken-over tasks admit no new autonomous work: the user
        // has withdrawn the environment from the agent, so an accepted
        // operation here would dispatch new actions behind their back.
        return make_error(ErrorCode::InvalidState,
                          "task is paused or under human takeover; no new operations are admitted");
    }
    OperationKey key{task_id, found->second.snapshot.epoch, step_id, OperationId::generate()};
    impl_->operations.emplace(key.operation_id,
                              Impl::OperationRecord{key, OperationState::Submitted});
    return key;
}

Result<CommandHandle> MiraRuntime::admit_operation_completion(const OperationKey &key) {
    return impl_->enqueue(CommandKind::OperationCompletion, [this,
                                                             key](std::uint64_t sequence,
                                                                  CommandHandle::State &state) {
        std::lock_guard lock(impl_->records_mutex);
        const auto handle = std::shared_ptr<CommandHandle::State>(&state, [](auto *) {});
        const auto operation = impl_->operations.find(key.operation_id);
        const auto task = impl_->tasks.find(key.task_id);
        if (operation == impl_->operations.end() || task == impl_->tasks.end()) {
            const auto reason = make_error(ErrorCode::NotFound, "operation or task was not found");
            Impl::set_receipt(handle, CommandKind::OperationCompletion, ReceiptStatus::Rejected,
                              sequence, reason);
            Impl::set_outcome(handle, SettlementStatus::Failed, reason);
            return;
        }
        if (operation->second.state == OperationState::Settled) {
            const auto reason =
                make_error(ErrorCode::InvalidState, "operation completion is duplicate");
            Impl::set_receipt(handle, CommandKind::OperationCompletion, ReceiptStatus::Accepted,
                              sequence);
            Impl::set_outcome(handle, SettlementStatus::NoOp, reason, task->second.snapshot);
            return;
        }
        if (task->second.pending_completion || task->second.snapshot.epoch != key.task_epoch ||
            task->second.snapshot.state == TaskState::Cancelled ||
            task->second.snapshot.state == TaskState::Completed ||
            task->second.snapshot.state == TaskState::Failed) {
            operation->second.state = OperationState::Settled;
            const auto reason =
                make_error(ErrorCode::StaleObservation, "stale operation completion ignored");
            Impl::set_receipt(handle, CommandKind::OperationCompletion, ReceiptStatus::Accepted,
                              sequence);
            Impl::set_outcome(handle, SettlementStatus::NoOp, reason, task->second.snapshot);
            return;
        }
        operation->second.state = OperationState::Settled;
        task->second.snapshot.control_sequence = sequence;
        task->second.snapshot.updated_at = Timestamp::now();
        Impl::set_receipt(handle, CommandKind::OperationCompletion, ReceiptStatus::Accepted,
                          sequence);
        Impl::set_outcome(handle, SettlementStatus::Applied, std::nullopt, task->second.snapshot);
    });
}

Result<TaskSnapshot> MiraRuntime::task_snapshot(TaskId task_id) const {
    std::lock_guard lock(impl_->records_mutex);
    const auto found = impl_->tasks.find(task_id);
    if (found == impl_->tasks.end())
        return make_error(ErrorCode::NotFound, "task was not found");
    return found->second.snapshot;
}

Result<SessionSnapshot> MiraRuntime::session_snapshot(SessionId session_id) const {
    std::lock_guard lock(impl_->records_mutex);
    const auto found = impl_->sessions.find(session_id);
    if (found == impl_->sessions.end())
        return make_error(ErrorCode::NotFound, "session was not found");
    return SessionSnapshot{found->second.id, found->second.state, found->second.environment_epoch,
                           found->second.principal};
}

RuntimeState MiraRuntime::state() const noexcept { return impl_->runtime_state.load(); }

SchedulingMetricsSnapshot MiraRuntime::scheduling_metrics() const {
    const auto metrics = impl_->executor.get_scheduling_metrics();
    return SchedulingMetricsSnapshot{
        .accepted = metrics.accepted_count,
        .accepted_degraded = metrics.accepted_degraded_count,
        .rejected = metrics.rejected_count,
        .deadline_rejected = metrics.deadline_rejected_count,
        .backend_unavailable_rejected = metrics.backend_unavailable_rejected_count,
        .capacity_rejected = metrics.capacity_rejected_count,
        .resource_rejected = metrics.resource_rejected_count,
        .affinity_mismatch = metrics.affinity_mismatch_count,
        .deadline_missed = metrics.deadline_missed_count,
        .feedback_reported = metrics.feedback_reported_count,
        .adaptive_history = metrics.adaptive_history_count,
        .load_shedding_rejected = metrics.load_shedding_rejected_count,
        .priority_promoted = metrics.priority_promoted_count,
    };
}

ShutdownReport MiraRuntime::finish_shutdown() {
    // Check before either mutex: callbacks may already own records_mutex and
    // an external finalizer may be waiting for this very callback.
    if (Impl::active_control == impl_.get()) {
        return {false, state(), 0,
                "finish_shutdown requires an external owner; pending commands not scanned"};
    }
    std::lock_guard finalizer(impl_->finalizer_mutex);
    if (impl_->final_report)
        return *impl_->final_report;
    std::optional<Error> failure;
    {
        std::lock_guard admission(impl_->admission_mutex);
        const auto current = impl_->runtime_state.load();
        if (current == RuntimeState::Constructed || current == RuntimeState::Running ||
            (current == RuntimeState::Failed && !impl_->shutdown_command)) {
            auto requested = impl_->request_shutdown_admitted();
            // No executor means no command is needed and no lazy submission.
            if (!requested && impl_->executor_initialized)
                failure = requested.error();
        }
    }
    impl_->consume_commands();
    bool resubmitted = false;
    {
        std::lock_guard admission(impl_->admission_mutex);
        if (impl_->executor_initialized && !impl_->shutdown_command &&
            impl_->runtime_state.load() == RuntimeState::Stopping) {
            resubmitted = true;
            auto barrier = impl_->submit_shutdown_admitted();
            if (!barrier)
                failure = barrier.error();
            else
                failure.reset();
        }
    }
    impl_->consume_commands();
    if (impl_->shutdown_command) {
        auto outcome = impl_->shutdown_command->outcome(std::chrono::milliseconds(0));
        if (!outcome)
            failure = outcome.error();
        else if (outcome.value().status == SettlementStatus::Failed) {
            failure = outcome.value().error.value_or(
                make_error(ErrorCode::Internal, "runtime shutdown command failed"));
        }
    }
    if (auto closed = close_agent_role_runtime(std::chrono::seconds(5)); !closed && !failure)
        failure = closed.error();
    if (auto closed = close_task_agent_runtime(std::chrono::seconds(5)); !closed && !failure)
        failure = closed.error();
    impl_->control_context.shutdown();
    auto current = impl_->runtime_state.load();
    if (current == RuntimeState::Stopping) {
        const auto target = failure ? RuntimeState::Failed : RuntimeState::Quiesced;
        if (!impl_->runtime_state.transition(current, target)) {
            failure = make_error(ErrorCode::InvalidState,
                                 "runtime finalization state transition rejected");
        }
    }
    const auto shutdown_result = impl_->executor.shutdown(true);
    if (shutdown_result != kairo::ShutdownResult::Completed) {
        return {false, state(), 0, "executor requires final shutdown from an external owner"};
    }
    current = impl_->runtime_state.load();
    if (!failure && current == RuntimeState::Quiesced) {
        if (!impl_->runtime_state.transition(current, RuntimeState::Stopped)) {
            failure = make_error(ErrorCode::InvalidState, "runtime stopped transition rejected");
        }
    }
    const bool clean = !failure && state() == RuntimeState::Stopped;
    impl_->final_report = ShutdownReport{
        clean, state(), 0,
        failure ? (resubmitted ? "shutdown admission retry failed: " + failure->safe_message
                               : failure->safe_message)
                : (resubmitted ? "runtime stopped after shutdown admission retry"
                               : (clean ? "runtime stopped" : "runtime shutdown failed"))};
    return *impl_->final_report;
}

} // namespace mira
