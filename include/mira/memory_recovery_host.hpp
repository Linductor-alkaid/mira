#pragma once

#include <mira/settled_memory_recovery.hpp>
#include <mira/skill_hint_recovery_poller.hpp>
#include <mira/world_fact_recovery_poller.hpp>

#include <vector>

namespace mira {

struct SettledRecordRecoveryConfig final {
    PrincipalContext owner;
    SettledMemoryPrincipalProvider authorize;
    SettledMemoryRecoveryObserver observe{};
    SettledMemoryRecoveryPollerOptions options{};
};

struct SkillHintHostRecoveryConfig final {
    SkillHintRecoveryAccessProvider authorize;
    WorkflowRuntime::SkillHintCandidateProvider provide;
    SkillHintRecoveryObserver observe{};
    SkillHintRecoveryPollerOptions options{};
};

struct WorldFactHostRecoveryConfig final {
    SessionId session;
    WorldFactRecordingBinding binding;
    WorldFactSessionAuthorizer authorize;
    WorldFactRecordingLeaseAcquirer acquire;
    WorldFactRecoveryObserver observe{};
    WorldFactRecoveryPollerOptions options{};
    bool discover_sessions = false; // Leave session nil to discover from the mapping.
};

struct MemoryRecoveryHostStatus final {
    SettledMemoryRecoveryPollerStatus record;
    SkillHintRecoveryPollerStatus skill;
    WorldFactRecoveryPollerStatus world;
    std::vector<WorldFactRecoveryPollerStatus> additional_world{};
};

// Host composition for the three existing recovery paths. Stores and runtime
// components are borrowed and must outlive this owner. Use the event and world
// stores associated with the supplied workflow and source bindings.
class MemoryRecoveryHost final {
  public:
    [[nodiscard]] static Result<std::unique_ptr<MemoryRecoveryHost>>
    start(kairo::Executor &executor, InteractionCoordinator &coordinator, WorkflowRuntime &workflow,
          IEventStore &events, IMemory &world_memory, const SkillPublicationRegistry &skills,
          SettledRecordRecoveryConfig record, SkillHintHostRecoveryConfig skill,
          WorldFactHostRecoveryConfig world,
          std::vector<WorldFactHostRecoveryConfig> additional_world = {});

    [[nodiscard]] MemoryRecoveryHostStatus status() const;
    // Attempt every close, returning the first error. Keep dependencies alive
    // and retry from the external owner if any path has not drained.
    [[nodiscard]] Result<void>
    close(std::chrono::milliseconds timeout_per_path = std::chrono::seconds{5});

  private:
    MemoryRecoveryHost() = default;
    std::unique_ptr<SettledMemoryRecoveryPoller> record_;
    std::unique_ptr<SkillHintRecoveryPoller> skill_;
    std::vector<std::unique_ptr<WorldFactRecoveryPoller>> world_;
};

} // namespace mira
