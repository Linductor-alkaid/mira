#pragma once

#include <mira/environment.hpp>
#include <mira/memory_consolidation.hpp>
#include <mira/world_fact.hpp>

#include <cstddef>
#include <functional>
#include <memory>
#include <optional>
#include <vector>

namespace mira {

struct WorldFactRecordingBinding final {
    RuntimeId runtime;
    MemoryScope verified_scope;
    std::string verified_key;
    MemoryScope world_scope;
    WorldProperty property;
};

struct WorldFactSource final {
    SessionSequence sequence = 0;
    EventId event;
};

struct WorldFactRecordingPageOptions final {
    std::size_t limit = 8;                             // 1 to 32 inspected publications per pass
    std::optional<SessionSequence> through_sequence{}; // Optional sealed source bound
};

struct WorldFactRecordingOutcome final {
    WorldFactSource source;
    ConsolidationReport report;
};

struct WorldFactRecordingPage final {
    SessionSequence committed_through = 0;
    bool more_pending = false;
    std::vector<WorldFactRecordingOutcome> outcomes{};
};

// Pins the host's source and destination authorization through the mutation.
// The host serializes erasure and source invalidation with the lease lifetime.
class IWorldFactRecordingLease {
  public:
    virtual ~IWorldFactRecordingLease() = default;
    [[nodiscard]] virtual Result<void> validate() = 0;
};

using WorldFactRecordingLeaseAcquirer =
    std::function<Result<std::unique_ptr<IWorldFactRecordingLease>>(
        const WorldFactRecordingBinding &, const WorldFactSource &, const OperationContext &)>;

// Called in an Executor-managed host operation with an authorized store pair.
// The source is a committed v1 TaskFactVerified event in the context's task.
[[nodiscard]] Result<ConsolidationReport>
record_verified_world_fact(IMemory &memory, const IEventStore &events,
                           const WorldFactRecordingBinding &binding, const WorldFactSource &source,
                           const OperationContext &context,
                           const WorldFactRecordingLeaseAcquirer &acquire);

// The host authorizes the source stream, provides a durable destination and
// serializes passes for this binding in bounded Executor-managed operations.
// Each matched event still requires its own source and destination lease.
// A failed pass leaves the page eligible for idempotent replay.
[[nodiscard]] Result<WorldFactRecordingPage> advance_verified_world_facts(
    IMemory &memory, IEventStore &events, const WorldFactRecordingBinding &binding,
    const OperationContext &context, const WorldFactRecordingLeaseAcquirer &acquire,
    WorldFactRecordingPageOptions options = {});

// DEC-226: advance one page from a host-authorized session across tasks.
// Pass a session, deadline and operation ID with no task or task epoch.
// Per-event leases receive the original task and epoch from the publication.
// One host serializes passes for each session and mapping. The session cursor
// is independent of task cursors, and both use the original event identity.
[[nodiscard]] Result<WorldFactRecordingPage> advance_verified_world_session_facts(
    IMemory &memory, IEventStore &events, const WorldFactRecordingBinding &binding,
    const OperationContext &context, const WorldFactRecordingLeaseAcquirer &acquire,
    WorldFactRecordingPageOptions options = {});

// DEC-188: The host chooses the value and pins the same verified source
// authorization through confirmation of an already committed exact version.
[[nodiscard]] Result<WorldImportanceReceipt> confirm_verified_world_importance(
    IWorldImportanceStore &memory, const IEventStore &events,
    const WorldFactRecordingBinding &binding, const WorldFactSource &source,
    const WorldFactImportanceTarget &target, const OperationContext &context,
    const WorldFactRecordingLeaseAcquirer &acquire);

} // namespace mira
