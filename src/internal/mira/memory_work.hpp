#pragma once

#include <mira/agent_role.hpp>
#include <mira/core_contracts.hpp>
#include <mira/digest.hpp>
#include <mira/memory_contracts.hpp>

#include <algorithm>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace mira {

// A memory work batch is an internal maintenance unit. It is deliberately not
// a conversation, a business TaskId, or a recipient in the role message graph.
// The source partition remains opaque here: its canonical storage mapping is a
// later integration decision, while the identity and range semantics are fixed.
enum class MemoryWorkBoundary : std::uint8_t {
    Complete,
    ClosedPrefix,
};

// The long-lived owner contract for Mira's memory maintenance. This is not a
// conversation/session visible to callers: source_partition identifies the
// canonical event partition that a future coordinator will scan. The explicit
// scope and constraint snapshots prevent a processor from widening admission
// from model output or a business TaskId.
struct MemoryWorkSpec final {
    SchemaVersion schema_version{1, 0};
    MemoryWorkId work_id;
    SessionId source_partition;
    std::uint64_t work_epoch = 0;
    AgentRole role = AgentRole::Memory;
    std::string purpose;
    std::vector<MemoryScope> scopes;
    std::vector<std::string> constraints;
    std::vector<std::string> labels;

    [[nodiscard]] Result<void> validate() const {
        if (work_id.is_nil())
            return memory_work_spec_error("memory work id is nil");
        if (source_partition.is_nil())
            return memory_work_spec_error("memory source partition is nil");
        if (work_epoch == 0)
            return memory_work_spec_error("memory work epoch is zero");
        if (schema_version.major != 1)
            return memory_work_spec_error("unsupported memory work schema version");
        if (role != AgentRole::Memory)
            return memory_work_spec_error("memory work role is not Memory");
        if (purpose.empty())
            return memory_work_spec_error("memory work purpose is empty");
        if (scopes.empty())
            return memory_work_spec_error("memory work scope allowlist is empty");
        return {};
    }

  private:
    [[nodiscard]] static Error memory_work_spec_error(const char *message) {
        Error error;
        error.code = ErrorCode::InvalidArgument;
        error.domain = "mira.memory.work";
        error.safe_message = message;
        return error;
    }
};

enum class MemoryWorkBatchState : std::uint8_t {
    Eligible,
    Claimed,
    SnapshotCaptured,
    Recording,
    ProposalValidated,
    MemoryCommitted,
    ContextCheckpointed,
    CursorAdvanced,
    Released,
    PendingRetry,
    Blocked,
    Rejected,
};

[[nodiscard]] inline bool valid_memory_work_transition(MemoryWorkBatchState from,
                                                        MemoryWorkBatchState to) noexcept {
    if (from == to && (from == MemoryWorkBatchState::PendingRetry ||
                       from == MemoryWorkBatchState::Blocked ||
                       from == MemoryWorkBatchState::Rejected))
        return true;

    switch (from) {
    case MemoryWorkBatchState::Eligible:
        return to == MemoryWorkBatchState::Claimed || to == MemoryWorkBatchState::Rejected;
    case MemoryWorkBatchState::Claimed:
        return to == MemoryWorkBatchState::SnapshotCaptured ||
               to == MemoryWorkBatchState::PendingRetry || to == MemoryWorkBatchState::Blocked ||
               to == MemoryWorkBatchState::Rejected;
    case MemoryWorkBatchState::SnapshotCaptured:
        return to == MemoryWorkBatchState::Recording || to == MemoryWorkBatchState::PendingRetry ||
               to == MemoryWorkBatchState::Blocked || to == MemoryWorkBatchState::Rejected;
    case MemoryWorkBatchState::Recording:
        return to == MemoryWorkBatchState::ProposalValidated ||
               to == MemoryWorkBatchState::PendingRetry || to == MemoryWorkBatchState::Blocked ||
               to == MemoryWorkBatchState::Rejected;
    case MemoryWorkBatchState::ProposalValidated:
        return to == MemoryWorkBatchState::MemoryCommitted ||
               to == MemoryWorkBatchState::PendingRetry || to == MemoryWorkBatchState::Blocked ||
               to == MemoryWorkBatchState::Rejected;
    case MemoryWorkBatchState::MemoryCommitted:
        return to == MemoryWorkBatchState::ContextCheckpointed ||
               to == MemoryWorkBatchState::CursorAdvanced || to == MemoryWorkBatchState::PendingRetry ||
               to == MemoryWorkBatchState::Blocked;
    case MemoryWorkBatchState::ContextCheckpointed:
        return to == MemoryWorkBatchState::CursorAdvanced ||
               to == MemoryWorkBatchState::PendingRetry || to == MemoryWorkBatchState::Blocked;
    case MemoryWorkBatchState::CursorAdvanced:
        return to == MemoryWorkBatchState::Released;
    case MemoryWorkBatchState::Released:
        return false;
    case MemoryWorkBatchState::PendingRetry:
        return to == MemoryWorkBatchState::Claimed || to == MemoryWorkBatchState::Blocked ||
               to == MemoryWorkBatchState::Rejected;
    case MemoryWorkBatchState::Blocked:
        return to == MemoryWorkBatchState::Claimed || to == MemoryWorkBatchState::Rejected;
    case MemoryWorkBatchState::Rejected:
        return false;
    }
    return false;
}

[[nodiscard]] inline std::string memory_work_batch_state_name(MemoryWorkBatchState state) {
    switch (state) {
    case MemoryWorkBatchState::Eligible:
        return "Eligible";
    case MemoryWorkBatchState::Claimed:
        return "Claimed";
    case MemoryWorkBatchState::SnapshotCaptured:
        return "SnapshotCaptured";
    case MemoryWorkBatchState::Recording:
        return "Recording";
    case MemoryWorkBatchState::ProposalValidated:
        return "ProposalValidated";
    case MemoryWorkBatchState::MemoryCommitted:
        return "MemoryCommitted";
    case MemoryWorkBatchState::ContextCheckpointed:
        return "ContextCheckpointed";
    case MemoryWorkBatchState::CursorAdvanced:
        return "CursorAdvanced";
    case MemoryWorkBatchState::Released:
        return "Released";
    case MemoryWorkBatchState::PendingRetry:
        return "PendingRetry";
    case MemoryWorkBatchState::Blocked:
        return "Blocked";
    case MemoryWorkBatchState::Rejected:
        return "Rejected";
    }
    return "Unknown";
}

struct MemoryWorkSourceRange final {
    // Opaque until the event-store integration selects the canonical partition.
    std::string partition;
    std::uint64_t from_sequence = 0;
    std::uint64_t through_sequence = 0;
    // Changes when the source range is rebuilt or otherwise changes under the
    // same sequence coordinates. It is part of idempotency identity.
    std::uint64_t source_revision = 0;
    Timestamp first_event_at{};
    Timestamp last_event_at{};

    [[nodiscard]] Result<void> validate() const {
        if (partition.empty())
            return memory_work_error("memory source partition is empty");
        if (from_sequence == 0 || through_sequence < from_sequence)
            return memory_work_error("memory source sequence range is invalid");
        if (source_revision == 0)
            return memory_work_error("memory source revision is missing");
        if (last_event_at.wall < first_event_at.wall)
            return memory_work_error("memory source event time range is reversed");
        return {};
    }

  private:
    [[nodiscard]] static Error memory_work_error(const char *message) {
        Error error;
        error.code = ErrorCode::InvalidArgument;
        error.domain = "mira.memory.work";
        error.safe_message = message;
        return error;
    }
};

struct MemoryWorkBatch final {
    SchemaVersion schema_version{1, 0};
    MemoryWorkId work_id;
    std::uint64_t work_epoch = 0;
    MemoryWorkSourceRange source;
    MemoryWorkBoundary boundary = MemoryWorkBoundary::Complete;
    MemoryWorkBatchState state = MemoryWorkBatchState::Eligible;

    [[nodiscard]] Result<void> validate() const {
        if (work_id.is_nil())
            return memory_work_error("memory work id is nil");
        if (work_epoch == 0)
            return memory_work_error("memory work epoch is zero");
        if (schema_version.major != 1)
            return memory_work_error("unsupported memory work schema version");
        return source.validate();
    }

    [[nodiscard]] bool can_transition_to(MemoryWorkBatchState next) const noexcept {
        return valid_memory_work_transition(state, next);
    }

  private:
    [[nodiscard]] static Error memory_work_error(const char *message) {
        Error error;
        error.code = ErrorCode::InvalidArgument;
        error.domain = "mira.memory.work";
        error.safe_message = message;
        return error;
    }
};

// Deterministic identity for the same source range and revision. This is an
// idempotency key, not a replacement for the persisted work epoch.
[[nodiscard]] inline MemoryWorkId memory_work_id_from_source(const MemoryWorkSourceRange &source) {
    const auto seed = std::string("mira.memory.work.v1|") + source.partition + "|" +
                      std::to_string(source.from_sequence) + "|" +
                      std::to_string(source.through_sequence) + "|" +
                      std::to_string(source.source_revision);
    const auto digest = digest_string(seed);
    Id128::Bytes bytes{};
    std::copy_n(digest.bytes.begin(), bytes.size(), bytes.begin());
    return MemoryWorkId{Id128{bytes}};
}

} // namespace mira
