#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace mira {

struct Sha256Digest final {
    std::array<std::uint8_t, 32> bytes{};
    friend constexpr bool operator==(const Sha256Digest &, const Sha256Digest &) noexcept = default;
    [[nodiscard]] std::string to_string() const;
};

// Parses 64 lowercase-or-uppercase hex characters; nullopt on any other input.
[[nodiscard]] std::optional<Sha256Digest> digest_from_hex(std::string_view text) noexcept;

[[nodiscard]] Sha256Digest digest_bytes(std::span<const std::byte> bytes) noexcept;
[[nodiscard]] inline Sha256Digest digest_string(std::string_view value) noexcept {
    return digest_bytes(std::as_bytes(std::span(value.data(), value.size())));
}

} // namespace mira
