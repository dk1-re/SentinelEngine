#pragma once

#include "sentinel/runtime/scene.hpp"

#include <array>
#include <deque>

namespace patrol {

using sentinel::Entity;

struct Point {
    int x{}, y{};
    friend constexpr bool operator==(Point, Point) = default;
};

constexpr int width = 920;
constexpr int height = 560;
constexpr int scan_ticks = 120;
using Route = std::array<Point, 6>;
inline constexpr std::array<Route, 4> routes{{
    {{{108, 88}, {322, 88}, {382, 148}, {382, 216}, {108, 216}, {76, 184}}},
    {{{566, 80}, {808, 80}, {844, 116}, {844, 208}, {566, 208}, {534, 176}}},
    {{{132, 336}, {336, 336}, {390, 390}, {390, 472}, {80, 472}, {80, 388}}},
    {{{570, 350}, {772, 350}, {836, 414}, {836, 472}, {534, 472}, {534, 386}}}
}};
constexpr auto unit_count = routes.size();

enum class Mode { patrol, respond, scan, returning };
struct Position { Point at; };
struct Travel {
    Point from, to;
    int duration{}, elapsed{};
};
struct Unit {
    std::size_t id{}, next{};
    Mode mode{Mode::patrol};
    int remaining{};
};
struct Beacon { std::size_t responder; };

enum class Action { startup, waypoint, signal, arrived, resumed, replaced };
struct Record {
    std::uint64_t tick;
    Action action;
    std::size_t unit;
    Point at;
};
using Journal = std::deque<Record>;

class Sandbox {
public:
    explicit Sandbox(bool profile = false);
    void signal(Point point);
    void step() { scene_.step(); }
    sentinel::FramePlan advance(std::chrono::nanoseconds dt) { return scene_.advance(dt); }

    [[nodiscard]] const sentinel::Registry& entities() const { return scene_.world().entities; }
    [[nodiscard]] const sentinel::RuntimeStats& stats() const { return scene_.stats(); }
    [[nodiscard]] auto timings() const { return scene_.timings(); }
    [[nodiscard]] const Journal& journal() const { return journal_; }
    [[nodiscard]] const auto& guards() const { return guards_; }
    [[nodiscard]] Entity beacon() const { return beacon_; }
    [[nodiscard]] std::uint64_t checksum() const;

private:
    Journal journal_;
    std::array<Entity, unit_count> guards_{};
    Entity beacon_{};
    // Destroy systems before the state they borrow.
    sentinel::Scene scene_;
};

} // namespace patrol
