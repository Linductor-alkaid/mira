#pragma once

#include <mira/environment.hpp>
#include <mira/interaction_coordinator.hpp>
#include <mira/memory_agent.hpp>

namespace mira::host_detail {

[[nodiscard]] Result<MemoryAgentResult> await_memory_job(const InteractionCoordinator &,
                                                         const PrincipalContext &,
                                                         const OperationContext &, MemoryAgentMode);

} // namespace mira::host_detail
