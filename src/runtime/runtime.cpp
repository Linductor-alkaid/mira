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



MiraRuntime::MiraRuntime(kairo::Executor &executor, std::optional<RuntimeId> stable_runtime_id)
    : impl_(std::make_unique<Impl>(executor, stable_runtime_id)) {}

MiraRuntime::~MiraRuntime() {
    try {
        // A borrowed Executor cannot provide a final global join for us.
        do {
            (void)finish_shutdown();
        } while (!impl_->final_report && Impl::active_control != impl_.get());
    } catch (...) {
    }
}

Result<void> MiraRuntime::initialize() {
    std::lock_guard admission(impl_->admission_mutex);
    if (!impl_->runtime_state.transition(RuntimeState::Constructed, RuntimeState::Initializing)) {
        return make_error(ErrorCode::InvalidState, "runtime was already initialized or stopped");
    }
    // A submission would lazily initialize an unstarted host Executor.
    const auto status = impl_->executor.get_completion_status();
    impl_->runtime_initialized = status.is_initialized && status.is_running;
    const auto target = impl_->runtime_initialized ? RuntimeState::Running : RuntimeState::Failed;
    if (!impl_->runtime_state.transition(RuntimeState::Initializing, target)) {
        return make_error(ErrorCode::InvalidState,
                          "runtime initialization state transition rejected");
    }
    if (!impl_->runtime_initialized)
        return make_error(ErrorCode::InvalidState, "runtime requires a running external Executor");
    return Result<void>{};
}

Result<void> MiraRuntime::configure_task_agent_runtime(TaskAgentRuntimeConfig config) {
    if (!config.models || !config.events || !config.artifacts) {
        return make_error(
            ErrorCode::InvalidArgument,
            "task agent runtime requires profile, model factory, event and artifact services");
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
        // Memory is configured first by the managed service. Pass the same
        // owner into task execution; task recording must not create a second
        // memory service or a task-local maintenance path.
        if (impl_->memory_agent) {
            config.memory_agent = impl_->memory_agent;
            if (const auto principal = deployment_principal())
                config.memory_principal = *principal;
        }
        impl_->task_agents = std::make_shared<TaskAgentRuntime>(
            *this, impl_->executor, impl_->runtime_id, std::move(config));
        if (impl_->agent_roles) {
            auto roles = impl_->agent_roles;
            impl_->task_agents->set_message_sender(
                [roles](AgentRole, std::string recipient, std::string content,
                        std::optional<WallTimePoint> send_at,
                        const OperationContext &caller) {
                    return roles->send_from_task(std::move(recipient), std::move(content), send_at,
                                                 caller);
                });
            roles->bind_task_runtime(impl_->task_agents);
        }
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
    if (!config.loop.outward || !config.loop.decision)
        return make_error(ErrorCode::InvalidArgument,
                          "agent role loop requires a registered profile and provider factory");
    const auto principal = deployment_principal();
    std::lock_guard admission(impl_->admission_mutex);
    if (impl_->runtime_state.load() != RuntimeState::Running) {
        return make_error(ErrorCode::InvalidState,
                          "agent role runtime can only be configured while Mira is running");
    }
    if (impl_->agent_roles)
        return make_error(ErrorCode::AlreadyExists, "agent role runtime is already configured");
    try {
        if (config.commitments && !principal)
            return make_error(ErrorCode::InvalidState,
                              "commitments require a deployment principal");
        auto roles = std::make_shared<AgentRoleRuntime>(impl_->executor, impl_->runtime_id,
                                                        std::move(config),
                                                        principal.value_or(PrincipalContext{}));
        if (auto initialized = roles->initialize(); !initialized)
            return initialized.error();
        if (impl_->memory_agent) {
            if (!principal)
                return make_error(ErrorCode::InvalidState,
                                  "memory-backed role runtime requires a deployment principal");
            if (auto bound = roles->bind_memory_agent_service(impl_->memory_agent, *principal);
                !bound)
                return bound.error();
        }
        impl_->agent_roles = std::move(roles);
        if (impl_->task_agents) {
            auto role_owner = impl_->agent_roles;
            impl_->task_agents->set_message_sender(
                [role_owner](AgentRole, std::string recipient, std::string content,
                        std::optional<WallTimePoint> send_at,
                        const OperationContext &caller) {
                    return role_owner->send_from_task(std::move(recipient), std::move(content),
                                                      send_at, caller);
                });
            role_owner->bind_task_runtime(impl_->task_agents);
        }
        impl_->agent_roles->resume_schedules();
    } catch (const std::exception &exception) {
        return make_error(ErrorCode::Internal, exception.what());
    } catch (...) {
        return make_error(ErrorCode::Internal, "agent role runtime construction failed");
    }
    return {};
}

Result<void> MiraRuntime::configure_memory_agent_service(MemoryAgentRuntimeConfig config) {
    if (!config.memory || !config.events)
        return make_error(ErrorCode::InvalidArgument,
                          "memory agent service requires memory and event stores");
    std::lock_guard admission(impl_->admission_mutex);
    if (impl_->runtime_state.load() != RuntimeState::Running) {
        return make_error(ErrorCode::InvalidState,
                          "memory agent service can only be configured while Mira is running");
    }
    if (impl_->memory_agent)
        return make_error(ErrorCode::AlreadyExists,
                          "memory agent service is already configured");
    try {
        if (config.model) {
            if (config.processor)
                return make_error(ErrorCode::InvalidArgument,
                                  "memory processor already configured");
            if (config.service.score_store)
                config.service.score_model = *config.model;
            config.processor = make_model_memory_agent(impl_->executor, std::move(*config.model));
        }
        auto service = std::make_shared<MemoryAgentService>(
            impl_->executor, std::move(config.memory), std::move(config.events), impl_->runtime_id,
            std::move(config.processor), std::move(config.service));
        if (auto initialized = service->initialize(); !initialized)
            return initialized.error();
        if (impl_->agent_roles) {
            const auto principal = deployment_principal();
            if (!principal)
                return make_error(ErrorCode::InvalidState,
                                  "memory-backed role runtime requires a deployment principal");
            if (auto bound = impl_->agent_roles->bind_memory_agent_service(service, *principal);
                !bound)
                return bound.error();
        }
        impl_->memory_agent = std::move(service);
    } catch (const std::exception &exception) {
        return make_error(ErrorCode::Internal, exception.what());
    } catch (...) {
        return make_error(ErrorCode::Internal, "memory agent service construction failed");
    }
    return {};
}

std::shared_ptr<AgentRoleRuntime> MiraRuntime::role_owner() const noexcept {
    std::lock_guard admission(impl_->admission_mutex);
    return impl_->agent_roles;
}

std::shared_ptr<MemoryAgentService> MiraRuntime::memory_agent_owner() const noexcept {
    std::lock_guard admission(impl_->admission_mutex);
    return impl_->memory_agent;
}

std::optional<PrincipalContext> MiraRuntime::deployment_principal() const {
    const std::lock_guard lock(impl_->records_mutex);
    if (impl_->environment_session) {
        const auto found = impl_->sessions.find(*impl_->environment_session);
        if (found != impl_->sessions.end())
            return found->second.principal;
    }
    if (impl_->sessions.size() == 1)
        return impl_->sessions.begin()->second.principal;
    return std::nullopt;
}

bool MiraRuntime::agent_role_runtime_configured() const noexcept {
    return static_cast<bool>(role_owner());
}

bool MiraRuntime::memory_agent_service_configured() const noexcept {
    return static_cast<bool>(memory_agent_owner());
}

Result<ExternalAgentReceipt>
MiraRuntime::accept_external_agent_message(ExternalAgentMessage message,
                                           const OperationContext &context) {
    std::shared_ptr<AgentRoleRuntime> roles;
    std::shared_ptr<TaskAgentRuntime> tasks;
    {
        std::lock_guard admission(impl_->admission_mutex);
        if (impl_->runtime_state.load() != RuntimeState::Running)
            return make_error(ErrorCode::InvalidState, "runtime is not accepting messages");
        roles = impl_->agent_roles;
        tasks = impl_->task_agents;
    }
    if (!roles)
        return make_error(ErrorCode::InvalidState, "agent role runtime is not configured");
    return roles->accept_external(std::move(message), context, std::move(tasks));
}

Result<void> MiraRuntime::close_agent_role_runtime(std::chrono::milliseconds timeout) {
    const auto owner = role_owner();
    if (!owner)
        return {};
    return owner->close(timeout);
}

Result<void> MiraRuntime::cancel_agent_role_turns() {
    const auto owner = role_owner();
    if (!owner)
        return {};
    return owner->request_cancel();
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
                                                        environment, config.principal});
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

Result<CommandHandle> MiraRuntime::advance_task_state(TaskId task_id, TaskState state) {
    return impl_->simple_task_command(CommandKind::AdvanceTask, task_id, state);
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
    if (found->second.snapshot.state == TaskState::Paused)
        return make_error(ErrorCode::InvalidState, "task is paused");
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

Result<std::shared_ptr<IEnvironment>> MiraRuntime::task_environment(TaskId task_id) const {
    std::lock_guard lock(impl_->records_mutex);
    const auto task = impl_->tasks.find(task_id);
    if (task == impl_->tasks.end())
        return make_error(ErrorCode::NotFound, "task was not found");
    const auto session = impl_->sessions.find(task->second.session_id);
    if (session == impl_->sessions.end() || !session->second.environment)
        return make_error(ErrorCode::InvalidState, "task environment is not available");
    return session->second.environment;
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
    return SessionSnapshot{found->second.id, found->second.state, found->second.principal};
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

ShutdownReport
MiraRuntime::finish_shutdown(std::optional<std::chrono::steady_clock::time_point> deadline) {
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
            // An unstarted runtime must not submit even a shutdown command.
            if (!requested && impl_->runtime_initialized)
                failure = requested.error();
        }
    }
    impl_->consume_commands();
    bool resubmitted = false;
    {
        std::lock_guard admission(impl_->admission_mutex);
        if (impl_->runtime_initialized && !impl_->shutdown_command &&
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
    // Role and task workers may still submit their final recording work.
    // Keep dependencies alive on a wait timeout. Only a fully drained shutdown
    // is cached, even if a completed operation itself failed with a deadline.
    const auto drained = [&](const Result<void> &closed) {
        if (closed)
            return true;
        if (closed.error().retryable && closed.error().code == ErrorCode::DeadlineExceeded)
            return false;
        if (!failure)
            failure = closed.error();
        return true;
    };
    const auto remaining = [&] {
        using namespace std::chrono;
        if (!deadline)
            return milliseconds{5000};
        return std::max(milliseconds::zero(),
                        duration_cast<milliseconds>(*deadline - steady_clock::now()));
    };
    if (auto roles = close_agent_role_runtime(remaining()); !drained(roles))
        return {false, state(), 0, roles.error().safe_message, true};
    if (auto tasks = close_task_agent_runtime(remaining()); !drained(tasks))
        return {false, state(), 0, tasks.error().safe_message, true};
    if (auto memory = memory_agent_owner()) {
        if (auto jobs = memory->close(remaining()); !drained(jobs))
            return {false, state(), 0, jobs.error().safe_message, true};
    }
    impl_->control_context.shutdown();
    auto current = impl_->runtime_state.load();
    if (current == RuntimeState::Stopping) {
        const auto target = failure ? RuntimeState::Failed : RuntimeState::Quiesced;
        if (!impl_->runtime_state.transition(current, target)) {
            failure = make_error(ErrorCode::InvalidState,
                                 "runtime finalization state transition rejected");
        }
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
