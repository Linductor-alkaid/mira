#pragma once

#include <mira/core_contracts.hpp>
#include <mira/goal_calendar.hpp>
#include <mira/json.hpp>

#include <chrono>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace mira {

struct OperationContext;

// Core-facing seam for Mira's durable social commitments. The implementation
// belongs to the state/host layer; Core must not depend on SQLite or a second
// commitment store.
enum class CommitmentLifecycleState : std::uint8_t {
    Pending,
    Fulfilled,
    Cancelled,
    Expired,
    Erased,
};

struct GoalVersion final {
    std::string id;
    std::uint64_t revision = 0;
    // Advancing to the next occurrence does not change the plan revision.
    std::optional<std::int64_t> occurrence = {};
    void append_to(JsonValue::Object &) const;
    static std::optional<GoalVersion> parse(const JsonValue &);
    auto operator<=>(const GoalVersion &) const = default;
};

struct CommitmentSnapshot final {
    std::string id;
    std::uint64_t revision = 0;
    CommitmentLifecycleState state = CommitmentLifecycleState::Pending;
    std::string title;
    std::optional<WallTimePoint> due_at;
    std::optional<WallTimePoint> expires_at;
    bool recurring = false;
    std::optional<GoalCalendarRule> calendar = std::nullopt;
    bool autonomous = false;
};

[[nodiscard]] JsonValue commitment_json(const CommitmentSnapshot &commitment);

struct CommitmentAdjustment final {
    std::string id;
    std::uint64_t expected_revision = 0;
    std::optional<std::string> title;
    // An engaged outer optional means the field was supplied. The inner
    // optional distinguishes setting a timestamp from explicitly clearing it.
    std::optional<std::optional<WallTimePoint>> due_at;
    std::optional<std::optional<WallTimePoint>> expires_at;
    // Match the visible due instant; a null due_at skips just this occurrence.
    std::optional<WallTimePoint> occurrence_at = std::nullopt;
    // Internal schedule maintenance only, never supplied by the decision tool.
    std::optional<GoalCalendarRule> calendar_extension = std::nullopt;
};

struct CommitmentMutationReceipt final {
    CommitmentSnapshot commitment;
    EventId evidence;
};

struct CommitmentDueNotificationReceipt final {
    CommitmentSnapshot commitment;
    EventId evidence;
    WallTimePoint notified_at{};
    bool idempotent_replay = false;
};

class ICommitmentService {
  public:
    virtual ~ICommitmentService() = default;

    // The service owns authorization and durable state. Read operations must
    // not mutate the commitment or emit a side effect.
    [[nodiscard]] virtual Result<std::vector<CommitmentSnapshot>>
    list(const OperationContext &) const = 0;

    // Read-only, owner-bound archive. Historical rows cannot authorize work.
    [[nodiscard]] virtual Result<JsonValue>
    history(std::string_view, const OperationContext &, std::string_view = {}) const {
        Error error;
        error.code = ErrorCode::UnsupportedCapability;
        error.safe_message = "goal history is unavailable";
        return error;
    }

    // Check a bound task or final delivery, including the original recurring occurrence.
    [[nodiscard]] virtual Result<bool> current(const GoalVersion &,
                                               const OperationContext &) const = 0;

    // Returns only pending commitments whose due time has arrived at `cutoff`.
    // Discovery is read-only; it does not notify the decision role or create a task.
    [[nodiscard]] virtual Result<std::vector<CommitmentSnapshot>>
    due(WallTimePoint cutoff, const OperationContext &) const = 0;

    // Records one durable notification for the current due instant. Repeating the
    // same commitment/due instant is an idempotent replay, not a second wake-up.
    [[nodiscard]] virtual Result<CommitmentDueNotificationReceipt>
    notify_due(std::string id, std::uint64_t expected_revision, WallTimePoint due_at,
               EventId evidence, WallTimePoint notified_at, const OperationContext &) = 0;

    // `evidence` is allocated by the caller and must be durably associated by
    // the implementation with the successful state change before returning.
    [[nodiscard]] virtual Result<CommitmentMutationReceipt>
    create(std::string title, std::optional<WallTimePoint> due_at,
           std::optional<std::chrono::milliseconds> interval, EventId evidence,
           const OperationContext &, std::optional<GoalCalendarRule> calendar = std::nullopt,
           bool autonomous = false) = 0;

    [[nodiscard]] virtual Result<CommitmentMutationReceipt>
    adjust(const CommitmentAdjustment &, EventId evidence, const OperationContext &) = 0;

    [[nodiscard]] virtual Result<CommitmentMutationReceipt>
    settle(std::string id, std::uint64_t expected_revision,
           CommitmentLifecycleState state, EventId evidence,
           const OperationContext &) = 0;
};

} // namespace mira
