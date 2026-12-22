#include "sentinel/ai/flow.hpp"
#include <algorithm>
#include <functional>
#include <queue>
#include <stdexcept>

namespace sentinel::ai {
FlowField::FlowField(const NavGrid& grid,int destination,std::span<const std::uint8_t> weights)
    :token_(grid.identity_),goal_(destination),routes_(grid.cells_.size()) {
    if (grid.island(goal_)<1) throw std::invalid_argument("unwalkable destination");
    if (!weights.empty() && (weights.size()!=routes_.size() ||
        std::any_of(weights.begin(),weights.end(),[](auto w){return !w || w>16;})))
        throw std::invalid_argument("expected a weight in [1,16] for every navigation cell");
    using Pair=std::pair<int,int>;
    std::priority_queue<Pair,std::vector<Pair>,std::greater<>> open;
    routes_[goal_]={0,goal_};
    open.emplace(0,goal_);
    while (!open.empty()) {
        const auto [cost_so_far,id]=open.top();
        open.pop();
        if (routes_[id].cost!=cost_so_far) continue;
        ++reached_;
        const auto multiplier=weights.empty()?1:int(weights[id]);
        for (int d=0;d<8;++d) {
            if (!(grid.cells_[id].edges & (1u<<d))) continue;
            const auto other=grid.neighbor(id,d);
            const int candidate=cost_so_far+multiplier*((d&1)?14:10);
            auto& route=routes_[other];
            if (route.cost<0 || candidate<route.cost) {
                route={candidate,id};
                open.emplace(candidate,other);
            }
        }
    }
}
int FlowField::cost(int id) const {
    return id>=0 && std::size_t(id)<routes_.size()?routes_[id].cost:-1;
}
int FlowField::next(int id) const {
    return id>=0 && std::size_t(id)<routes_.size()?routes_[id].next:-1;
}
std::vector<Vec> FlowField::trace(const NavGrid& grid,int from) const {
    if (!matches(grid)) throw std::logic_error("flow field does not belong to this grid");
    std::vector<Vec> path;
    if (cost(from)<0) return path;
    for (int i=from;;i=next(i)) {
        path.push_back(grid.position(i));
        if (i==goal_) break;
    }
    return path;
}
} // namespace sentinel::ai
