#pragma once

#include <mira/model_contracts.hpp>

#include <functional>

namespace mira {
class ModelGateway;
namespace outward_inbox {
[[nodiscard]] Result<std::string> preview(EventId id, std::string_view raw,
                                          std::optional<std::string_view> reminder = {});
// Strip bodies from a checkpoint copy, or supply original readers to restore a
// checkpoint or refresh settled live history after erasure.
[[nodiscard]] Result<void>
checkpoint_inputs(std::vector<ModelInputItem> &history,
                  const std::function<Result<std::string>(EventId)> &read_input = {},
                  const std::function<Result<std::string>(OperationId)> &read_publication = {});
[[nodiscard]] Result<void> fit(ModelRequest &request, const ModelGateway &gateway,
                               SessionId session);
} // namespace outward_inbox
} // namespace mira
