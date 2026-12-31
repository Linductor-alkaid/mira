#pragma once

#include <mira/memory_agent.hpp>

namespace mira::memory_agent_detail {
// Bind native observations and cited methods before the ordinary Record page freezes.
void bind_task_knowledge(const MemoryWorkBinding &binding, RuntimeId runtime,
                         const MemoryScope &scope, std::span<const EventEnvelope> events,
                         std::vector<MemoryCandidate> &items);
} // namespace mira::memory_agent_detail
