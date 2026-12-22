#pragma once
#include "game.hpp"
#include "sentinel/ai/crowd.hpp"

namespace relay {
using ai::Solver;
constexpr std::array methods{Solver::exhaustive,Solver::indexed,Solver::parallel};
constexpr std::array method_keys{"all-pairs","grid","grid-parallel"};
struct Distribution { double median{},p95{},peak{}; };
Distribution distribution(std::vector<double> timings);
struct Trial {
    Distribution time;
    double mean_checks{};
    std::uint64_t checksum{};
};
struct Comparison {
    unsigned steps{};
    std::size_t population{},workers{};
    std::array<Trial,3> trials{};
    bool equal{};
};

// An isolated run over a snapshot of the edited map, with four paired
// delivery pads. Nothing written here is serialized into the source map.
class Traffic {
public:
    static constexpr float zone_radius=2.15f;
    static constexpr std::size_t limit=4096;
    explicit Traffic(const Map& map,std::size_t count=1024,std::uint32_t seed=7);
    void spawn(std::size_t count,std::uint32_t seed=7);
    bool move_pad(unsigned group,Vec point);
    bool avoid(std::optional<Vec> point);
    const auto& grid() const { return grid_; }
    const auto& fields() const { return fields_; }
    const auto& crowd() const { return *crowd_; }
    const auto& zone() const { return zone_; }
    std::size_t capacity() const { return std::min(limit,available_.size()); }
    std::size_t builds() const { return builds_; }
    Vec pad(unsigned i) const { return grid_.position(fields_.at(i).destination()); }
    ai::CrowdStep step(Solver method,sentinel::JobPool* pool=nullptr);
    Comparison compare(unsigned ticks,unsigned warmup,std::size_t workers,std::stop_token stop={}) const;
private:
    ai::NavGrid grid_;
    std::vector<int> available_;
    std::vector<ai::FlowField> fields_;
    std::vector<std::uint8_t> weights_;
    std::optional<Vec> zone_;
    std::optional<ai::Crowd> crowd_;
    std::size_t builds_{};
};
} // namespace relay
