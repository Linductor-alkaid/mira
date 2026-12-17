#pragma once

namespace mira::testing {
// Offline signature over the two-page /managed listing, created with a throwaway
// key. No private key or signing step is needed at discovery or in CI.
inline constexpr char listing_public_key[] = "166yT4luAWRCWbtMZw1mZS09IQV/jyd0h/neKX4+v54=";
inline constexpr char listing_signature[] =
    "c2EisOJPgYYx4LzC09Zdc16edxKkdlSMW9czIhqDOAwl5qrMHXXiW84nanFqHYI336m0AB1TCm+RkZLUX01rAQ==";
} // namespace mira::testing
