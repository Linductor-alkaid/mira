#pragma once

#include <mira/context_consolidation.hpp>
#include <mira/context_curator.hpp>
#include <mira/context_rerank.hpp>
#include <mira/context_retrieval.hpp>
#include <mira/context_working_context.hpp>
#include <mira/core_contracts.hpp>
#include <mira/event_store.hpp>
#include <mira/memory_contracts.hpp>
#include <mira/memory_embedding.hpp>
#include <mira/task_checkpoint.hpp>

#include <atomic>
#include <chrono>
#include <cstdint>
#include <functional>
#include <future>
#include <memory>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

namespace kairo {
class Executor;
} // namespace kairo

namespace mira {

// ---------------------------------------------------------------------------
// Executor supervision for Context/Memory operations (M4-16)
// ---------------------------------------------------------------------------

// Operation classes and their shutdown semantics:
// - Critical: checkpoint writes and privacy erasure. Never silently dropped;
//   shutdown waits (bounded) for accepted critical work to settle.
// - Interactive: context preparation and retrieval on the Task path.
//   Deadline-bounded, rejected once closing starts.
// - Deferrable: consolidation, index rebuild and GC. Cancelled cooperatively
//   at shutdown; their futures resolve with a Cancelled error.
enum class SupervisedOpClass : std::uint8_t { Critical, Interactive, Deferrable };

[[nodiscard]] std::string supervised_op_class_name(SupervisedOpClass op_class);

// Cooperative cancellation probe handed to supervised operations. A tiny
// portable stand-in for std::stop_token: the Android NDK (API 24, r26)
// libc++ does not ship <stop_token>, and Mira's public headers must build
// on every supported platform. Deferrable operations receive a live probe;
// critical and interactive operations receive an always-false probe.
class SupervisorToken final {
  public:
    SupervisorToken() noexcept = default;
    // Constructed by the supervisor with its shared stop flag.
    explicit SupervisorToken(std::shared_ptr<const std::atomic<bool>> flag) noexcept
        : flag_(std::move(flag)) {}

    [[nodiscard]] bool stop_requested() const noexcept {
        return flag_ != nullptr && flag_->load(std::memory_order_acquire);
    }

  private:
    std::shared_ptr<const std::atomic<bool>> flag_;
};

struct SupervisorConfig final {
    // Bounded in-flight operations; submissions beyond it fail with
    // ResourceExhausted instead of unbounded queueing.
    std::size_t max_in_flight = 64;
    std::chrono::milliseconds critical_drain_timeout{10'000};
    [[nodiscard]] Result<void> validate() const;
};

struct SupervisorStats final {
    std::uint64_t admitted = 0;
    std::uint64_t rejected_closed = 0;
    std::uint64_t rejected_capacity = 0;
    std::uint64_t completed = 0;
    std::uint64_t failed = 0;
    std::uint64_t cancelled = 0;
    std::uint64_t events_emitted = 0;
    std::uint64_t event_sink_failures = 0;
};

struct SupervisorShutdownReport final {
    std::uint64_t critical_settled = 0;
    std::uint64_t critical_failed = 0;
    std::uint64_t deferrable_cancelled = 0;
    bool critical_drain_complete = true;
    std::string note;
};

// Routes Context/Memory work through the Executor with visible ownership,
// bounded admission, cooperative cancellation and the design §17.2 shutdown
// order: stop producers, cancel deferrable work, settle critical work, then
// let the host close the stores and the Executor.
class ContextMemorySupervisor final {
  public:
    // The Executor must outlive the supervisor. The optional event sink
    // receives sanitized diagnostic events (design Context/Memory §20); the
    // runtime/session ids stamp those events.
    ContextMemorySupervisor(kairo::Executor &executor, SupervisorConfig config = SupervisorConfig{},
                            IEventStore *event_sink = nullptr, RuntimeId runtime_id = RuntimeId{},
                            SessionId session_id = SessionId{});
    ~ContextMemorySupervisor();

    ContextMemorySupervisor(const ContextMemorySupervisor &) = delete;
    ContextMemorySupervisor &operator=(const ContextMemorySupervisor &) = delete;

    // Submits one operation. The returned future always resolves: with the
    // operation result, a rejection error, or a Cancelled error when a
    // deferrable operation is cancelled at shutdown.
    //
    // `outcome_event` names the event a successful operation reports; an
    // empty name uses the label's default. It lets a routed operation
    // report the transition it caused (a supersede, a tombstone) rather
    // than the generic completion (design Context/Memory §20).
    template <typename T>
    [[nodiscard]] std::future<Result<T>> submit(std::string label, SupervisedOpClass op_class,
                                                std::function<Result<T>(SupervisorToken)> op,
                                                std::string outcome_event = {});

    // Convenience wrappers for the common routing decisions (§5 of the M4
    // plan). All of them are synchronous store/component calls wrapped in
    // Executor-managed tasks; futures must be consumed by the caller.
    [[nodiscard]] std::future<Result<std::optional<TaskCheckpoint>>>
    schedule_checkpoint(CheckpointCoordinator &coordinator, TaskId task, SessionId session,
                        CheckpointTrigger trigger, Timestamp now);
    [[nodiscard]] std::future<Result<MemoryQueryResult>> schedule_memory_query(IMemory &memory,
                                                                               MemoryQuery query);
    // Layer 1 retrieval (M17): Interactive class with the query's soft
    // deadline; the future must be consumed like every other wrapper.
    [[nodiscard]] std::future<Result<ContextRetrievalResult>>
    schedule_context_retrieval(IContextRetriever &retriever, ContextQuery query,
                               RetrievalBudget budget);
    // Layer 2 rerank (M18): Interactive class; a reranker failure degrades to
    // the retrieval order at the call site, so errors resolve the future
    // instead of blocking. The future must be consumed like every other
    // wrapper.
    [[nodiscard]] std::future<Result<std::vector<RankedContextItem>>>
    schedule_context_rerank(IContextReranker &reranker, ContextQuery query,
                            std::vector<ContextCandidate> candidates);
    // Layer 3 consolidation (M19): Deferrable class per design §7 — a model
    // call without a request-path deadline, where the five-tuple commit
    // validation is the backstop for late results. The supervisor's
    // cancellation probe travels inside `options`; cancelled work resolves
    // its future with a Cancelled error at shutdown. The future must be
    // consumed like every other wrapper.
    [[nodiscard]] std::future<Result<ConversationCheckpoint>>
    schedule_context_consolidation(ISemanticConsolidator &consolidator, ConversationSegment segment,
                                   ConsolidationOptions options);
    // Working Context commit (M20, Stage W1): Deferrable class per the
    // curator design §8 — the snapshot chain refreshes opportunistically and
    // Stage W2 swaps the deterministic projection for a model-mediated
    // curator behind this same route, so shutdown semantics stay unchanged.
    // Deterministic projection + monotonic commit in one supervised step;
    // the future must be consumed like every other wrapper.
    [[nodiscard]] std::future<Result<WorkingContextCommitOutcome>>
    schedule_working_context_commit(IWorkingContextStore &store, ConversationCheckpoint checkpoint,
                                    WorkingContextIdentity identity, WorkingContextCommitState live,
                                    WorkingContextMergeOptions options);
    // Working Context curation (M21, Stage W2): the model-mediated curator
    // behind the same Deferrable route semantics as the deterministic commit
    // above (curator design §8) — curation plus monotonic commit in one
    // supervised step. The supervisor's stop flag travels inside `options`
    // as the cooperative cancellation probe; shutdown rejects new work and
    // resolves cancelled in-flight futures with a Cancelled error. A curator
    // failure resolves the future with that error and commits nothing: the
    // caller keeps the previous snapshot and closes requests as before
    // (design §9). The future must be consumed like every other wrapper.
    [[nodiscard]] std::future<Result<WorkingContextCommitOutcome>>
    schedule_working_context_curate(IContextCurator &curator, IWorkingContextStore &store,
                                    std::optional<WorkingContextSnapshot> previous,
                                    ConversationCheckpoint checkpoint,
                                    std::vector<ConversationSegmentEntry> recent_events,
                                    WorkingContextCommitState live, ContextCurationOptions options);
    [[nodiscard]] std::future<Result<MemoryMutationResult>>
    schedule_mutation(IMemory &memory, MemoryMutation mutation);
    [[nodiscard]] std::future<Result<ErasureResult>> schedule_erasure(IMemory &memory,
                                                                      ErasureRequest request);
    [[nodiscard]] std::future<Result<MemoryCompactionResult>>
    schedule_retention_sweep(IMemory &memory, MemoryScope scope);
    // Cross-scope retention sweep (design Context/Memory §16.4): one bounded
    // pass over every scope, Deferrable class like the per-scope sweep — a
    // retention pass never blocks the Task path. The caller repeats the
    // pass while the result reports more_pending. The future must be
    // consumed like every other wrapper.
    [[nodiscard]] std::future<Result<MemoryCompactionResult>>
    schedule_global_retention_sweep(IMemoryRetentionSweep &sweep, MemorySweepOptions options);
    // Vector projection repair (design Context/Memory §14.4/§17): one bounded
    // pass that brings the rebuildable embedding projection back in line with
    // the authoritative records. Deferrable class — a projection rebuild is
    // deferrable by construction. The pass reports the projection's state as
    // events: MemoryIndexLagged when it finds records without a vector, and
    // MemoryIndexRebuilt when it repaired some. The future must be consumed
    // like every other wrapper.
    [[nodiscard]] std::future<Result<MemoryEmbeddingRepairReport>> schedule_embedding_repair(
        MemoryEmbeddingIndexer &indexer, IMemory &memory, MemoryScope scope,
        MemoryEmbeddingRepairOptions options = MemoryEmbeddingRepairOptions{});

    // Executes the §17.2 shutdown order once; subsequent submissions are
    // rejected. Does not close stores or the Executor (host-owned).
    SupervisorShutdownReport begin_shutdown();
    // Stop admission and request cancellation even if the caller cannot wait.
    SupervisorShutdownReport begin_shutdown(std::chrono::steady_clock::time_point deadline);

    [[nodiscard]] bool closed() const;
    [[nodiscard]] SupervisorStats stats() const;

  private:
    class Impl;
    // Type-erased admission path so the public template never needs the
    // Impl definition. The thunk must invoke `settle(failed, degraded)`
    // BEFORE resolving the caller's promise: once the future resolves, the
    // caller may immediately read stats()/events, so accounting must already
    // be complete (this ordering is what the shutdown test relies on).
    [[nodiscard]] Result<void> submit_erased(
        const std::string &label, SupervisedOpClass op_class, const std::string &outcome_event,
        std::function<void(SupervisorToken, const std::function<void(bool failed, bool degraded,
                                                                     bool cancelled)> &settle)> op);

    std::unique_ptr<Impl> impl_;
};

namespace supervisor_detail {
[[nodiscard]] inline Error make_error(ErrorCode code, const char *message) {
    Error error;
    error.code = code;
    error.domain = "mira.context_memory_supervisor";
    error.safe_message = message;
    return error;
}
} // namespace supervisor_detail

template <typename T>
std::future<Result<T>> ContextMemorySupervisor::submit(std::string label,
                                                       SupervisedOpClass op_class,
                                                       std::function<Result<T>(SupervisorToken)> op,
                                                       std::string outcome_event) {
    auto promise = std::make_shared<std::promise<Result<T>>>();
    auto future = promise->get_future();
    const auto rejection = submit_erased(
        label, op_class, outcome_event,
        [promise, op = std::move(op)](
            SupervisorToken token,
            const std::function<void(bool failed, bool degraded, bool cancelled)> &settle) mutable {
            if (token.stop_requested()) {
                // Cancelled deferrable work resolves its future instead of
                // hanging it; nothing runs after the shutdown order begins.
                settle(false, false, true);
                promise->set_value(Result<T>(supervisor_detail::make_error(
                    ErrorCode::Cancelled, "deferrable operation cancelled at shutdown")));
                return;
            }
            Result<T> outcome = Result<T>(supervisor_detail::make_error(
                ErrorCode::Internal, "supervised operation produced no outcome"));
            try {
                if (op) {
                    outcome = op(token);
                } else {
                    outcome = Result<T>(supervisor_detail::make_error(
                        ErrorCode::InvalidArgument, "supervised operation is empty"));
                }
            } catch (const std::bad_alloc &) {
                outcome = Result<T>(supervisor_detail::make_error(
                    ErrorCode::ResourceExhausted, "supervised operation ran out of memory"));
            } catch (...) {
                outcome = Result<T>(supervisor_detail::make_error(
                    ErrorCode::Internal, "supervised operation failed with an exception"));
            }
            bool degraded = false;
            if constexpr (std::is_same_v<T, MemoryQueryResult> ||
                          std::is_same_v<T, ContextRetrievalResult>) {
                if (outcome.has_value()) {
                    degraded = outcome.value().quality.degraded;
                }
            }
            settle(!outcome.has_value(), degraded, false);
            promise->set_value(std::move(outcome));
        });
    if (!rejection) {
        Error error = rejection.error();
        promise->set_value(Result<T>(std::move(error)));
    }
    return future;
}

} // namespace mira
