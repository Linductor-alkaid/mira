#pragma once

#include <mira/event_store.hpp>

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace mira {

// Rebuildable projection of task execution evidence. This is intentionally
// separate from ConversationEntry: a conversation view is user-facing
// dialogue, while this view is the shared evidence source for memory
// recording/consolidation.
enum class BehaviorExperienceKind : std::uint8_t {
    Tool,
    Observation,
    Action,
    Verification,
    Settlement,
};

struct BehaviorExperienceEntry final {
    BehaviorExperienceKind kind = BehaviorExperienceKind::Observation;
    EventId source;
    SessionSequence session_sequence = 0;
    std::optional<TaskId> task;
    Timestamp recorded_at;
    std::string event_type;
    std::string summary;
};

// Rebuilds task/tool/observation/verification evidence from the canonical
// event store. No second event store or mutable cursor is introduced. A
// recognized event with an unreadable payload fails closed; unrelated events
// are ignored. `task` limits the projection without changing event order.
[[nodiscard]] Result<std::vector<BehaviorExperienceEntry>>
project_behavior_experience(std::span<const EventEnvelope> events,
                            std::optional<TaskId> task = std::nullopt);

[[nodiscard]] Result<std::vector<BehaviorExperienceEntry>>
build_behavior_experience(const IEventStore &store, SessionId session,
                           std::optional<TaskId> task = std::nullopt);

} // namespace mira
