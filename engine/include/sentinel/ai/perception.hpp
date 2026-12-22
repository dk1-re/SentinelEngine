#pragma once

#include "sentinel/physics/space.hpp"

namespace sentinel::ai {
using physics::Vec;
using Step = std::uint64_t;
struct Senses {
    float range{5.3f}, half_angle{0.54f}, wall_gain{0.45f};
    unsigned confirmation{32};
    Step retain{300}, recall{60};
    bool operator==(const Senses&) const = default;
};
struct Sound {
    Vec at{};
    float range{};
};
enum class Source { visual, sound };
struct Observation {
    Source source{};
    Vec at{}, motion{}; // motion in metres per simulation step
    Step tick{};
    float strength{};
};

struct Memory {
    bool visible{}, heard{};
    unsigned evidence{};
    std::optional<Observation> sight, noise;
    [[nodiscard]] std::optional<Observation> report(Step now) const;
};

[[nodiscard]] bool can_see(const physics::Space& world, const Senses& senses,
                           Vec eye, Vec forward, Vec point);
// Called once per simulation step. A sound is an impulse, not a continuously
// reissued command. Audio and visual memory have separate clocks.
void observe(Memory& memory, const physics::Space& world, const Senses& senses,
             Step now, Vec eye, Vec forward, std::optional<Vec> subject, std::span<const Sound> sounds);
} // namespace sentinel::ai
