#pragma once
#include "sentinel/ai/navigation.hpp"
#include "sentinel/ai/planner.hpp"
#include <array>
#include <string_view>

namespace relay {
using sentinel::physics::Vec;
enum class Goal { hold, a, b, c, all, dock };
enum class Phase { idle, travel, work, done, blocked };
constexpr std::array<std::string_view,6> goals{"原地待命","修复 A","修复 B","修复 C","恢复全站","返回充电"};
constexpr std::array<std::string_view,4> jobs{"修复 A","修复 B","修复 C","基地补能"};
constexpr std::array<std::string_view,5> phases{"待命","飞行","作业","完成","不可达"};
constexpr int dock=3;
struct Partner {
    Vec at{};
    Goal goal{};
    Phase phase{};
    int energy{2};
    unsigned expected{}, stalled{}, repairs{}, charges{}, plans{}, completed{};
    int elapsed{};
    std::array<Vec,4> sites{};
    sentinel::ai::Plan<int> plan{};
    std::size_t current{}, next{};
    sentinel::ai::Path route{};
    bool active{};
    bool busy() const { return phase==Phase::travel || phase==Phase::work; }
    int target() const { return busy()?plan.actions.at(current):-1; }
    int duration() const { return target()==dock?72:48; }
};
} // namespace relay
