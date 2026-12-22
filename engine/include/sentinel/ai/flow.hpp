#pragma once
#include "sentinel/ai/navigation.hpp"

namespace sentinel::ai {
// Reverse shortest-path tree. Weight is paid when ENTERING a cell in
// forward motion. A snapshot token prevents reuse after geometry changes.
class FlowField {
public:
    FlowField(const NavGrid& grid,int destination,std::span<const std::uint8_t> weights={});
    bool matches(const NavGrid& grid) const { return token_==grid.identity_; }
    int destination() const { return goal_; }
    std::size_t reached() const { return reached_; }
    int cost(int id) const;
    int next(int id) const;
    std::vector<Vec> trace(const NavGrid& grid,int from) const;
private:
    struct Route { int cost{-1},next{-1}; };
    std::shared_ptr<const int> token_;
    int goal_;
    std::size_t reached_{};
    std::vector<Route> routes_;
};
} // namespace sentinel::ai
