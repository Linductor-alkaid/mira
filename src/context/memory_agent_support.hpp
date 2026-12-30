#pragma once

#include <mira/memory_agent.hpp>
#include <mira/model_digest.hpp>

#include <kairo/executor.hpp>

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <map>
#include <mutex>
#include <set>
#include <thread>

namespace mira {
namespace memory_agent_support {
inline Error error(ErrorCode code, const char *message) {
    Error e;
    e.code = code;
    e.domain = "mira.memory_agent";
    e.safe_message = message;
    return e;
}
inline bool same_owner(const OperationContext &context, const AgentLoopSpec &spec) {
    return context.task == spec.task_id && context.session == spec.session_id &&
           context.task_epoch == spec.task_epoch;
}
inline bool request_current(const MemoryWorkBinding &binding) noexcept {
    try {
        return !binding.request_current || binding.request_current();
    } catch (...) {
        return false;
    }
}
[[nodiscard]] JsonValue history_json(const std::vector<ModelInputItem> &history);
[[nodiscard]] bool complete_history(const std::vector<ModelInputItem> &history);
[[nodiscard]] std::string scope_key(const MemoryScope &scope);
[[nodiscard]] SessionId control_partition();
[[nodiscard]] Result<void> validate_proposal(const MemoryAgentProposal &proposal,
                                             const MemoryAgentInput &input, std::size_t bytes);
[[nodiscard]] std::optional<MemoryAgentRecordRejectReason>
record_candidate_rejection(const MemoryAgentMemory &proposal, std::size_t event_count);
inline bool record_page_needs_retry(const ConsolidationReport &report) {
    return report.candidates_truncated != 0 || !report.pending_approval.empty() ||
           std::ranges::any_of(report.entries, [](const ConsolidationEntry &entry) {
               return entry.reason_code == "conflict-retrieval-unavailable" ||
                      entry.reason_code == "store-rejected-mutation";
           });
}

class Worker final : public kairo::IBlockingIoWorker {
  public:
    explicit Worker(std::function<void(kairo::StopToken)> run) : run_(std::move(run)) {}
    void run(kairo::StopToken stop) override { run_(stop); }
    void wakeup() noexcept override {} // Provider waits use the bounded OperationContext.
  private:
    std::function<void(kairo::StopToken)> run_;
};
} // namespace memory_agent_support

struct MemoryAgentService::State final : std::enable_shared_from_this<State> {
    struct PreparedPreference final {
        MutationId id;
        PreferenceIntent intent;
        Sha256Digest statement_digest;
        Sha256Digest previous_value_digest;
        std::optional<MemoryIntentTarget> target;

        [[nodiscard]] bool matches(MutationId candidate_id, PreferenceIntent candidate_intent,
                                   const Sha256Digest &digest) const {
            return id == candidate_id && intent == candidate_intent && statement_digest == digest;
        }
    };
    struct Work final {
        MemoryWorkBinding binding;
        std::optional<PreparedPreference> prepared_preference;
        std::uint64_t revision = 1;
        struct RecordCursor final {
            SessionSequence through = 0;
            std::optional<SessionSequence> snapshot;
        };
        std::map<std::string, RecordCursor> record_cursors;
        std::optional<SessionSequence> record_through;
        bool active = true;
        bool revoked = false;
        bool input_pending = false;
        std::vector<ContextItem> candidates;
        std::vector<MemoryUseCandidate> memory_candidates;
        std::chrono::system_clock::time_point cache_until{};
        std::vector<ModelInputItem> prefix;
        std::vector<ModelInputItem> compacted;
        std::vector<ModelInputItem> captured;
    };
    struct Job final {
        OperationId id = OperationId::generate();
        MemoryAgentRequest request;
        MemoryWorkBinding binding;
        std::uint64_t revision = 0;
        std::uint64_t after_sequence = 0;
        std::optional<SessionSequence> record_snapshot;
        std::optional<SessionSequence> record_through;
        bool record_blocked = false;
        OperationContext context;
        std::atomic<bool> cancelled{false};
        bool done = false;
        bool claimed = false;
        std::thread::id worker_id;
        // Closed role/task prefixes grow; the endpoint is progress, not identity.
        std::map<std::string, SessionSequence> source_record_cursors;
        [[nodiscard]] static std::string range_cursor_key(const std::string &scope,
                                                          MemoryWorkSourceRange source) {
            source.through_sequence = source.from_sequence;
            return scope + "|" + memory_work_source_range_key(source);
        }
        [[nodiscard]] std::string source_cursor_key(const MemoryWorkSourceRange &source) const {
            auto scope = memory_agent_support::scope_key(*request.write_scope);
            // A growing role prefix must resume the original single-source cursor.
            if (request.record_through && source.task_id == binding.work.task_id)
                return scope;
            return request.record_through ? range_cursor_key(scope, source)
                                          : scope + "|" + memory_work_source_range_key(source);
        }
        std::optional<kairo::WorkerHandle> worker;
        std::promise<Result<MemoryAgentResult>> promise;
        std::shared_future<Result<MemoryAgentResult>> future = promise.get_future().share();
    };
    State(kairo::Executor &ex, std::shared_ptr<IMemory> store, std::shared_ptr<IEventStore> log,
          RuntimeId id, MemoryAgentProcessor model, MemoryAgentConfig bounds)
        : executor(ex), memory(std::move(store)), events(std::move(log)), runtime(id),
          processor(std::move(model)), config(std::move(bounds)) {}
    kairo::Executor &executor;
    std::shared_ptr<IMemory> memory;
    std::shared_ptr<IEventStore> events;
    RuntimeId runtime;
    MemoryAgentProcessor processor;
    MemoryAgentConfig config;
    mutable std::mutex mutex;
    // Serializes version checks with mutation/erase; never held across models.
    std::mutex commit_mutex;
    std::mutex close_mutex;
    std::condition_variable cv;
    // MemoryWorkId is the primary owner identity. TaskId lookups are a
    // compatibility seam for business lifecycle APIs and scan this single
    // source of truth instead of maintaining a second mutable index.
    std::map<MemoryWorkId, Work> works;
    [[nodiscard]] Work *find_work(MemoryWorkId) noexcept;
    [[nodiscard]] Work *find_work(TaskId) noexcept;
    [[nodiscard]] Result<MemoryWorkId> work_id_for(TaskId) const;
    [[nodiscard]] const Work *find_work(MemoryWorkId) const noexcept;
    [[nodiscard]] const Work *find_work(TaskId) const noexcept;
    std::map<OperationId, std::shared_ptr<Job>> jobs;
    bool closing = false;
    bool initialized = false;
    std::set<std::string> blocked_scopes;
    struct RecordForget final {
        std::string scope;
        Sha256Digest identity;
        std::vector<MutationId> preferences;
        bool durable = false;
        bool complete = false;
        bool target_changed = false;
    };
    // Receipts use commit_mutex; the temporary holds also use mutex for admission.
    std::map<OperationId, RecordForget> record_forgets;
    std::map<std::string, OperationId> record_forget_holds;
    struct ScopeForget final {
        std::string scope;
        Sha256Digest identity;
        bool session = false;
        bool conversation_index = false;
        bool durable = false;
        std::optional<ErasureCounts> completed;
    };
    // Covered by commit_mutex. blocked_scopes is also used by admission under mutex.
    std::map<OperationId, ScopeForget> scope_forgets;
    [[nodiscard]] Result<bool> restore_scope_forget(const EventEnvelope &);
    [[nodiscard]] Result<void> block_scope(const MemoryScope &);
    [[nodiscard]] bool scope_forget_owns(std::string_view) const;
    // mutex held
    [[nodiscard]] const MemoryWorkBinding *
    authorized_value_work(const PrincipalContext &, const OperationContext &,
                          const std::function<bool()> &) const;
    [[nodiscard]] Result<MemoryWorkBinding> record_intent_binding(const PrincipalContext &,
                                                                  const MemoryScope &,
                                                                  const OperationContext &) const;
    [[nodiscard]] Result<std::optional<MemoryIntentTarget>>
    find_intent_target(const PrincipalContext &, const MemoryWorkBinding &, const MemoryScope &,
                       MemoryKind, std::string_view claim_key, const OperationContext &,
                       std::string_view expected_value = {}) const;
    [[nodiscard]] bool record_forget_held(const MemoryWorkBinding &) const; // mutex held
    [[nodiscard]] Result<bool> restore_record_forget(const EventEnvelope &);
    [[nodiscard]] Result<void> clean_record_forget(const RecordForget &);
    struct Projection final {
        ArtifactDescriptor artifact;
        std::vector<std::string> scopes;
    };
    std::map<ArtifactId, Projection> projections;
    std::optional<Error> audit_error;
    // Optional recall embedder (DEC-111); guarded by mutex and frozen at
    // initialize() so jobs never observe a mid-flight producer swap.
    std::shared_ptr<IEmbeddingProvider> recall_embedder;
    struct PreferenceEntry final {
        PreferenceProposal proposal;
        PrincipalContext owner; // Only identity/version populated on replay; never grants.
        Sha256Digest request_digest;
        ArtifactDescriptor artifact;
    };
    // Protected by commit_mutex; the initializer also holds mutex. Bounded
    // receipts are projections of the control stream, not a second database.
    std::map<MutationId, PreferenceEntry> preference_entries;
    std::optional<Error> preference_fence;
    [[nodiscard]] Result<void> preference_available(const OperationContext &) const;
    [[nodiscard]] Result<void> append_preference(const char *, JsonValue::Object,
                                                 EventId = EventId{});
    [[nodiscard]] Result<bool> restore_preference(const EventEnvelope &);
    [[nodiscard]] Result<PreferenceProposal>
    read_preference(const PreferenceEntry &, bool for_erasure = false,
                    std::optional<ControlIngressId> expected_source = std::nullopt) const;
    [[nodiscard]] Result<void> erase_preference_bodies(const std::string &, bool privacy);
    [[nodiscard]] Result<void> invalidate_preference_proposals(const MemoryScope &);
    [[nodiscard]] Result<void> clean_preference_bodies();
    [[nodiscard]] Result<void> clean_preference_body(const PreferenceEntry &);
    struct PreferenceIntentAuthority final {
        const PrincipalContext &principal;
        PreferenceIntent intent;
        std::optional<ControlIngressId> input_source;
    };
    [[nodiscard]] Result<PreferenceProposal>
    propose_preference(PreferenceProposalRequest, const OperationContext &,
                       std::optional<PreferenceIntentAuthority> = std::nullopt);
    [[nodiscard]] Result<PreferenceProposal> decide_preference(const PrincipalContext &, MutationId,
                                                               Sha256Digest, ConfirmationDecision,
                                                               const OperationContext &);

    [[nodiscard]] Result<void> validate() const;
    [[nodiscard]] Result<void> validate_binding(const MemoryWorkBinding &) const;
    [[nodiscard]] Result<void> emit(const Job &job, const char *type,
                                    const MemoryAgentResult *result = nullptr);
    [[nodiscard]] Result<Work::RecordCursor> read_record_cursor(SessionId partition) const;
    [[nodiscard]] Result<void> restore_record_cursor(Job &);
    [[nodiscard]] Result<void> refresh_after_record(Job &);
    using Positions = std::map<SessionId, Work::RecordCursor>;
    [[nodiscard]] Positions record_positions(const Job &, Work::RecordCursor) const;
    [[nodiscard]] Result<void> save_source_cursors(const Positions &);
    // Open selections are recovered from the existing control partition (commit_mutex).
    std::map<ArtifactId, ArtifactDescriptor> selections;
    [[nodiscard]] Result<void> restore_selection(const EventEnvelope &);
    [[nodiscard]] Result<void> resume_selections(Job *job = nullptr);
    [[nodiscard]] Result<ArtifactId> save_selection(std::vector<MemoryCandidate> &,
                                                    std::span<const EventEnvelope>,
                                                    const MemoryScope &, const Positions &,
                                                    const Timestamp &);
    [[nodiscard]] Result<void> finish_selection(ArtifactId);
    [[nodiscard]] Result<void> save_record_snapshot(const Job &, SessionSequence snapshot);
    [[nodiscard]] Result<void> save_record_cursor(const Job &, const Work::RecordCursor &,
                                                  const MemoryAgentResult &);
    [[nodiscard]] bool current(const Job &job) const; // mutex held
    void invalidate(Work &work, const Job *except = nullptr); // mutex held
    [[nodiscard]] Result<MemoryAgentHandle> submit(MemoryAgentRequest request,
                                                   OperationContext context);
    [[nodiscard]] Result<std::optional<MemoryAgentHandle>> submit(
        MemoryAgentRequest request, OperationContext context,
        std::optional<std::span<const MemoryWorkSourceRange>> closed_prefix);
    void run(const std::shared_ptr<Job> &job, kairo::StopToken stop);
    [[nodiscard]] Result<MemoryAgentResult> execute(const std::shared_ptr<Job> &job,
                                                    const OperationContext &context);
    [[nodiscard]] Result<std::optional<MemoryAgentResult>> result(OperationId id) const;
    [[nodiscard]] Result<ArtifactDescriptor> store_projection(const Job &job,
                                                              const MemoryAgentInput &input,
                                                              const MemoryAgentProposal &proposal);
    [[nodiscard]] Result<void> restore_projection(const JsonValue &payload);
    [[nodiscard]] Result<void> erase_projections(const std::string &scope);
};

[[nodiscard]] BuiltinToolRegistration preference_proposal_tool(
    std::function<Result<PreferenceProposal>(PreferenceProposalRequest, const OperationContext &)>);
} // namespace mira
