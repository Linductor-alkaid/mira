#pragma once

#include <mira/model_contracts.hpp>

#include <functional>

namespace mira {
class ModelGateway;
namespace outward_inbox {
[[nodiscard]] Result<std::string> preview(EventId id, std::string_view raw,
                                          std::optional<std::string_view> reminder = {});
// Strip display bodies from the checkpoint copy; supply the original reader to restore them.
[[nodiscard]] Result<void>
checkpoint_inputs(std::vector<ModelInputItem> &history,
                  const std::function<Result<std::string>(EventId)> &read_input = {});
[[nodiscard]] Result<void> fit(ModelRequest &request, const ModelGateway &gateway,
                               SessionId session);
} // namespace outward_inbox
} // namespace mira
