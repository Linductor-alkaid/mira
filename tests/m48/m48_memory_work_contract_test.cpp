#include "support/test.hpp"
#include <mira/memory_work.hpp>

namespace {
using namespace mira;

MemoryWorkSourceRange source() {
    MemoryWorkSourceRange value;
    value.partition = "runtime-events";
    value.from_sequence = 10;
    value.through_sequence = 18;
    value.source_revision = 3;
    value.first_event_at.wall = WallTimePoint(std::chrono::seconds(10));
    value.last_event_at.wall = WallTimePoint(std::chrono::seconds(18));
    return value;
}

int validates_independent_identity_and_source_range() {
    const auto range = source();
    const auto id = memory_work_id_from_source(range);
    MIRA_CHECK(!id.is_nil());
    MIRA_CHECK(id == memory_work_id_from_source(range));

    auto changed = range;
    changed.source_revision = 4;
    MIRA_CHECK(id != memory_work_id_from_source(changed));

    MemoryWorkBatch batch;
    batch.work_id = id;
    batch.work_epoch = 1;
    batch.source = range;
    MIRA_CHECK(batch.validate());

    batch.work_id = MemoryWorkId{};
    MIRA_CHECK(!batch.validate());
    MIRA_CHECK(batch.validate().error().domain == "mira.memory.work");
    return 0;
}

int validates_memory_work_owner_spec() {
    MemoryWorkSpec spec;
    spec.work_id = MemoryWorkId::generate();
    spec.source_partition = SessionId::generate();
    spec.work_epoch = 1;
    spec.purpose = "memory-consolidation";
    spec.scopes.push_back(MemoryScope{MemoryScopeKind::Agent, "mira", std::nullopt});
    spec.constraints.push_back("do not widen source scope");
    MIRA_CHECK(spec.validate());

    auto invalid = spec;
    invalid.role = AgentRole::Decision;
    MIRA_CHECK(!invalid.validate());
    invalid = spec;
    invalid.scopes.clear();
    MIRA_CHECK(!invalid.validate());
    invalid = spec;
    invalid.source_partition = SessionId{};
    MIRA_CHECK(!invalid.validate());
    return 0;
}

int enforces_batch_state_transitions() {
    MemoryWorkBatch batch;
    batch.work_id = MemoryWorkId::generate();
    batch.work_epoch = 1;
    batch.source = source();

    MIRA_CHECK(batch.can_transition_to(MemoryWorkBatchState::Claimed));
    MIRA_CHECK(!batch.can_transition_to(MemoryWorkBatchState::Recording));
    batch.state = MemoryWorkBatchState::Claimed;
    MIRA_CHECK(batch.can_transition_to(MemoryWorkBatchState::SnapshotCaptured));
    batch.state = MemoryWorkBatchState::SnapshotCaptured;
    MIRA_CHECK(batch.can_transition_to(MemoryWorkBatchState::Recording));
    batch.state = MemoryWorkBatchState::Recording;
    MIRA_CHECK(batch.can_transition_to(MemoryWorkBatchState::ProposalValidated));
    batch.state = MemoryWorkBatchState::ProposalValidated;
    MIRA_CHECK(batch.can_transition_to(MemoryWorkBatchState::MemoryCommitted));
    batch.state = MemoryWorkBatchState::MemoryCommitted;
    MIRA_CHECK(batch.can_transition_to(MemoryWorkBatchState::ContextCheckpointed));
    batch.state = MemoryWorkBatchState::ContextCheckpointed;
    MIRA_CHECK(batch.can_transition_to(MemoryWorkBatchState::CursorAdvanced));
    batch.state = MemoryWorkBatchState::CursorAdvanced;
    MIRA_CHECK(batch.can_transition_to(MemoryWorkBatchState::Released));
    batch.state = MemoryWorkBatchState::Released;
    MIRA_CHECK(!batch.can_transition_to(MemoryWorkBatchState::Eligible));
    return 0;
}

int rejects_invalid_ranges() {
    auto range = source();
    range.partition.clear();
    MIRA_CHECK(!range.validate());
    range = source();
    range.from_sequence = 0;
    MIRA_CHECK(!range.validate());
    range = source();
    range.through_sequence = 9;
    MIRA_CHECK(!range.validate());
    range = source();
    range.source_revision = 0;
    MIRA_CHECK(!range.validate());
    return 0;
}
} // namespace

int main() {
    if (validates_independent_identity_and_source_range())
        return 1;
    if (validates_memory_work_owner_spec())
        return 1;
    if (enforces_batch_state_transitions())
        return 1;
    return rejects_invalid_ranges();
}
