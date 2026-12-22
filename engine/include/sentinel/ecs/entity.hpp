#pragma once

#include <cstdint>
#include <limits>

namespace sentinel {

// Slot alone is not an identity. A recycled slot and an unrelated scene must
// both reject handles left behind by an earlier simulation.
struct Entity {
    static constexpr auto invalid = std::numeric_limits<std::uint32_t>::max();
    std::uint32_t index{invalid};
    std::uint32_t generation{};
    std::uint64_t world{};

    friend constexpr bool operator==(Entity, Entity) = default;
};

} // namespace sentinel
