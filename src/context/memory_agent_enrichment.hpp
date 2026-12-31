#pragma once
#include <mira/memory_agent.hpp>

namespace mira::memory_agent_detail {
[[nodiscard]] WallTimePoint speech_time(const JsonValue &message, const EventEnvelope &event);
[[nodiscard]] JsonValue social_line(const MemoryRecord &record, const MemoryScope &anchor,
                                    std::optional<EventId> input = {});
[[nodiscard]] Result<void> supply_prior_assertions(IMemory &memory, MemoryAgentInput &input,
                                                   const MemoryScope &owner, std::size_t budget,
                                                   const OperationContext &context,
                                                   std::vector<MemoryRecord> &edges);
void bind_episodes(const MemoryWorkBinding &binding, RuntimeId runtime, const MemoryScope &scope,
                   const MemoryAgentInput &input, std::vector<MemoryCandidate> &items);
} // namespace mira::memory_agent_detail
