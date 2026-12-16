#pragma once

#include "interaction_persistence.hpp"
#include "interaction_routing.hpp"

#include <kairo/executor.hpp>

#include <atomic>
#include <future>
#include <mutex>
#include <unordered_map>
#include <utility>

namespace mira {

class InteractionCoordinator::Impl final {
  public:
    struct PrincipalEntry final {
        std::vector<SessionId> sessions;
        std::vector<PrincipalTaskEntry> tasks;
    };

    Impl(CoordinatorConfig coordinator_config, MiraRuntime &runtime_ref,
         kairo::Executor &executor_ref)
        : config(std::move(coordinator_config)), runtime(runtime_ref), executor(executor_ref) {}

    [[nodiscard]] PrincipalKey key_of(const PrincipalContext &principal) const {
        return PrincipalKey{principal.tenant_id, principal.user_id};
    }

    [[nodiscard]] PrincipalState snapshot(const PrincipalContext &principal) const {
        PrincipalState state;
        const auto found = registry.find(key_of(principal));
        if (found == registry.end()) {
            return state;
        }
        state.sessions = found->second.sessions;
        state.tasks = found->second.tasks;
        return state;
    }

    [[nodiscard]] bool archived_turn(const LedgerEntry &entry) const {
        return config.archive_settled_turns && entry.stage == InputStage::TaskSettled &&
               entry.intent == RouteIntent::NewTask &&
               entry.delivery == InputDeliveryState::Delivered;
    }

    // The runtime owns the task state; the registry only caches it. The
    // cached state is refreshed from the runtime before it is read, so a
    // terminal task is never routed to again (DEC-068 R2).
    void refresh_task_states() {
        std::vector<TaskId> ids;
        {
            std::lock_guard lock(mutex);
            for (const auto &entry : registry) {
                for (const auto &task : entry.second.tasks) {
                    ids.push_back(task.task_id);
                }
            }
        }
        std::vector<std::pair<TaskId, TaskState>> states;
        states.reserve(ids.size());
        for (const auto &id : ids) {
            const auto snapshot = runtime.task_snapshot(id);
            if (snapshot) {
                states.emplace_back(id, snapshot.value().state);
            }
        }
        std::lock_guard lock(mutex);
        for (auto &entry : registry) {
            for (auto &task : entry.second.tasks) {
                for (const auto &item : states) {
                    if (task.task_id == item.first && task.state != item.second) {
                        task.state = item.second;
                        task.context_block = assemble_context(task);
                    }
                }
            }
        }
    }

    [[nodiscard]] PrincipalTaskEntry *task_of(PrincipalEntry &entry, TaskId task_id) {
        for (auto &task : entry.tasks) {
            if (task.task_id == task_id) {
                return &task;
            }
        }
        return nullptr;
    }

    // Appends the input to the task's constraint list. The list is the
    // latest user constraints of this work item only: an unrelated input
    // never touches another task's constraints (DEC-068 §6).
    static void append_constraint(PrincipalTaskEntry &task, std::string constraint) {
        task.constraints.push_back(std::move(constraint));
        while (task.constraints.size() > interaction_support::kMaxConstraintsPerTask) {
            task.constraints.erase(task.constraints.begin());
        }
    }

    // Pure finite work captures values only: a timeout cannot write a stale
    // context or dereference a destroyed coordinator (DEC-102).
    [[nodiscard]] Result<std::string> prepare_context(PrincipalTaskEntry task) {
        drain_retired();
        if (late_failure)
            return *late_failure;
        if (stopping.load(std::memory_order_acquire) ||
            retired_futures.size() >= config.max_retired_preparations) {
            return interaction_error(ErrorCode::ResourceExhausted,
                                     InteractionDomainCode::ExecutorRejected,
                                     "context preparation is closed or at capacity");
        }
        try {
            auto future =
                executor.submit_auto([task = std::move(task)] { return assemble_context(task); });
            if (future.wait_for(config.command_timeout) != std::future_status::ready) {
                retired_futures.push_back(std::move(future));
                return interaction_error(ErrorCode::DeadlineExceeded,
                                         InteractionDomainCode::RuntimeCommandTimeout,
                                         "context preparation did not settle in time", true);
            }
            return future.get();
        } catch (const kairo::CapacityExhaustedException &) {
            return interaction_error(ErrorCode::ResourceExhausted,
                                     InteractionDomainCode::ExecutorRejected,
                                     "the executor has no capacity for context preparation", true);
        } catch (const kairo::ExecutorStopping &) {
            return interaction_error(ErrorCode::Unavailable,
                                     InteractionDomainCode::ExecutorRejected,
                                     "the executor is stopping");
        } catch (...) {
            return interaction_error(ErrorCode::Internal, InteractionDomainCode::ExecutorRejected,
                                     "context preparation failed");
        }
    }

    // The context block of one work item: the goal, the latest user
    // constraints and the task state. It is bounded and belongs to this work
    // item only.
    [[nodiscard]] static std::string assemble_context(const PrincipalTaskEntry &task) {
        std::string block = "goal: ";
        block += interaction_support::bound_text(task.goal, interaction_support::kMaxGoalBytes);
        block += "\nstate: ";
        block += task_state_name(task.state);
        if (!task.constraints.empty()) {
            block += "\nconstraints:";
            for (const auto &constraint : task.constraints) {
                block += "\n- ";
                block += constraint;
            }
        }
        return block;
    }

    void consume(std::future<std::string> &future) {
        try {
            (void)future.get();
        } catch (...) {
            late_failure =
                interaction_error(ErrorCode::Internal, InteractionDomainCode::ExecutorRejected,
                                  "a retired context preparation failed");
        }
    }

    void drain_retired() {
        auto it = retired_futures.begin();
        while (it != retired_futures.end()) {
            if (it->wait_for(std::chrono::milliseconds(0)) != std::future_status::ready) {
                ++it;
                continue;
            }
            consume(*it);
            it = retired_futures.erase(it);
        }
    }

    // Called under submit_mutex. Only successful prefixes leave the queue.
    [[nodiscard]] Result<void> flush_pending(TaskId task,
                                             const std::shared_ptr<IUserInputSink> &sink);

    struct RecoveryPermit final {
        PrincipalKey principal;
        Sha256Digest context_digest;
        SessionSequence ledger_revision = 0;
        SessionSequence event_watermark = 0;
        std::chrono::steady_clock::time_point expires;
        std::shared_ptr<IEnvironment> environment;
        TaskCheckpoint checkpoint;
    };

    [[nodiscard]] Result<ArtifactDescriptor> store_json(const JsonValue &);
    [[nodiscard]] Result<JsonValue> read_json(const ArtifactDescriptor &) const;
    [[nodiscard]] Result<LedgerEntry> admit_input(const InputEnvelope &);
    [[nodiscard]] Result<InputEnvelope> load_input(const LedgerEntry &) const;
    [[nodiscard]] Result<ArtifactDescriptor> store_context(const PrincipalTaskEntry &,
                                                           const PrincipalContext &);
    [[nodiscard]] Result<PrincipalTaskEntry> load_context(const LedgerEntry &) const;
    [[nodiscard]] Result<void> restore_registry();
    [[nodiscard]] Result<LedgerEntry> source_record(const PrincipalContext &, TaskId) const;
    [[nodiscard]] Result<std::shared_ptr<IEnvironment>>
    recovery_environment(const PrincipalContext &, TaskId);
    [[nodiscard]] Result<SessionSequence> append_task_event(TaskId, SessionId, std::string,
                                                            JsonValue);
    // Called under submit_mutex.
    [[nodiscard]] Result<TaskSnapshot> owned_completion_task(const PrincipalContext &, TaskId,
                                                             std::optional<SessionId>) const;
    [[nodiscard]] Result<AppendReceipt> append_verified_completion(const PrincipalContext &,
                                                                   const TaskSnapshot &);
    [[nodiscard]] Result<void> check_task_admission_access(const PrincipalContext &,
                                                           OperationId) const;
    [[nodiscard]] Result<LedgerEntry> finish_clarification(const LedgerEntry &,
                                                           const LedgerEntry &);
    static constexpr std::size_t kMaxMemoryStatementBytes = 4096;
    static constexpr std::size_t kMaxMemoryIntentInputIdBytes = 256;
    static constexpr std::size_t kMaxMemoryIntentHistory = 8;
    struct MemoryCompletion final {
        explicit MemoryCompletion(const LedgerEntry &entry) : origin(entry) {}
        struct ConfirmedWork final {
            PrincipalContext principal;
            ArtifactDescriptor context;
            std::uint64_t task_epoch;
            std::uint64_t environment_epoch;
        };
        const LedgerEntry origin;
        std::mutex mutex;
        std::optional<ConfirmedWork> acknowledged;
        // through remains zero until the event store confirms this exact source.
        std::optional<LedgerTransition> settlement;
    };
    [[nodiscard]] TaskCompletionRecorder
        make_memory_completion_recorder(std::shared_ptr<MemoryCompletion>) const;
    [[nodiscard]] Result<bool> accept_memory_completion(const LedgerEntry &, LedgerTransition &);
    // Caller holds submit_mutex. Projection retires the work for discovery.
    [[nodiscard]] Result<void> project_live_memory_completion(const PrincipalContext &, TaskId,
                                                              const OperationContext &);
    [[nodiscard]] Result<void> write_memory_completion_receipt(const LedgerEntry &, TaskId,
                                                               SessionId, const LedgerTransition &);
    void stage_memory(const InputEnvelope &, std::optional<ControlIngressId>,
                      const PrincipalTaskEntry &, const std::optional<ArtifactDescriptor> &,
                      std::shared_ptr<MemoryCompletion>);
    [[nodiscard]] Result<std::shared_ptr<MemoryAgentService>>
    memory_intent_owner(const PrincipalContext &);
    // Caller holds submit_mutex.
    [[nodiscard]] Result<void> check_memory_intent_access(const PrincipalContext &) const;
    [[nodiscard]] Result<PendingSettledMemoryPage>
    find_pending_settled_memory(const PrincipalContext &, SessionSequence, std::size_t,
                                const OperationContext &) const;
    [[nodiscard]] Result<MemoryAgentHandle> continue_settled_memory(const PrincipalContext &,
                                                                    const OperationContext &,
                                                                    bool recovery_batch);
    [[nodiscard]] Result<std::shared_ptr<MemoryAgentService>>
    memory_forget_status_owner(const PrincipalContext &);
    void activate_memory(TaskId);
    void prepare_settled_memory(const LedgerEntry &, const TaskSnapshot &,
                                LedgerTransition &) const;
    [[nodiscard]] Result<SessionSequence> append_memory_settlement(const LedgerEntry &, TaskState,
                                                                   const LedgerTransition &);
    [[nodiscard]] Result<void> repair_memory_settlements();
    void settle_memory(TaskId, const std::optional<SettledMemorySource> &,
                       bool submit_first = true);
    void revoke_memory(TaskId);
    struct MemoryWork final {
        struct InputReference final {
            std::string input_id;
            ControlIngressId ingress;
            Sha256Digest digest;
        };
        MemoryWorkBinding binding;
        std::uint64_t revision = 0;
        MemoryLifecycleStatus status;
        bool settled_for_recording = false;
        bool recovered_for_batch = false;
        bool archived = false;
        std::optional<ArtifactDescriptor> context_ref;
        std::shared_ptr<MemoryCompletion> completion;
        Sha256Digest input_digest;
        std::string input_id;
        std::optional<std::string> reply_to;
        std::vector<InputReference> recent_inputs;
        std::optional<PreferenceImportanceIntent> prepared_importance;
    };
    // Caller holds submit_mutex.
    [[nodiscard]] Result<MemoryWork *>
    current_memory_input(const PrincipalContext &, ControlIngressId, const OperationContext &);
    [[nodiscard]] Result<MemoryAgentHandle>
    start_settled_memory(MemoryWork &, const PrincipalContext &, OperationContext);
    [[nodiscard]] Result<MemoryWork *> restore_settled_memory(const PrincipalContext &,
                                                              const OperationContext &);
    std::shared_ptr<MemoryAgentService> memory;
    std::unordered_map<TaskId, MemoryWork, StrongIdHash<TaskId>> memory_works;
    // Probes may outlive the coordinator; close invalidates before Runtime
    // teardown. The owner keeps Runtime alive until service.close completes.
    std::shared_ptr<std::atomic<bool>> memory_alive = std::make_shared<std::atomic<bool>>(true);

    CoordinatorConfig config;
    MiraRuntime &runtime;
    kairo::Executor &executor;
    // Protects the event binding for recorder factories independently of input serialization.
    mutable std::mutex event_binding_mutex;
    std::shared_ptr<IEventStore> events;
    RuntimeId runtime_id;
    std::shared_ptr<IInputLedger> ledger;
    RouteResolver resolver;
    EnvironmentProvider environment_provider;
    NewTaskSessionProvider new_task_session_provider;
    std::shared_ptr<IArtifactStore> artifacts;
    std::shared_ptr<ICheckpointStore> checkpoints;
    std::unordered_map<std::string, InputEnvelope> clarification_inputs;
    std::unordered_map<TaskId, RecoveryPermit, StrongIdHash<TaskId>> recovery_permits;

    mutable std::mutex mutex;
    // Serializes the coordinator's own submissions: the registry, the pending
    // deliveries and the retired futures have one writer.
    std::mutex submit_mutex;
    std::unordered_map<PrincipalKey, PrincipalEntry, PrincipalKeyHash> registry;
    std::unordered_map<TaskId, std::shared_ptr<IUserInputSink>, StrongIdHash<TaskId>> sinks;
    std::unordered_map<TaskId, std::vector<InputEnvelope>, StrongIdHash<TaskId>> pending;
    std::vector<std::future<std::string>> retired_futures;
    std::optional<Error> late_failure;
    std::unordered_map<TaskId, Error, StrongIdHash<TaskId>> uncertain;
    std::atomic<bool> stopping{false};
    std::atomic<bool> initialized{false};
};

} // namespace mira
