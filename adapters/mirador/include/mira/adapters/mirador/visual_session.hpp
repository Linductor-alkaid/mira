#pragma once

#include <mirador/continuous_perception.hpp>
#include <mirador/perception_session.hpp>
#include <optional>

namespace mira::perception {
// Build-tree integration boundary. Only the source's serial owner may advance
// this state. Other readers receive snapshots, never mutable cache handles.
class VisualSession final {
  public:
    [[nodiscard]] static mirador::Result<VisualSession>
    create(mirador::PerceptionSessionOptions options,
           std::optional<mirador::ContinuousPerceptionOptions> continuous = {});

    [[nodiscard]] mirador::Result<void> reset_source();
    [[nodiscard]] mirador::PerceptionSession &compute() { return compute_; }
    [[nodiscard]] mirador::ContinuousPerception *continuous() {
        return continuous_ ? &*continuous_ : nullptr;
    }

  private:
    VisualSession(mirador::PerceptionSession compute,
                  std::optional<mirador::ContinuousPerception> continuous);
    mirador::PerceptionSession compute_;
    std::optional<mirador::ContinuousPerception> continuous_;
};
} // namespace mira::perception
