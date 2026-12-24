#pragma once

#include <cstdint>
#include <string>

namespace mira {

// Mira roles share the same loop implementation but never share a working
// context. This enum is runtime identity, not a routing policy and not a
// permission grant.
enum class AgentRole : std::uint8_t {
    Outward,
    Decision,
    Task,
    Memory,
};

[[nodiscard]] std::string agent_role_name(AgentRole role);

} // namespace mira
