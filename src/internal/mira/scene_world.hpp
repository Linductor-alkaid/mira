#pragma once

#include <mira/world_state.hpp>

namespace mira::perception {

// A request-local projection for a previously admitted scene. It cannot
// refresh a session's foreground or create durable targeting authority.
[[nodiscard]] Result<WorldState> project_scene(const Observation &observation);

} // namespace mira::perception
