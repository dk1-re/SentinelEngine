#pragma once

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <stdexcept>

namespace sentinel {

struct FramePlan {
    std::uint32_t steps{};
    std::uint64_t dropped{};
    double alpha{}; // Fraction of the next tick available for interpolation.
};

class FixedClock {
public:
    explicit FixedClock(std::uint32_t hz = 60, std::uint32_t max_steps = 8)
        : hz_(hz), limit_(max_steps) {
        if (hz == 0 || hz > 1'000'000 || max_steps == 0) {
            throw std::invalid_argument("invalid clock configuration");
        }
    }

    [[nodiscard]] std::uint32_t hz() const noexcept { return hz_; }

    // Keep phase in nanoseconds * Hz. Storing floor(1e9 / 60) as the step
    // duration would slowly introduce extra ticks. Split large deltas first.
    [[nodiscard]] FramePlan consume(std::chrono::nanoseconds elapsed) {
        if (elapsed.count() < 0) throw std::invalid_argument("negative frame duration");
        constexpr std::uint64_t scale = 1'000'000'000;
        const auto ns = static_cast<std::uint64_t>(elapsed.count());
        const auto scaled = remainder_ + (ns % scale) * hz_;
        const auto whole = (ns / scale) * hz_ + scaled / scale;
        remainder_ = scaled % scale;
        const auto steps = std::min<std::uint64_t>(whole, limit_);
        return {static_cast<std::uint32_t>(steps), whole - steps,
                static_cast<double>(remainder_) / scale};
    }

private:
    std::uint32_t hz_;
    std::uint32_t limit_;
    std::uint64_t remainder_{};
};

} // namespace sentinel
