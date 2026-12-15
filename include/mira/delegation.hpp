#pragma once

#include <mira/core_contracts.hpp>

namespace mira {

enum class DelegationChoice : std::uint8_t { Accept, Decline, Counter };

// Original settlement only. A reference is neither an execution grant nor
// evidence of current status, and remains stable after correction or erasure.
struct DelegationOutcome final {
    DelegationChoice choice;
    std::optional<Id128> obligation;
    bool recurring = false;
    friend bool operator==(const DelegationOutcome &, const DelegationOutcome &) = default;
};

} // namespace mira
