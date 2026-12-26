#pragma once

#include <mira/agent_role_runtime.hpp>
#include <mira/core_contracts.hpp>
#include <mira/environment.hpp>
#include <mira/memory_agent.hpp>
#include <mira/security.hpp>
#include <mira/task_agent_runtime.hpp>

#include <chrono>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace mira {

struct RuntimeConfig final {
    std::size_t worker_threads = 2;
    std::size_t executor_queue_capacity = 64;
    std::size_t max_in_flight = 1024;
    // Stable identity for durable event recovery across Runtime reconstruction.
    // When absent, each Runtime instance gets a fresh process/runtime identity.
    std::optional<RuntimeId> stable_runtime_id{};
};

// Dependencies used by MiraRuntime to create and own exactly one memory service.
// The Runtime supplies its Executor; callers only supply durable memory, events,
// and the processor/configuration policy.
struct MemoryAgentRuntimeConfig final {
    std::shared_ptr<IMemory> memory;
    std::shared_ptr<IEventStore> events;
    MemoryAgentProcessor processor;
    MemoryAgentConfig service;
};

struct SessionConfig final {
    PrincipalContext principal;
    // Trusted host may reopen its own durable conversation ID in a fresh Runtime.
    // The host must verify ownership before supplying it. Tasks are always new.
    std::optional<SessionId> stable_id{};
};

struct TaskSpec final {
    std::string goal;
    // The user constraints that bound the task from the start (M28/DEC-068
    // §4.5). Append-only: the meaning of `goal` is unchanged, and a
    // constraint added later is delivered through the loop input seam rather
    // than by rewriting the goal.
    std::vector<std::string> user_constraints;
    // Stable host operation associated with this admission, when available.
    std::optional<OperationId> admission_operation = {};
};

struct ShutdownReport final {
    bool clean = false;
    RuntimeState state = RuntimeState::Constructed;
    std::size_t pending_commands = 0;
    std::string diagnostic;
};

// Mirror of the Executor's cumulative scheduling counters (kairo 0.7.0
// `get_scheduling_metrics()`): routing decisions by status/reason, execution
// deadline misses and scheduler feedback counts. Counters are monotonic from
// Executor construction; safe before initialize() and after shutdown. Fields
// are individually sampled, not a transactional snapshot or queue-depth gauge.
// Serial command admission and callback failures are not routing decisions:
// consume command results/ShutdownReport even when these counters are zero.
struct SchedulingMetricsSnapshot final {
    std::uint64_t accepted = 0;
    std::uint64_t accepted_degraded = 0;
    std::uint64_t rejected = 0;
    std::uint64_t deadline_rejected = 0;
    std::uint64_t backend_unavailable_rejected = 0;
    std::uint64_t capacity_rejected = 0;
    std::uint64_t resource_rejected = 0;
    std::uint64_t affinity_mismatch = 0;
    std::uint64_t deadline_missed = 0;
    std::uint64_t feedback_reported = 0;
    std::uint64_t adaptive_history = 0;
    std::uint64_t load_shedding_rejected = 0;
    std::uint64_t priority_promoted = 0;
};

class CommandHandle final {
  public:
    CommandHandle() = default;
    [[nodiscard]] bool valid() const noexcept { return static_cast<bool>(state_); }
    [[nodiscard]] CommandId id() const noexcept;
    [[nodiscard]] Result<CommandReceipt> receipt(std::chrono::milliseconds timeout) const;
    [[nodiscard]] Result<CommandOutcome> outcome(std::chrono::milliseconds timeout) const;

  private:
    struct State;
    explicit CommandHandle(std::shared_ptr<State> state) : state_(std::move(state)) {}
    friend class MiraRuntime;
    std::shared_ptr<State> state_;
};

struct SessionSubmission final {
    SessionId id;
    CommandHandle command;
};

struct TaskSubmission final {
    TaskId id;
    CommandHandle command;
};

// Bounded local persistence before the task becomes visible. Invoked on the
// Runtime control lane without the records mutex. Must not reenter Runtime or
// wait for another task on its Executor.
using TaskAdmissionRecorder = std::function<Result<void>(const TaskSnapshot &, TenantId, UserId)>;
// Same bounded, non-reentrant contract as admission. Retries carry the same
// completion_evidence. A successful result confirms durable persistence.
using TaskCompletionRecorder = std::function<Result<void>(const TaskSnapshot &, TenantId, UserId)>;

struct SessionSnapshot final {
    SessionId id;
    SessionState state = SessionState::Opening;
    PrincipalContext principal;
};

class MiraRuntime final {
  public:
    explicit MiraRuntime(RuntimeConfig config = {});
    ~MiraRuntime();
    MiraRuntime(const MiraRuntime &) = delete;
    MiraRuntime &operator=(const MiraRuntime &) = delete;

    Result<void> initialize();
    // Internal Core seam: configure the Mira-owned task-role coordinator.
    // Hosts provide service objects but never construct AgentLoop instances.
    Result<void> configure_task_agent_runtime(TaskAgentRuntimeConfig config);
    // Internal role wiring is established before the public open + receive
    // service. It owns role-local handoffs and never exposes a second public
    // conversation entry.
    Result<void> configure_agent_role_runtime(AgentRoleRuntimeConfig config);
    // Internal Core seam: the Runtime constructs, initializes, owns and closes
    // the single MemoryAgentService with its own Executor. This is deliberately
    // separate from the legacy InteractionCoordinator injection path.
    Result<void> configure_memory_agent_service(MemoryAgentRuntimeConfig config);
    [[nodiscard]] bool agent_role_runtime_configured() const noexcept;
    [[nodiscard]] bool memory_agent_service_configured() const noexcept;
    // Narrow Core seam used by AgentRoleRuntime for already prepared memory
    // work. Binding, erasure, cancellation and service lifecycle remain owned
    // by MiraRuntime; this method only forwards submission to that one owner.
    Result<MemoryAgentHandle> submit_memory_work(
        MemoryAgentRequest request, const OperationContext &context = {});
    Result<ExternalAgentReceipt>
    accept_external_agent_message(ExternalAgentMessage message,
                                  const OperationContext &context = {});
    Result<void> offer_memory_agent_record(AgentRole source, std::string record_id,
                                           std::string summary,
                                           const OperationContext &context = {});
    Result<void> cancel_agent_role_turns();
    Result<void> close_agent_role_runtime(std::chrono::milliseconds timeout);
    // Single-environment embedding. The external owner waits for setup before
    // publishing the runtime. The returned identity is for supervision and
    // workflow binding. Failed setup after executor startup drains the runtime.
    Result<SessionId> initialize(std::shared_ptr<IEnvironment> environment,
                                 std::chrono::milliseconds command_wait,
                                 PrincipalContext principal = {});
    // Requires the above binding. Never infers a session from open sessions.
    Result<TaskSubmission> submit_task(TaskSpec task);
    Result<SessionSubmission> open_session(std::shared_ptr<IEnvironment> environment,
                                           SessionConfig config = {});
    Result<TaskSubmission> submit_task(SessionId session_id, TaskSpec task);
    Result<TaskSubmission> submit_task(SessionId session_id, TaskSpec task,
                                       TaskAdmissionRecorder recorder);
    Result<TaskSubmission> submit_task(SessionId session_id, TaskSpec task,
                                       TaskAdmissionRecorder admission,
                                       TaskCompletionRecorder completion);
    Result<CommandHandle> pause_task(TaskId task_id);
    Result<CommandHandle> resume_task(TaskId task_id);
    Result<CommandHandle> cancel_task(TaskId task_id);
    // Moves one active task into Recovering (DEC-023): the carrier state for a
    // WorkflowRun escalated to WaitingAgent. Entering Recovering withdraws the
    // task from autonomous action like the pause family; resuming from it
    // returns to Observing with an epoch advance (late operation completions
    // settle as stale). No path out of a terminal state exists, as everywhere.
    Result<CommandHandle> begin_task_recovery(TaskId task_id);
    // Projects one phase of the Mira-owned AgentLoop into the single task state owner.
    // This is an internal seam; hosts do not orchestrate task phases.
    Result<CommandHandle> advance_task_state(TaskId task_id, TaskState state);
    // Settles one task as Completed or Failed. Terminal states are idempotent
    // per state and never revive; the epoch advances so late completions of
    // in-flight operations settle as stale. Completion is only admitted when
    // the frozen transition table has a legal path from the current state
    // (e.g. a cancelling task can only end Cancelled).
    Result<CommandHandle> complete_task(TaskId task_id, TaskOutcome outcome);
    // Settle a refused handoff only while still Idle. A late rejection cannot
    // overwrite work that already advanced or was cancelled.
    Result<CommandHandle> reject_task_start(TaskId task_id, Error reason);
    Result<CommandHandle> close_session(SessionId session_id);
    // Closes business admission even if the shutdown command is rejected.
    // The external owner must still call finish_shutdown() and inspect its report.
    Result<CommandHandle> request_shutdown();
    Result<OperationKey> begin_operation(TaskId task_id, StepId step_id);
    Result<void> close_task_agent_runtime(std::chrono::milliseconds timeout);
    Result<CommandHandle> admit_operation_completion(const OperationKey &key);
    [[nodiscard]] Result<TaskSnapshot> task_snapshot(TaskId task_id) const;
    [[nodiscard]] Result<SessionSnapshot> session_snapshot(SessionId session_id) const;
    [[nodiscard]] RuntimeState state() const noexcept;
    [[nodiscard]] SchedulingMetricsSnapshot scheduling_metrics() const;
    // External owner only. Consumes registered submission futures, performs at
    // most one shutdown admission retry, then closes the context and Executor.
    // Failed environment release yields clean=false/Failed; repeated completed
    // finalization returns the same report. Own control callbacks are rejected.
    ShutdownReport finish_shutdown();

  private:
    friend class SubagentCoordinator;
    friend class TaskAgentRuntime;
    [[nodiscard]] Result<std::shared_ptr<IEnvironment>> task_environment(TaskId task_id) const;
    [[nodiscard]] std::shared_ptr<AgentRoleRuntime> role_owner() const noexcept;
    [[nodiscard]] std::shared_ptr<MemoryAgentService> memory_agent_owner() const noexcept;
    struct TaskExecution final {
        std::string goal;
        std::vector<std::string> constraints;
        std::weak_ptr<const OperationId> active;
    };
    // Only after worker admission. The worker cannot prolong its own epoch.
    Result<TaskExecution> claim_task(const OperationContext &execution);
    friend class InteractionCoordinator;
    // Coordinator-owned terminal evidence. Goal completion recorders retain
    // their separate verified-success contract.
    Result<TaskSubmission> submit_task_with_settlement(SessionId, TaskSpec, TaskCompletionRecorder);
    Result<TaskSubmission> submit_task_impl(SessionId, TaskSpec, TaskAdmissionRecorder,
                                            TaskCompletionRecorder, bool record_terminal = false);
    class Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace mira
