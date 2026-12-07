#pragma once

#include <mira/core_contracts.hpp>
#include <mira/environment.hpp>
#include <mira/event_store.hpp>
#include <mira/memory_consolidation.hpp>
#include <mira/memory_contracts.hpp>
#include <mira/runtime.hpp>
#include <mira/skill_environment.hpp>
#include <mira/tool_executor.hpp>
#include <mira/tool_reference.hpp>
#include <mira/workflow_compiler.hpp>
#include <mira/workflow_events.hpp>
#include <mira/workflow_ir.hpp>
#include <mira/workflow_learning.hpp>
#include <mira/workflow_navigation.hpp>
#include <mira/workflow_run.hpp>
#include <mira/workflow_tools.hpp>
#include <mira/workflow_versioning.hpp>
#include <mira/world_fact.hpp>

#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <future>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace kairo {
class Executor;
} // namespace kairo

namespace mira {

// Opt-in navigation memory. The host supplies current authority and recognizes
// the actual fresh observation passed by the runtime. All callbacks must be
// bounded, and any blocking callback must honor its OperationContext.
struct NavigationWorldFacts final {
    TenantId tenant;
    Id128 environment;
    Id128 application;
    std::string app_id;
    WorldProperty screen_state;
    ObservationRequest observation_request;
    std::function<bool(const OperationContext &)> authorized;
    std::function<Result<WorldFactLookup>(const WorldFactQuery &, const OperationContext &)> lookup;
    std::function<Result<ScreenStateSnapshot>(const Observation &, const OperationContext &)>
        recognize;
};

class SkillPublicationRegistry;

// ---------------------------------------------------------------------------
// Workflow execution runtime, stage B (workflow_runtime_design §2/§7)
// ---------------------------------------------------------------------------

struct WorkflowRuntimeConfig final {
    // Run-table capacity (RULE-08): active, non-terminal runs.
    std::size_t max_active_runs = 32;
    // Executor-managed asynchronous drives (start_run / run_workflow tool).
    // Must stay below the executor's worker count: one drive occupies one
    // worker for the run duration while it waits on step futures.
    std::size_t max_concurrent_async_drives = 1;
    // Whole-run step execution budget (RULE-08) covering attempts and loop
    // iterations; exhausting it settles the run as Failed.
    std::uint32_t max_step_executions_per_run = 1024;
    // Deadline handed to each step's OperationContext.
    std::chrono::milliseconds step_deadline{10'000};
    // Bounded wait for control-plane command outcomes and pause convergence.
    std::chrono::milliseconds command_timeout{5'000};
    // Patches queued for the next step boundary of one running run (RULE-08).
    std::size_t max_pending_patches_per_run = 16;
    // Applied patch records retained per run for idempotency and rollback.
    std::size_t max_applied_patches_per_run = 64;
    // Failure escalations (WaitingAgent / WaitingUser) per run (RULE-08,
    // DEC-023 §1); exhausting it settles the run Failed. Checkpoint handoffs
    // are bounded by the loop and step budgets instead.
    std::uint32_t max_escalations_per_run = 32;
    // Stage E navigation (DEC-028 §1): planner weights and budgets. The
    // weight defaults are provisional pending target-platform calibration
    // (RULE-10); the budgets bound one plan_navigation call.
    NavigationCostProfile nav_cost_profile;
    std::size_t nav_max_edge_evaluations = 4096;
    std::size_t nav_max_path_edges = 64;
    // TR2 tool-reference wiring (DEC-040 §18.2, RULE-08): mounted per-version
    // tool_refs manifests.
    std::size_t max_mounted_tool_refs = 1024;
    // TR2 skill execution (DEC-040 §18.3, RULE-08): Skill→sub-workflow nesting
    // depth. A child run's depth is its parent's + 1 (agent-initiated calls
    // start at 1); calls beyond the bound fail closed.
    std::uint32_t max_skill_call_depth = 2;
    // Requires a process-crash durable, indexed event store for recovery.
    bool durable_skill_hint_sources = false;
};

// One settled step attempt as reported in WorkflowRunResult.
struct WorkflowStepRecord final {
    StepId step_id;
    std::uint32_t attempt = 1;
    WorkflowStepDisposition disposition = WorkflowStepDisposition::Completed;
    // "satisfied" | "not_satisfied" | "not_evaluable" | "none".
    std::string verification;
    std::string safe_summary;
};

// The outcome of one drive: the run state when the drive stopped plus the
// settled step history. `state` is terminal, or the boundary the drive
// stopped at (Paused, WaitingUser, WaitingAgent).
struct WorkflowRunResult final {
    WorkflowRunId run_id;
    WorkflowRunState state = WorkflowRunState::Created;
    std::uint64_t run_epoch = 0;
    std::vector<WorkflowStepRecord> steps;
    // DryRun honesty counter (RULE-10): verifications that could not be
    // evaluated; a completed DryRun with a non-zero count never claims
    // verified execution.
    std::uint32_t unevaluable_verifications = 0;
    std::string safe_summary;
};

// The reply of one patch submission (DEC-024 §2): `applied` is false only
// for the idempotent NoOp (same patch_id + digest replay); `queued` marks a
// patch accepted on a running run whose application lands at the next step
// boundary.
struct WorkflowPatchOutcome final {
    WorkflowRunView view;
    bool applied = false;
    bool queued = false;
};

// Decision-point kinds (DEC-024 §6). StepFailure decisions are raised by the
// runtime when an Interactive run exhausts its recovery chain; AgentPrompt
// decisions are raised through the request_user_input tool.
enum class WorkflowDecisionKind : std::uint8_t { StepFailure, AgentPrompt };

// Host-visible view of one pending decision point. The payload digest is
// computed over {prompt, proposal}; answers must match both decision_id and
// the digest (DEC-022 §3).
struct WorkflowDecisionRequest final {
    WorkflowDecisionId decision_id;
    Sha256Digest payload_digest{};
    WorkflowDecisionKind kind = WorkflowDecisionKind::StepFailure;
    // StepFailure: the step whose failure raised the decision.
    std::optional<StepId> step_id;
    // Applied when the decision is accepted (W-04: not an exemption channel).
    std::vector<WorkflowPatchEntry> proposal;
    std::string safe_summary;
};

// Agent continuation context for one WaitingAgent run (DEC-023 §3, design
// §7.6 minimal form). Host-side API: effective parameters appear in clear
// only at the host boundary; model-facing serialization applies the
// existing sanitization rules.
//
// Stage F (DEC-030 §3): failure-driven escalations attach the retrieved
// episodic material (past episodes and recovery lessons matching the failure
// signature) as bounded data. Statements are canonical learning-contract
// JSON — sanitized by construction — and never authorization (RULE-09).
struct WorkflowRetrievedLesson final {
    MemoryKind kind = MemoryKind::Episode;
    std::string statement;
    float confidence = 0.0F;
};

struct WorkflowAgentContinuation final {
    WorkflowRunId run_id;
    WorkflowId workflow_id;
    Sha256Digest ir_digest{};
    WorkflowPolicy policy = WorkflowPolicy::Strict;
    std::optional<StepId> current_step;
    std::string current_step_kind;
    std::uint32_t current_step_attempts = 0;
    JsonValue effective_parameters;
    std::vector<WorkflowStepRecord> step_history;
    std::string failure_reason;
    std::optional<WorkflowPendingDecision> pending_decision;
    // Retrieved at the last failure-driven escalation; empty when the
    // learning context is absent, the query degraded or nothing matched.
    std::vector<WorkflowRetrievedLesson> relevant_lessons;
    // Recovery-orchestration identity fields (DEC-031 §7): values already
    // tracked inside the run record, surfaced for the agent-side recovery
    // orchestrator. carrier_task_id/carrier_task_epoch attribute the recovery
    // model request to the carrier task (admission + late-response epoch
    // isolation); run_epoch drives the pre-submit recheck; escalations feeds
    // the model context and the orchestrator's budget view. Incremental
    // fields, source-compatible like relevant_lessons (DEC-030 precedent).
    TaskId carrier_task_id;
    std::uint64_t carrier_task_epoch = 0;
    std::uint64_t run_epoch = 0;
    std::uint32_t escalations = 0;
};

struct WorkflowShutdownReport final {
    bool clean = false;
    std::size_t cancelled_runs = 0;
    std::size_t drained_drives = 0;
    std::string diagnostic;
};

// The reply of one gated publish (DEC-025 §3): the content digest of the
// appended (or already-present) version, the gate drive identity and the
// content-derived evidence digest. `idempotent` marks the NoOp replay of a
// head record with the same content and evidence.
struct WorkflowPublishOutcome final {
    Sha256Digest ir_digest{};
    bool idempotent = false;
    WorkflowRunId dry_run_id;
    Sha256Digest evidence{};
};

// FNV-1a over the digest bytes; lets digests key the runtime's library maps.
struct Sha256DigestHash final {
    std::size_t operator()(const Sha256Digest &digest) const noexcept {
        std::size_t value = 1469598103934665603ULL;
        for (const auto byte : digest.bytes) {
            value ^= byte;
            value *= 1099511628211ULL;
        }
        return value;
    }
};

// Drives WorkflowDefinition executions over the existing task lifecycle.
//
// One WorkflowRuntime serves one session. Each run is carried by one task
// submitted through the MiraRuntime control plane (DEC-020 §2): task-level
// commands (pause/resume/cancel/complete) go through MiraRuntime, and the
// run view is committed only through apply_workflow_run_transition under the
// runtime's own mutex, so the frozen table, epoch and terminal-idempotency
// rules govern every transition. No control thread is created.
//
// Routing (M9 milestone §5): steps and post-side-effect verification
// observations are submitted as bounded submit_auto tasks whose futures the
// drive consumes; DryRun predicate evaluation is synchronous; asynchronous
// drives (start_run, resume_run and the run_workflow tool) occupy one
// executor worker each and are capped by max_concurrent_async_drives.
//
// Lock order: the internal mutex is a leaf. Runtime commands, environment
// calls and event-store appends happen outside it, which keeps the step
// cancellation probe (an atomic flag published by a monitor task) safe in
// every calling context.
class WorkflowRuntime final {
  public:
    WorkflowRuntime(kairo::Executor &executor, MiraRuntime &runtime, SessionId session,
                    std::shared_ptr<IEnvironment> environment,
                    WorkflowRuntimeConfig config = WorkflowRuntimeConfig{});
    ~WorkflowRuntime();
    WorkflowRuntime(const WorkflowRuntime &) = delete;
    WorkflowRuntime &operator=(const WorkflowRuntime &) = delete;

    void set_event_store(std::shared_ptr<IEventStore> events);
    // Registry used to dispatch ToolCall steps. Required before creating a
    // Strict run whose definition contains ToolCall steps.
    void set_tool_registry(std::shared_ptr<BuiltinToolRegistry> tools);

    // Stage E navigation context (DEC-027 §3, DEC-028 §3). The model must
    // pass validate_app_model (fail closed here); the provider is a host
    // callback invoked synchronously on drive and caller threads, so it must
    // be cheap and non-blocking. With a context installed, Navigate steps
    // become admissible under dispatching policies; without one the M9
    // navigate-unresolvable admission rejection stays in force.
    [[nodiscard]] Result<void> set_navigation_context(AppModel model, ScreenStateProvider provider);
    // Reinstalls the model projection (e.g. a decayed or host-edited
    // document); the screen state provider stays. Same validation rules.
    [[nodiscard]] Result<void> set_app_model(AppModel model);
    [[nodiscard]] Result<void> set_navigation_world_facts(NavigationWorldFacts binding);
    // The confidence-evolved projection for host inspection and decay
    // workflows; nullopt when no context is installed.
    [[nodiscard]] std::optional<AppModel> app_model_snapshot() const;

    // Stage F learning context (DEC-030 §1). Installing it enables the
    // learning loop: settlement-time episode records, failure-driven
    // retrieval into agent continuations and recovery-lesson recording.
    // Without a context every learning path is a NoOp (M12 behavior). The
    // scope owns Episode records. A host-authorized skill environment can
    // independently own Procedure, SkillHint and RecoveryLesson records.
    // Without an environment all learning uses the supplied scope. The memory backend
    // routes its own I/O through its store workers (M4 §17); the runtime
    // never owns storage workers.
    [[nodiscard]] Result<void>
    set_learning_context(std::shared_ptr<IMemory> memory, MemoryScope scope,
                         WorkflowLearningLimits limits = kDefaultWorkflowLearningLimits,
                         std::optional<SkillEnvironmentKey> skill_environment = std::nullopt);

    // Appends one immutable version record for the definition to the runtime's
    // library and returns its content digest. Validation defaults to
    // NotValidated: such versions are resolvable but not runnable (W-04);
    // the caller supplies DryRunPassed/Validated evidence when it has any.
    [[nodiscard]] Result<Sha256Digest>
    publish_workflow(const WorkflowDefinition &definition, const std::string &actor,
                     const std::string &reason,
                     WorkflowValidationResult validation = WorkflowValidationResult::NotValidated,
                     std::optional<Sha256Digest> evidence = std::nullopt);

    // Host-direct creation (DEC-021 §4): the host is the trust boundary, so
    // the definition is accepted after full structural validation without
    // requiring a library version record.
    [[nodiscard]] Result<WorkflowRunView> create_run(const WorkflowDefinition &definition,
                                                     JsonValue parameters,
                                                     std::optional<WorkflowPolicy> policy);

    // Library-resolved creation (run_workflow tool path): pins the
    // creation-time version by digest (W-03) and requires it to be runnable
    // (W-04: DryRunPassed or Validated).
    [[nodiscard]] Result<WorkflowRunView> create_run(const WorkflowId &workflow_id,
                                                     const Sha256Digest &ir_digest,
                                                     JsonValue parameters,
                                                     std::optional<WorkflowPolicy> policy);

    // Submits one asynchronous drive (executor-managed, capacity capped) and
    // returns after submission; poll run_snapshot or use wait_run.
    [[nodiscard]] Result<void> start_run(const WorkflowRunId &run_id);

    // Drives the run on the calling thread until a terminal state or a pause
    // boundary. Each step is a bounded unit; this call blocks.
    [[nodiscard]] Result<WorkflowRunResult> execute_run(const WorkflowRunId &run_id,
                                                        const OperationContext &context);

    // Bounded wait for the result of an asynchronous drive; returns the
    // stored result for runs already settled or synchronously driven.
    [[nodiscard]] Result<WorkflowRunResult> wait_run(const WorkflowRunId &run_id,
                                                     std::chrono::milliseconds timeout);

    // Run control. pause converges at the next step boundary; resume
    // re-observes and continues from the cursor via a new asynchronous drive
    // (Paused and WaitingAgent runs; a WaitingUser run is resolved through
    // resolve_decision instead); cancel is idempotent.
    [[nodiscard]] Result<WorkflowRunView> pause_run(const WorkflowRunId &run_id);
    [[nodiscard]] Result<WorkflowRunView> resume_run(const WorkflowRunId &run_id);
    [[nodiscard]] Result<WorkflowRunView> cancel_run(const WorkflowRunId &run_id);

    // Patch plane (DEC-024). Host-direct submission sharing the exact
    // validation, idempotency and audit pipeline with the patch_workflow
    // tool. Admission follows the policy x state matrix; a patch accepted on
    // a running run is queued for the next step boundary.
    [[nodiscard]] Result<WorkflowPatchOutcome>
    patch_run(const WorkflowRunId &run_id, const WorkflowPatchId &patch_id,
              const std::vector<WorkflowPatchEntry> &entries);

    // Explicit rollback patch (DEC-024 §2): constructs revert entries from
    // the recorded pre-application snapshot of one applied patch and submits
    // them as a fresh patch through the same pipeline. No implicit snapshot
    // restore exists.
    [[nodiscard]] Result<WorkflowPatchOutcome> rollback_run_patch(const WorkflowRunId &run_id,
                                                                  const WorkflowPatchId &patch_id);

    // Decision points (DEC-024 §5/§6). pending_decision_request returns the
    // current decision of a WaitingUser run; resolve_decision matches on
    // decision_id plus payload digest and settles accept / reject / cancel.
    [[nodiscard]] Result<WorkflowDecisionRequest>
    pending_decision_request(const WorkflowRunId &run_id) const;
    [[nodiscard]] Result<WorkflowRunView> resolve_decision(const WorkflowRunId &run_id,
                                                           const WorkflowDecisionId &decision_id,
                                                           const Sha256Digest &payload_digest,
                                                           WorkflowDecisionResolution resolution);

    // Agent continuation context (DEC-023 §3): WaitingAgent runs only.
    [[nodiscard]] Result<WorkflowAgentContinuation>
    agent_continuation(const WorkflowRunId &run_id) const;

    // Trajectory capture (DEC-025 §1, stage D): one structured snapshot of a
    // Completed run that actually dispatched side effects. DryRun-planned
    // completions, non-terminal, failed, cancelled and unknown runs fail
    // closed; a compile-ready draft never comes from a run that did not
    // execute (RULE-10).
    [[nodiscard]] Result<WorkflowTrajectory> capture_trajectory(const WorkflowRunId &run_id) const;

    // Stage F recovery-lesson recording (DEC-030 §4). Host-only API (never a
    // model tool, W-04): derives one lesson from a Completed run that
    // recovered from at least one failure-driven escalation, applies it to
    // the learning memory and audits the outcome. The failure signature is
    // the run's last escalation; the recovery actions are the patches applied
    // after it (or the resumed_without_patch mark). Idempotent per run.
    [[nodiscard]] Result<WorkflowRecoveryLesson>
    record_recovery_lesson(const WorkflowRunId &run_id);

    // Host-only query of verified recovery experience in the installed
    // learning scope. The probe authorizes exact access before and after I/O.
    using RecoveryLessonAuthorizer =
        std::function<bool(const MemoryScope &, const RecoveryLessonKey &)>;
    [[nodiscard]] Result<MemoryQueryResult>
    recall_recovery_lessons(const RecoveryLessonKey &key,
                            const RecoveryLessonAuthorizer &authorize) const;

    // The stage-D publish gate (DEC-025 §3): structural validation, a DryRun
    // drive on the calling thread (empty parameters, defaults apply) and a
    // DryRunPassed version record with content-derived evidence. Gate
    // failures leave the library untouched and are audited through the
    // WorkflowPublishProposed/Applied/Rejected events; a head record with
    // the same content and evidence settles as an idempotent NoOp.
    [[nodiscard]] Result<WorkflowPublishOutcome>
    publish_validated(const WorkflowDefinition &definition, const std::string &actor,
                      const std::string &reason,
                      std::optional<WorkflowRunId> source_run_id = std::nullopt);

    [[nodiscard]] Result<WorkflowRunView> run_snapshot(const WorkflowRunId &run_id) const;

    // The five stage-C operation handlers (run/patch/pause/resume/cancel)
    // bound to this runtime, ready for BuiltinToolRegistry::register_tool.
    // The registry entries capture `this`: this runtime must outlive them.
    [[nodiscard]] std::vector<BuiltinToolRegistration> operation_tool_registrations();

    // The request_user_input handler (DEC-024 §4) under the same lifetime
    // constraint as the operation handlers.
    [[nodiscard]] std::vector<BuiltinToolRegistration> decision_tool_registrations();

    // TR2 tool-reference wiring (DEC-040 §18.2). The mount table anchors a
    // caller-extracted per-version reference manifest to a library version;
    // create_run consumes it through the TR0 compatibility projection.
    // attach fails closed on any binding mismatch (unknown workflow, digest
    // not resolvable in the library, verify_workflow_tool_refs failure),
    // re-mounts the identical manifest as an idempotent NoOp and rejects a
    // different manifest for an already-mounted version (the publish-time
    // observation defines the version's pins; re-anchoring is a new version).
    [[nodiscard]] Result<void> attach_workflow_tool_refs(const WorkflowToolRefManifest &refs);

    // The mounted manifest for one library version, or NotFound (unmounted).
    [[nodiscard]] Result<WorkflowToolRefManifest>
    workflow_tool_refs(const WorkflowId &workflow_id, const Sha256Digest &ir_digest) const;

    // TR2 skill execution (DEC-040 §18.3): one BuiltIn registration per
    // currently Published skill; the specs carry the descriptor surface and
    // the handlers execute the source workflow as a child run through the
    // library path (same admission, same DEC-015 gate, no exemption). The
    // registrations capture `this` and `skills`: both must outlive the
    // registry they are registered into, and a publication that is upgraded
    // or revoked afterwards fails closed (identity drift) until the host
    // re-registers.
    [[nodiscard]] std::vector<BuiltinToolRegistration>
    skill_tool_registrations(SkillPublicationRegistry &skills);

    // TR2 Procedure memory wiring (design §18.4): projects the registry's
    // publications and applies one idempotent Add mutation per Published
    // entry (MemoryKind::Procedure, the canonical index statement, learning
    // scope, deterministic mutation ids). Requires an installed learning
    // context. Per-entry failures are counted, never thrown; Revoked entries
    // are never written.
    struct WorkflowProcedureSyncReport final {
        std::uint64_t applied = 0;
        std::uint64_t idempotent = 0;
        std::uint64_t failed = 0;
    };
    [[nodiscard]] Result<WorkflowProcedureSyncReport>
    sync_skill_procedure_index(const SkillPublicationRegistry &skills);

    // Host control-plane read. The authorizer checks live access to the
    // installed learning scope and exact skill name before and after I/O.
    // The current publication and memory row must agree. This returns data
    // for recall; execution stays on the registered tool path.
    using SkillProcedureAuthorizer = std::function<bool(const MemoryScope &, std::string_view)>;
    [[nodiscard]] Result<std::optional<MemoryRecord>>
    recall_skill_procedure(const SkillPublicationRegistry &skills, std::string_view name,
                           const SkillProcedureAuthorizer &authorize,
                           std::optional<Hash> expected_descriptor = std::nullopt) const;

    enum class SkillHintOperation : std::uint8_t { Read, Record };
    using SkillHintAuthorizer =
        std::function<bool(const MemoryScope &, std::string_view, SkillHintOperation)>;

    struct SkillHintRecordReport final {
        MemoryId record; // Candidate identity, including when policy rejects the write.
        ConsolidationReport consolidation;
    };

    static constexpr std::string_view kSkillHintSourceEvent =
        "mira.memory-agent.skill-hint-source.v1";
    struct SkillHintSource final {
        RuntimeId runtime;
        SessionId session;
        TaskId task;
        SessionSequence sequence = 0;
        EventId event;
    };

    // Bounded host operation on the original authorized event and memory stores.
    // The host authorizes the source and serializes withdrawal and erasure with
    // this operation. The context identifies the source task and session.
    [[nodiscard]] Result<SkillHintRecordReport>
    record_settled_skill_hint_candidate(const SkillPublicationRegistry &skills, IEventStore &events,
                                        const SkillHintSource &source, std::string_view hint,
                                        const SkillHintAuthorizer &authorize,
                                        const OperationContext &operation);

    struct SettledSkillHintEvidence final {
        SkillHintSource source;
        WorkflowRunId run;
        std::string skill;
        Hash descriptor;
        EventId settled;
    };
    using SkillHintSourceAuthorizer =
        std::function<bool(const SkillHintSource &, const MemoryScope &, std::string_view)>;
    using SkillHintCandidateProvider = std::function<Result<std::optional<std::string>>(
        const SettledSkillHintEvidence &, const OperationContext &)>;

    struct SkillHintPageOptions final {
        std::size_t limit = 8;                             // 1 to 32 source events per page
        std::optional<SessionSequence> through_sequence{}; // Optional sealed source bound
        std::optional<std::uint64_t> expected_learning_revision{};
    };
    enum class SkillHintSourceDisposition : std::uint8_t { Candidate, NoCandidate, Obsolete };
    struct SkillHintSourceOutcome final {
        SkillHintSource source;
        SkillHintSourceDisposition disposition;
        std::optional<SkillHintRecordReport> report{};
    };
    struct SkillHintPage final {
        SessionSequence committed_through = 0;
        bool more_pending = false;
        std::vector<SkillHintSourceOutcome> outcomes{};
    };

    // Runs inside an Executor-managed operation. The host authorizes the
    // original session and serializes one consumer per scope and source. It
    // pins current grants and coordinates erasure while the page is open.
    // The provider may explicitly decline a candidate or return a retryable
    // page failure. The host can rerun the provider after an interrupted page.
    [[nodiscard]] Result<SkillHintPage> advance_settled_skill_hints(
        const SkillPublicationRegistry &skills, IEventStore &events, RuntimeId source_runtime,
        const OperationContext &operation, const SkillHintSourceAuthorizer &authorize,
        const SkillHintCandidateProvider &provide, SkillHintPageOptions options);

    struct SkillHintRecoverySource final {
        RuntimeId runtime;
        SessionId session;
    };
    using SkillHintSessionAuthorizer =
        std::function<bool(const MemoryScope &, const SkillHintRecoverySource &)>;
    struct SkillHintDiscoveryOptions final {
        SessionSequence after_sequence = 0; // Directory sequence for this learning scope.
        std::optional<SessionSequence> through_sequence{};
        std::size_t limit = 8; // 1 to 32 directory entries per pass.
        std::optional<std::uint64_t> expected_learning_revision{};
    };
    struct PendingSkillHintSource final {
        SkillHintRecoverySource source;
        SessionSequence through = 0; // Watermark in the original session, when available.
        std::optional<Error> error{};
    };
    struct PendingSkillHintPage final {
        SessionSequence snapshot_through = 0; // Directory watermark for this sweep.
        SessionSequence next_sequence = 0;
        bool has_more = false;
        std::vector<PendingSkillHintSource> entries{};
    };

    // Executor-managed read for the current authorized learning scope. The
    // operation has a deadline and no session or task. Begin a fresh sweep
    // to discover later work from already registered sessions.
    [[nodiscard]] Result<PendingSkillHintPage>
    pending_settled_skill_hints(IEventStore &events, const OperationContext &operation,
                                const SkillHintSessionAuthorizer &authorize,
                                SkillHintDiscoveryOptions options) const;

    // Backfills the directory for a pre-existing, authorized source event.
    // Operation session and task identify that exact historical source.
    [[nodiscard]] Result<void>
    register_skill_hint_recovery_source(IEventStore &events, const SkillHintSource &source,
                                        const OperationContext &operation,
                                        const SkillHintSessionAuthorizer &authorize) const;

    // Host-only candidate submission for a successful skill run. Authorization
    // and evidence errors are separate from the consolidation disposition.
    [[nodiscard]] Result<SkillHintRecordReport>
    record_skill_hint_candidate(const SkillPublicationRegistry &skills, std::string_view name,
                                const WorkflowRunId &source_run, std::string_view hint,
                                const SkillHintAuthorizer &authorize,
                                const OperationContext &operation);

    // Host-only observations pinned to a successfully returned skill run.
    [[nodiscard]] Result<MemoryMutationResult>
    record_skill_hint(const SkillPublicationRegistry &skills, std::string_view name,
                      const WorkflowRunId &source_run, std::string_view hint,
                      const SkillHintAuthorizer &authorize);
    [[nodiscard]] Result<MemoryQueryResult>
    recall_skill_hints(const SkillPublicationRegistry &skills, std::string_view name,
                       const SkillHintAuthorizer &authorize,
                       std::optional<Hash> expected_descriptor = std::nullopt) const;

    // Stops run producers, cancels active runs through the control plane and
    // drains drive futures within the bounded budget. Never shuts the
    // executor down: the host owns it and follows with MiraRuntime shutdown
    // and kairo::Executor::shutdown(true).
    WorkflowShutdownReport shutdown();

    [[nodiscard]] bool shut_down() const noexcept;

  private:
    friend class SkillHintRecoveryPoller;

    struct RunRecord;
    struct SkillHintContext final {
        std::shared_ptr<IMemory> memory;
        MemoryScope scope;
        WorkflowLearningLimits limits;
        std::uint64_t revision = 0;
    };
    [[nodiscard]] Result<SkillHintContext> skill_hint_context() const;
    [[nodiscard]] Result<void> check_skill_hint_binding(std::uint64_t revision) const;
    [[nodiscard]] Result<SkillHintRecordReport> store_settled_skill_hint(
        const SkillPublicationRegistry &skills, const SkillHintContext &binding,
        const SettledSkillHintEvidence &evidence, std::string_view hint,
        const SkillHintAuthorizer &authorize, const OperationContext &operation);
    void remember_skill_completion(const WorkflowRunId &run, std::string_view skill,
                                   const Hash &descriptor, std::uint64_t revision) noexcept;
    void persist_skill_hint_source(IEventStore &events, TaskId task, WorkflowRunId run,
                                   std::string_view skill, const Hash &descriptor,
                                   const MemoryScope &scope, EventId settled) noexcept;
    [[nodiscard]] Result<EventId> skill_hint_evidence(const WorkflowRunId &run,
                                                      const Hash &descriptor,
                                                      std::uint64_t revision) const;
    struct DriveFlags;
    struct WithdrawalMonitor;
    struct AppliedPatch;
    struct PendingPatch;
    // The current dispatch carries nesting and the parent's learning binding
    // into a child run on the handler worker.
    struct SkillDispatchContext final {
        const WorkflowRuntime *owner = nullptr;
        std::optional<std::uint64_t> environment_revision;
        std::uint32_t depth = 0;
    };
    static thread_local SkillDispatchContext t_skill_dispatch_;
    struct VersionAppendResult final {
        Sha256Digest digest{};
        bool idempotent = false;
    };

    [[nodiscard]] Result<RunRecord *> find_run(const WorkflowRunId &run_id, Error &error);
    // Shared library append (M8-09 semantics): creates the history on first
    // publish, chains the parent digest to the current head and stores the
    // definition content. `dedupe` short-circuits a head record with the same
    // content, validation and evidence into an idempotent NoOp (stage D).
    [[nodiscard]] Result<VersionAppendResult>
    append_version_record(const WorkflowDefinition &definition, const Sha256Digest &digest,
                          const std::string &actor, const std::string &reason,
                          WorkflowValidationResult validation, std::optional<Sha256Digest> evidence,
                          bool dedupe);
    [[nodiscard]] Result<WorkflowRunView> create_run_locked(const WorkflowDefinition &definition,
                                                            JsonValue parameters,
                                                            std::optional<WorkflowPolicy> policy,
                                                            std::uint32_t skill_depth = 0);

    // TR2 tool-compatibility admission gate (DEC-040 §18.2): engages under
    // dispatching policies when a manifest is mounted for this exact
    // definition or the definition carries v1.1 reference forms; nullopt when
    // the gate does not engage (behavior identical to pre-TR2). The caller
    // feeds the projection through admit_workflow_run_by_tool_compat; a
    // Degraded verdict must be reported through emit_tool_compat_degraded.
    [[nodiscard]] Result<std::optional<WorkflowToolCompatProjection>>
    evaluate_tool_compat_gate(const WorkflowDefinition &definition,
                              const std::shared_ptr<BuiltinToolRegistry> &tools);
    // TR2: rewrites a v1.1 toolref: "tool" member to its bare wire name;
    // nullopt when the member is not in reference form. Reference syntax
    // failures are admission errors.
    [[nodiscard]] static Result<std::optional<std::string>>
    resolve_tool_reference_member(const WorkflowDefinition &definition, const JsonValue &resolved);
    void emit_tool_compat_degraded(const WorkflowRunView &view, TaskId task,
                                   const WorkflowToolCompatProjection &projection);
    // TR2 skill execution entry (DEC-040 §18.3): the shared body behind every
    // skill_tool_registrations handler.
    [[nodiscard]] Result<JsonValue>
    execute_skill_tool_call(SkillPublicationRegistry &skills, const std::string &name,
                            const Hash &registered_descriptor_digest,
                            const WorkflowId &source_workflow_id,
                            const Sha256Digest &source_ir_digest, const JsonValue &arguments,
                            const OperationContext &context);
    [[nodiscard]] Result<WorkflowRunView> create_skill_child_run(const WorkflowId &workflow_id,
                                                                 const Sha256Digest &ir_digest,
                                                                 JsonValue parameters,
                                                                 std::uint32_t skill_depth);

    // Applies one run-view transition through the frozen table under the
    // runtime mutex. Returns nullopt when applied; NoOpTerminal and Rejected
    // carry the corresponding Error. Leaving WaitingUser also drops the
    // record's staged decision details.
    [[nodiscard]] std::optional<Error> commit_transition(RunRecord &run, WorkflowRunState target);
    // Commits the terminal transition, emits WorkflowRunSettled and settles
    // the carrier task through the control plane (tolerating idempotent
    // outcomes). Returns the transition error, if any.
    [[nodiscard]] std::optional<Error> settle_terminal(RunRecord &run,
                                                       WorkflowRunState terminal_state,
                                                       const std::string &safe_summary);

    // Single append path for runtime events: stamps the runtime/session
    // identity, binds the task when one owns the event, and counts store
    // rejections without disturbing the control path. Callers gate on the
    // event store being present. Returns the committed event id so callers
    // that anchor provenance on the fact can reference it.
    std::optional<EventId> append_event(TaskId task, EventPayload payload);

    void emit_run_started(const RunRecord &run);
    void emit_step_started(const RunRecord &run, const WorkflowStep &step, std::uint32_t attempt);
    void emit_step_settled(const RunRecord &run, const WorkflowStep &step,
                           const WorkflowStepRecord &record);
    // Emits WorkflowRunSettled and stores the appended event id on the run
    // record as the provenance anchor for stage-F memory writes.
    void emit_run_settled(RunRecord &run, const std::string &safe_summary);
    void emit_patch_proposed(const RunRecord &run, const WorkflowPatchId &patch_id,
                             const Sha256Digest &digest, WorkflowPatchTarget target,
                             const std::string &reason_code);
    void emit_patch_applied(const RunRecord &run, const WorkflowPatchId &patch_id);
    void emit_patch_rejected(const RunRecord &run, const WorkflowPatchId &patch_id,
                             const std::string &reason_code);
    void emit_policy_switched(const RunRecord &run, WorkflowPolicy from, WorkflowPolicy to);
    void emit_decision_raised(const RunRecord &run, const WorkflowDecisionRequest &decision);
    void emit_decision_resolved(const RunRecord &run, const WorkflowDecisionId &decision_id,
                                WorkflowDecisionResolution resolution);
    // Session-scoped publish-gate audit events (DEC-025 §3): no run record
    // exists while the gate runs, so these carry the workflow identity.
    void emit_publish_proposed(const WorkflowId &workflow_id, const Sha256Digest &ir_digest,
                               const std::optional<WorkflowRunId> &source_run_id);
    void emit_publish_applied(const WorkflowId &workflow_id, const Sha256Digest &ir_digest,
                              const Sha256Digest &evidence, const WorkflowRunId &dry_run_id);
    void emit_publish_rejected(const WorkflowId &workflow_id, const Sha256Digest &ir_digest,
                               const std::string &reason_code);
    // Stage E navigation events (DEC-028 §4). Planned is emitted for both
    // DryRun and dispatching resolutions; Observed only after a real edge
    // dispatch, carrying the post-update edge confidence.
    void emit_navigation_planned(const RunRecord &run, const WorkflowStep &step,
                                 const NavigationPlan &plan);
    void emit_navigation_observed(const RunRecord &run, const WorkflowStep &step,
                                  const AppModelTransition &transition, bool success);

    // Stage E Navigate execution (DEC-028 §3): screen read, target check,
    // planning (DryRun stops here), per-edge tool dispatch with arrival
    // verification and confidence write-back. Returns nullopt on success with
    // the step record filled; `cancelled` mirrors dispatch_step semantics.
    [[nodiscard]] std::optional<Error>
    execute_navigate_step(RunRecord &run, const WorkflowStep &step, std::size_t index,
                          const OperationContext &parent, const DriveFlags &flags,
                          WorkflowStepRecord &record, bool &cancelled);
    // The run's predicate context merged with the host screen state snapshot
    // (DEC-028 §2): screen_state:<id> (true) for the current state plus
    // screen_state:current (id string); nothing injected without a snapshot.
    // The provider is invoked without holding the runtime mutex.
    [[nodiscard]] JsonValue evaluation_context(const RunRecord &run,
                                               const ScreenStateSnapshot *known = nullptr) const;
    // Confidence write-back for one traversed edge (DEC-027 §2 pure update
    // under the mutex); events are emitted outside it.
    void note_navigation_outcome(RunRecord &run, const WorkflowStep &step,
                                 const AppModelTransition &transition, bool success,
                                 std::uint64_t now_ms, std::uint64_t revision);
    [[nodiscard]] Result<void>
    check_navigation_authority(std::uint64_t revision, const NavigationWorldFacts *binding,
                               const OperationContext &context,
                               std::optional<std::uint64_t> epoch = {}) const;
    [[nodiscard]] Result<ScreenStateSnapshot>
    observe_navigation_screen(const NavigationWorldFacts &binding, const OperationContext &context,
                              std::uint64_t revision, std::uint64_t epoch);
    [[nodiscard]] bool navigation_context_installed() const;

    // Stage F learning loop (DEC-030). record_episode runs on the settling
    // thread after the carrier task settles: DryRun runs skip by design, and
    // a memory write failure never touches the already-settled terminal
    // state (it lands in a diagnostic counter and the failed audit event).
    // retrieve_lessons runs on the drive thread after a failure-driven
    // escalation commits: store queries happen without the runtime mutex
    // and the bounded results land in the run record under it. Both are
    // NoOps without a learning context.
    void record_episode(RunRecord &run, WorkflowRunState terminal_state);
    void retrieve_lessons(RunRecord &run);
    [[nodiscard]] static Result<MemoryQueryResult>
    query_verified_recovery_lessons(const IMemory &memory, const MemoryQuery &query);
    void emit_episode_recorded(const RunRecord &run, const Sha256Digest &digest,
                               const std::string &outcome, const std::string &reason_code);
    void emit_lesson_recorded(const RunRecord &run, const Sha256Digest &digest,
                              const std::string &outcome, const std::string &reason_code);

    // One carrier-withdrawal poll of the timer-driven monitor tick chain;
    // re-arms itself under the monitor mutex unless the drive is stopping.
    void withdrawal_tick(const std::shared_ptr<WithdrawalMonitor> &monitor);
    [[nodiscard]] WorkflowRunResult drive(RunRecord &run, const OperationContext &context);
    void assemble_result(const RunRecord &run, WorkflowRunResult &result) const;
    void settle_step(RunRecord &run, const WorkflowStep &step, const WorkflowStepRecord &record);
    [[nodiscard]] std::size_t step_index(const RunRecord &run, const StepId &step_id) const;
    // Handles one failed step: records it, consults the recovery hook and
    // either redirects the cursor (returning true), escalates to a wait
    // state (returning false) or settles the run Failed (returning false).
    [[nodiscard]] bool handle_step_failure(RunRecord &run, const WorkflowStep &step,
                                           std::size_t index, const Error &failure);
    // Escalation paths (DEC-023 §1). Both return nullopt when the run is in
    // the wait state (the drive must stop) and the failure otherwise; the
    // caller decides the fallback. escalate_waiting_* consume the run's
    // escalation budget; enter_waiting_agent (checkpoint handoffs) does not.
    [[nodiscard]] std::optional<Error> enter_waiting_agent(RunRecord &run,
                                                           const std::string &reason);
    [[nodiscard]] std::optional<Error> escalate_waiting_agent(RunRecord &run,
                                                              const std::string &reason);
    [[nodiscard]] std::optional<Error> escalate_waiting_user(RunRecord &run,
                                                             WorkflowDecisionRequest decision);
    [[nodiscard]] bool step_tool_has_side_effects(const RunRecord &run, std::size_t index) const;
    [[nodiscard]] Result<void> dispatch_step(RunRecord &run, const WorkflowStep &step,
                                             std::size_t index, const OperationContext &parent,
                                             const DriveFlags &flags, WorkflowStepRecord &record,
                                             bool &cancelled);
    // One BuiltIn-boundary invocation shared by step tools and navigation
    // edge actions (stage E): bounded submit_auto dispatch with the common
    // cancellation probe, deadline and error mapping.
    [[nodiscard]] Result<ToolExecutionRecord>
    dispatch_tool_invocation(RunRecord &run, const ExposedToolSpec &tool, const JsonValue &input,
                             const std::string &call_id, const OperationContext &parent,
                             const DriveFlags &flags, bool &cancelled,
                             std::function<Result<void>(const OperationContext &)> preflight = {});
    [[nodiscard]] Result<Observation> observe_for_verification(const RunRecord &run,
                                                               const WorkflowStep &step,
                                                               const OperationContext &parent);
    [[nodiscard]] Result<void> resolve_interrupted_step(RunRecord &run);
    // Patch pipeline (DEC-024 §2/§3). submit_patch performs admission and
    // validation and either queues (running) or applies immediately;
    // apply_patch performs the atomic effective-state transition, audit
    // events and epoch advance. Both fail closed with deterministic codes.
    [[nodiscard]] Result<WorkflowPatchOutcome>
    submit_patch(RunRecord &run, const WorkflowPatchId &patch_id,
                 const std::vector<WorkflowPatchEntry> &entries, bool decision_confirmed);
    [[nodiscard]] std::optional<Error> apply_patch(RunRecord &run, const WorkflowPatchId &patch_id,
                                                   const Sha256Digest &digest,
                                                   const std::vector<WorkflowPatchEntry> &entries,
                                                   bool decision_confirmed,
                                                   const std::string &reason_code);
    void drain_pending_patches(RunRecord &run);
    [[nodiscard]] std::vector<WorkflowPatchEntry>
    rollback_entries(const RunRecord &run, const AppliedPatch &target) const;
    [[nodiscard]] Result<JsonValue> execute_operation(WorkflowOperation operation,
                                                      const JsonValue &arguments);
    [[nodiscard]] Result<JsonValue> execute_user_input(const JsonValue &arguments);
    // Shared continuation for resume_run and resolve_decision: resumes the
    // carrier task, re-observes, commits Running and launches the drive.
    [[nodiscard]] Result<WorkflowRunView> continue_run(RunRecord &run);
    [[nodiscard]] WorkflowRunState run_state(const RunRecord &run) const;
    [[nodiscard]] JsonValue predicate_context_copy(const RunRecord &run) const;

    kairo::Executor &executor_;
    MiraRuntime &runtime_;
    SessionId session_;
    std::shared_ptr<IEnvironment> environment_;
    WorkflowRuntimeConfig config_;

    mutable std::mutex mutex_;
    std::unordered_map<WorkflowRunId, std::unique_ptr<RunRecord>, StrongIdHash<WorkflowRunId>>
        runs_;
    std::unordered_map<WorkflowId, WorkflowVersionHistory, StrongIdHash<WorkflowId>> library_;
    std::unordered_map<Sha256Digest, WorkflowDefinition, Sha256DigestHash> definitions_;
    // TR2 tool-reference wiring (DEC-040 §18.2): per-version mounted
    // manifests, keyed (workflow_id -> content digest -> manifest). Capacity
    // bounded by WorkflowRuntimeConfig::max_mounted_tool_refs.
    std::unordered_map<WorkflowId,
                       std::unordered_map<Sha256Digest, WorkflowToolRefManifest, Sha256DigestHash>,
                       StrongIdHash<WorkflowId>>
        tool_refs_;
    std::size_t mounted_tool_refs_ = 0;
    std::size_t active_runs_ = 0;
    std::size_t async_drives_ = 0;
    bool accepting_ = true;
    bool shut_down_ = false;

    std::shared_ptr<IEventStore> events_;
    RuntimeId runtime_id_;
    std::shared_ptr<BuiltinToolRegistry> tools_;
    // Stage E navigation context (DEC-027/028): the installed App Model
    // projection and the host screen-state callback. Both are guarded by
    // mutex_; the provider is copied out and invoked without the lock.
    std::optional<AppModel> app_model_;
    ScreenStateProvider screen_state_provider_;
    Sha256Digest app_model_installed_digest_;
    std::uint64_t navigation_revision_ = 0;
    std::shared_ptr<const NavigationWorldFacts> navigation_world_facts_;
    // Learning backend, scopes and retrieval bounds (DEC-030 and DEC-139).
    // Guarded by mutex_; store calls run without the lock.
    std::shared_ptr<IMemory> learning_memory_;
    MemoryScope learning_scope_;
    std::optional<MemoryScope> learning_skill_scope_;
    WorkflowLearningLimits learning_limits_;
    std::uint64_t learning_revision_ = 0;
    std::uint64_t learning_environment_revision_ = 0;
    // Callers hold mutex_.
    [[nodiscard]] const MemoryScope &skill_learning_scope_locked() const noexcept {
        return learning_skill_scope_ ? *learning_skill_scope_ : learning_scope_;
    }
    // Lessons already recorded per run (idempotent replay without a store
    // round-trip). Guarded by mutex_.
    std::unordered_map<WorkflowRunId, WorkflowRecoveryLesson, StrongIdHash<WorkflowRunId>>
        recorded_lessons_;

    std::atomic<std::uint32_t> event_emit_failures_{0};
    std::atomic<std::uint32_t> task_settlement_failures_{0};
    std::atomic<std::uint32_t> monitor_failures_{0};
    std::atomic<std::uint32_t> episode_record_failures_{0};
    std::atomic<std::uint32_t> lesson_record_failures_{0};
    std::atomic<std::uint32_t> retrieval_failures_{0};
};

} // namespace mira
