#pragma once

#include <algorithm>
#include <cstdint>
#include <functional>
#include <limits>
#include <map>
#include <queue>
#include <tuple>
#include <vector>

namespace sentinel::ai {
enum class PlanState { reached, impossible, budget };
template<class Action> struct Plan {
    PlanState state{PlanState::impossible};
    std::vector<Action> actions;
    std::uint64_t cost{};
    std::size_t expanded{};
};

// Uniform-cost forward planning. The caller enumerates actions enabled by
// each fact state and supplies the effects and cost via emit(). FIFO ties
// preserve authored action order, including when some costs are zero.
template<class Action,class State,class Goal,class Expand>
Plan<Action> solve(State start,Goal goal,Expand expand,std::size_t limit=4096) {
    using Cost=std::uint64_t;
    struct Node { State state; Cost cost; std::size_t parent; Action action; };
    using Key=std::pair<Cost,std::size_t>;
    std::priority_queue<Key,std::vector<Key>,std::greater<>> frontier;
    std::map<State,Cost> best{{start,0}};
    std::vector<Node> nodes{{start,0,0,{}}};
    frontier.emplace(0,0);
    Plan<Action> result;
    while (!frontier.empty()) {
        const auto [cost,id]=frontier.top();
        frontier.pop();
        const auto here=nodes[id].state;
        if (cost!=best.at(here)) continue;
        if (goal(here)) {
            result.state=PlanState::reached;
            result.cost=cost;
            for (auto i=id;i;i=nodes[i].parent) result.actions.push_back(nodes[i].action);
            std::reverse(result.actions.begin(),result.actions.end());
            return result;
        }
        if (result.expanded==limit) { result.state=PlanState::budget; break; }
        ++result.expanded;
        expand(here,[&](Action action,State next,Cost weight) {
            if (weight>std::numeric_limits<Cost>::max()-cost) return;
            const auto total=cost+weight;
            const auto prev=best.find(next);
            if (prev!=best.end() && prev->second<=total) return;
            best.insert_or_assign(next,total);
            frontier.emplace(total,nodes.size());
            nodes.push_back({next,total,id,action});
        });
    }
    return result;
}
} // namespace sentinel::ai
