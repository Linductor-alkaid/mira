#pragma once

#include <mira/model_contracts.hpp>

namespace mira {
class ModelGateway;
namespace outward_inbox {
[[nodiscard]] Result<std::string> preview(EventId id, std::string_view raw,
                                          std::optional<std::string_view> reminder = {});
[[nodiscard]] Result<void> fit(ModelRequest &request, const ModelGateway &gateway,
                               SessionId session);
} // namespace outward_inbox
} // namespace mira
