#pragma once

#include <mira/core_contracts.hpp>
#include <mira/digest.hpp>

#include <cstdint>
#include <string_view>

namespace mira::adapters::net {

// Offline preparation only: complete JSON tools/list array, no endpoint or execution authority.
[[nodiscard]] Result<Sha256Digest>
mcp_manifest_digest(std::string_view module, std::string_view signer, std::uint32_t max_concurrent,
                    std::uint64_t max_result_bytes, std::string_view document);

} // namespace mira::adapters::net
