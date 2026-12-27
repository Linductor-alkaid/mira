#pragma once

#include <mira/core_contracts.hpp>
#include <mira/digest.hpp>
#include <mira/memory_contracts.hpp>

#include <algorithm>
#include <compare>
#include <cstdint>
#include <span>
#include <optional>
#include <string>
#include <string_view>
#include <tuple>
#include <vector>

namespace mira {

// A memory work batch is an internal maintenance unit. It is deliberately not
// a conversation, a business TaskId, or a recipient in the role message graph.
// Source ranges are explicit below; this batch type still represents one
// closed range selected by a future coordinator.
enum class MemoryWorkBoundary : std::uint8_t {
    Complete,
    ClosedPrefix,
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
    // This selector maps directly to the event store's read boundary. The
    // optional task is an exact event filter; null means the whole session.
    RuntimeId runtime_id;
    SessionId session_id;
    std::optional<TaskId> task_id;
    std::uint64_t from_sequence = 0;
    std::uint64_t through_sequence = 0;
    // Changes when the source range is rebuilt or otherwise changes under the
    // same sequence coordinates. It is part of idempotency identity.
    std::uint64_t source_revision = 0;
    Timestamp first_event_at{};
    Timestamp last_event_at{};

    [[nodiscard]] Result<void> validate() const {
        if (runtime_id.is_nil())
            return memory_work_error("memory source runtime is nil");
        if (session_id.is_nil())
            return memory_work_error("memory source session is nil");
        if (task_id && task_id->is_nil())
            return memory_work_error("memory source task is nil");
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

[[nodiscard]] inline bool memory_work_source_selector_equal(const MemoryWorkSourceRange &lhs,
                                                            const MemoryWorkSourceRange &rhs) noexcept {
    return lhs.runtime_id == rhs.runtime_id && lhs.session_id == rhs.session_id &&
           lhs.task_id == rhs.task_id;
}

[[nodiscard]] inline bool memory_work_source_identity_less(const MemoryWorkSourceRange &lhs,
                                                           const MemoryWorkSourceRange &rhs) noexcept {
    return std::tie(lhs.runtime_id, lhs.session_id, lhs.task_id, lhs.from_sequence,
                    lhs.through_sequence, lhs.source_revision) <
           std::tie(rhs.runtime_id, rhs.session_id, rhs.task_id, rhs.from_sequence,
                    rhs.through_sequence, rhs.source_revision);
}

[[nodiscard]] inline std::string memory_work_source_range_key(
    const MemoryWorkSourceRange &source) {
    return source.runtime_id.to_string() + ":" + source.session_id.to_string() + ":" +
           (source.task_id ? source.task_id->to_string() : std::string{"*"}) + ":" +
           std::to_string(source.from_sequence) + ":" + std::to_string(source.through_sequence) +
           ":" + std::to_string(source.source_revision);
}

[[nodiscard]] inline bool memory_work_source_range_equal(
    const MemoryWorkSourceRange &lhs, const MemoryWorkSourceRange &rhs) noexcept {
    return memory_work_source_range_key(lhs) == memory_work_source_range_key(rhs) &&
           lhs.first_event_at.wall == rhs.first_event_at.wall &&
           lhs.last_event_at.wall == rhs.last_event_at.wall;
}

// The long-lived owner contract for Mira's memory maintenance. This is not
// a conversation/session visible to callers: source_ranges is the explicit
// allowlist of event ranges that a future coordinator may scan. A range names
// one runtime/session and may narrow the read to one task; it never invents a
// parent task or a second event store. The explicit scope and constraint
// snapshots prevent a processor from widening admission from model output.
struct MemoryWorkSpec final {
    SchemaVersion schema_version{1, 0};
    MemoryWorkId work_id;
    std::vector<MemoryWorkSourceRange> source_ranges;
    std::uint64_t work_epoch = 0;
    std::string purpose;
    std::vector<MemoryScope> scopes;
    std::vector<std::string> constraints;
    std::vector<std::string> labels;

    [[nodiscard]] Result<void> validate() const {
        if (work_id.is_nil())
            return memory_work_spec_error("memory work id is nil");
        if (source_ranges.empty())
            return memory_work_spec_error("memory source range allowlist is empty");
        if (work_epoch == 0)
            return memory_work_spec_error("memory work epoch is zero");
        if (schema_version.major != 1)
            return memory_work_spec_error("unsupported memory work schema version");
        if (purpose.empty())
            return memory_work_spec_error("memory work purpose is empty");
        if (scopes.empty())
            return memory_work_spec_error("memory work scope allowlist is empty");
        for (const auto &source : source_ranges) {
            if (auto valid = source.validate(); !valid)
                return valid.error();
        }
        for (std::size_t index = 1; index < source_ranges.size(); ++index) {
            const auto &previous = source_ranges[index - 1];
            const auto &current = source_ranges[index];
            if (!memory_work_source_identity_less(previous, current))
                return memory_work_spec_error("memory source ranges are not canonically sorted");
            if (memory_work_source_selector_equal(previous, current) &&
                current.from_sequence <= previous.through_sequence)
                return memory_work_spec_error("memory source ranges overlap");
        }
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

// Deterministic identity for the same canonically authorized source set. The
// identity is order-independent so persistence cannot create a second work by
// merely serializing the allowlist in another order. It is an idempotency key,
// not a replacement for the persisted work epoch.
[[nodiscard]] inline MemoryWorkId memory_work_id_from_sources(
    std::span<const MemoryWorkSourceRange> sources) {
    if (sources.empty())
        return MemoryWorkId{};

    std::vector<MemoryWorkSourceRange> ordered(sources.begin(), sources.end());
    std::sort(ordered.begin(), ordered.end(), memory_work_source_identity_less);
    std::string seed = "mira.memory.work.v2|" + std::to_string(ordered.size());
    for (const auto &source : ordered) {
        seed += "|" + source.runtime_id.to_string() + "|" + source.session_id.to_string();
        seed += "|" + (source.task_id ? source.task_id->to_string() : std::string("none"));
        seed += "|" + std::to_string(source.from_sequence) + "|" +
                std::to_string(source.through_sequence) + "|" +
                std::to_string(source.source_revision);
    }
    const auto digest = digest_string(seed);
    Id128::Bytes bytes{};
    std::copy_n(digest.bytes.begin(), bytes.size(), bytes.begin());
    return MemoryWorkId{Id128{bytes}};
}

[[nodiscard]] inline MemoryWorkId memory_work_id_from_source(const MemoryWorkSourceRange &source) {
    return memory_work_id_from_sources(std::span<const MemoryWorkSourceRange>(&source, 1));
}

} // namespace mira
