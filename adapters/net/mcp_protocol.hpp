#pragma once
#include <mira/adapters/net/mcp_client_session.hpp>

namespace mira::adapters::net::mcp {
inline constexpr auto protocol = "2025-11-25";
Error failure(ErrorCode code, const char *message);
Error invalid();
// A response may be interleaved with ignorable notifications.
bool accept(std::string_view data, std::string_view id, std::optional<JsonValue> &reply);
Result<JsonValue> finish(std::optional<JsonValue> reply);
} // namespace mira::adapters::net::mcp
