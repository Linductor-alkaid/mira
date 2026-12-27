#pragma once

#include "interaction_persistence.hpp"
#include "interaction_routing.hpp"

#include <kairo/executor.hpp>

#include <atomic>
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
         kairo::Executor & /*executor_ref*/)
        : config(std::move(coordinator_config)), runtime(runtime_ref) {}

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

    // Context assembly is bounded pure formatting over a value snapshot. It
    // runs inline so admission never occupies an Executor worker while waiting
    // for another worker from the same pool (M45-01 / DEC-302).
    [[nodiscard]] Result<std::string> prepare_context(PrincipalTaskEntry task) {
        if (stopping.load(std::memory_order_acquire)) {
            return interaction_error(ErrorCode::ResourceExhausted,
                                     InteractionDomainCode::ExecutorRejected,
                                     "context preparation is closed");
        }
        return assemble_context(task);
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
    CoordinatorConfig config;
    MiraRuntime &runtime;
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
    // Serializes the coordinator's own submissions and pending deliveries.
    std::mutex submit_mutex;
    std::unordered_map<PrincipalKey, PrincipalEntry, PrincipalKeyHash> registry;
    std::unordered_map<TaskId, std::shared_ptr<IUserInputSink>, StrongIdHash<TaskId>> sinks;
    std::unordered_map<TaskId, std::vector<InputEnvelope>, StrongIdHash<TaskId>> pending;
    std::unordered_map<TaskId, Error, StrongIdHash<TaskId>> uncertain;
    std::atomic<bool> stopping{false};
    std::atomic<bool> initialized{false};
};

} // namespace mira
