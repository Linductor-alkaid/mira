#include "support/test.hpp"
#include <mira/memory_work.hpp>

namespace {
using namespace mira;

MemoryWorkSourceRange source() {
    MemoryWorkSourceRange value;
    value.runtime_id = RuntimeId::generate();
    value.session_id = SessionId::generate();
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
    changed = range;
    changed.task_id = TaskId::generate();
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

int validates_multiple_canonical_source_ranges() {
    const auto first = source();
    auto second = first;
    second.task_id = TaskId::generate();
    second.from_sequence = 19;
    second.through_sequence = 24;
    second.source_revision = 4;

    std::vector<MemoryWorkSourceRange> sources{first, second};
    const auto id = memory_work_id_from_sources(sources);
    std::reverse(sources.begin(), sources.end());
    MIRA_CHECK(id == memory_work_id_from_sources(sources));

    MemoryWorkSpec spec;
    spec.work_id = id;
    spec.source_ranges = {first, second};
    spec.work_epoch = 1;
    spec.purpose = "memory-consolidation";
    spec.scopes.push_back(MemoryScope{MemoryScopeKind::Agent, "mira", std::nullopt});
    spec.constraints.push_back("do not widen source scope");
    MIRA_CHECK(spec.validate());

    auto unsorted = spec;
    unsorted.source_ranges = {second, first};
    MIRA_CHECK(!unsorted.validate());

    auto overlapping = spec;
    auto third = first;
    third.from_sequence = 15;
    third.through_sequence = 22;
    overlapping.source_ranges = {first, third};
    MIRA_CHECK(!overlapping.validate());
    return 0;
}

int validates_memory_work_owner_spec() {
    MemoryWorkSpec spec;
    spec.work_id = MemoryWorkId::generate();
    spec.source_ranges.push_back(source());
    spec.work_epoch = 1;
    spec.purpose = "memory-consolidation";
    spec.scopes.push_back(MemoryScope{MemoryScopeKind::Agent, "mira", std::nullopt});
    MIRA_CHECK(spec.validate());

    auto invalid = spec;
    invalid.scopes.clear();
    MIRA_CHECK(!invalid.validate());
    invalid = spec;
    invalid.source_ranges.clear();
    MIRA_CHECK(!invalid.validate());
    return 0;
}

int rejects_invalid_source_ranges() {
    auto range = source();
    range.runtime_id = RuntimeId{};
    MIRA_CHECK(!range.validate());
    range = source();
    range.session_id = SessionId{};
    MIRA_CHECK(!range.validate());
    range = source();
    range.task_id = TaskId{};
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
    MIRA_CHECK(memory_work_id_from_sources(std::vector<MemoryWorkSourceRange>{}).is_nil());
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

} // namespace

int main() {
    if (validates_independent_identity_and_source_range())
        return 1;
    if (validates_multiple_canonical_source_ranges())
        return 1;
    if (validates_memory_work_owner_spec())
        return 1;
    if (rejects_invalid_source_ranges())
        return 1;
    return enforces_batch_state_transitions();
}
