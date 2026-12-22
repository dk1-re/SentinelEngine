#pragma once

#include "sentinel/physics/space.hpp"

#include <limits>
#include <memory>

namespace sentinel::ai {
using physics::Vec;

enum class PathState { found, invalid_start, invalid_goal, disconnected, budget };
struct Path {
    PathState state{PathState::disconnected};
    std::vector<Vec> points; // World-space polyline including exact start and goal.
    std::uint64_t revision{};
    int cost{};              // Grid cost before smoothing. Cardinal 10, diagonal 14.
    std::size_t expanded{}, raw_points{};
    explicit operator bool() const { return state==PathState::found; }
};

class FlowField;
// A self-contained snapshot of static geometry. Queries use only local scratch.
class NavGrid {
public:
    NavGrid(const physics::Space& space, physics::Box bounds, float cell_size, float radius);
    void rebuild(const physics::Space& space);
    [[nodiscard]] Path find(Vec from, Vec to,
        std::size_t budget=std::numeric_limits<std::size_t>::max()) const;
    // Project a tactical target onto the start's connected component. Strict
    // find() never silently moves a blocked goal or routes through a closed gate.
    [[nodiscard]] std::optional<Vec> project(Vec from, Vec target) const;
    [[nodiscard]] bool clear(Vec from, Vec to) const;
    [[nodiscard]] std::uint64_t revision() const { return revision_; }
    [[nodiscard]] int width() const { return width_; }
    [[nodiscard]] int height() const { return height_; }
    [[nodiscard]] std::size_t walkable() const { return free_count_; }
    [[nodiscard]] float radius() const { return radius_; }
    [[nodiscard]] float cell_size() const { return step_; }
    [[nodiscard]] physics::Box bounds() const { return bounds_; }
    [[nodiscard]] const physics::Space& space() const { return space_; }
    // Cell queries never clamp out-of-bounds positions onto an edge.
    [[nodiscard]] int cell(Vec at) const;
    [[nodiscard]] int attach(Vec at) const { return anchor(at); }
    [[nodiscard]] Vec position(int cell) const;
    [[nodiscard]] int island(int cell) const;
private:
    friend class FlowField;
    friend class Crowd;
    std::shared_ptr<const int> identity_=std::make_shared<const int>(0);
    struct Cell { int component{-1}; std::uint8_t edges{}; };
    [[nodiscard]] Vec center(int id) const;
    [[nodiscard]] int anchor(Vec at) const;
    [[nodiscard]] bool valid(Vec at) const;
    [[nodiscard]] int neighbor(int id, int dir) const;
    void bake();
    physics::Space space_;
    physics::Box bounds_;
    float step_, radius_;
    int width_{}, height_{};
    std::size_t free_count_{};
    std::uint64_t revision_{1};
    std::vector<Cell> cells_;
};
} // namespace sentinel::ai
