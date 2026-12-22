#include "game.hpp"
#include <compare>
#include <cmath>

namespace relay {
namespace {
struct Facts {
    unsigned power;
    int battery, location;
    auto operator<=>(const Facts&) const=default;
};
unsigned power(const Progress& state) {
    unsigned result=0;
    for (int i=0;i<3;++i) if (state.powered[i]) result|=1u<<i;
    return result;
}
constexpr int start=4;
constexpr float flight_step=4.8f/60;
bool in_range(const Space& space,Vec from,Vec target,int i) {
    const float distance=length(target-from);
    return distance<=1.32f && !space.ray(from,target-from,distance,
        {wall_layer,false,post_id+static_cast<Id>(i)});
}
}

void Game::dispatch(Goal goal) {
    if (progress_.won || static_cast<unsigned>(goal)>=goals.size()) return;
    auto& bot=scene_.world().entities.get<Partner>(partner_);
    take_control();
    bot.goal=goal;
    bot.active=true;
    replan(bot);
}

void Game::replan(Partner& bot) {
    bot.route={};
    bot.plan={};
    bot.current=bot.next=0;
    bot.stalled=0;
    bot.elapsed=0;
    bot.expected=power(progress_);
    if (bot.goal==Goal::hold) { bot.phase=Phase::idle; return; }
    ++bot.plans;
    // One reachable service point per station. A projected point on the
    // other side of a wall may be close, but cannot power the station.
    std::array<bool,4> valid{};
    for (int i=0;i<3;++i) {
        const auto center=map_.relays[i];
        auto site=grid_.project(bot.at,center);
        if (site && in_range(space_,*site,center,i)) {
            valid[i]=true;
            bot.sites[i]=*site;
            continue;
        }
        for (int j=0;j<16;++j) {
            auto candidate=center+direction(float(j)*0.39269908f)*1.04f;
            if (in_range(space_,candidate,center,i) && grid_.find(bot.at,candidate)) {
                valid[i]=true;
                bot.sites[i]=candidate;
                break;
            }
        }
    }
    valid[dock]=true;
    bot.sites[dock]=map_.spawn;
    // Cache pairwise navigation costs for this search. Estimates include
    // work and travel ticks, so even the first recharge need not wait for 0.
    std::array<std::array<int,4>,5> costs{};
    const auto cost=[&](int src,int dst) {
        auto& ticks=costs[src][dst];
        if (ticks) return ticks;
        auto path=grid_.find(src==start?bot.at:bot.sites[src],bot.sites[dst]);
        if (!path) return ticks=-1;
        ticks=dst==dock?72:48;
        for (std::size_t i=1;i<path.points.size();++i)
            ticks+=static_cast<int>(std::ceil(length(path.points[i]-path.points[i-1])/flight_step));
        return ticks;
    };
    const unsigned wanted=bot.goal==Goal::dock?0u:bot.goal==Goal::all?7u:
        1u<<(static_cast<unsigned>(bot.goal)-1);
    bot.plan=ai::solve<int>(Facts{bot.expected,bot.energy,start},[&](Facts s) {
        return wanted?(s.power&wanted)==wanted:s.location==dock;
    },[&](Facts s,auto emit) {
        for (int i=0;i<4;++i) {
            if (!valid[i]) continue;
            auto next=s;
            next.location=i;
            if (i==dock) {
                if (wanted && s.battery==2) continue;
                next.battery=2;
            } else {
                auto bit=1u<<i;
                if (!(wanted&bit) || (s.power&bit) || !s.battery) continue;
                next.power|=bit;
                --next.battery;
            }
            const int ticks=cost(s.location,i);
            if (ticks>0) emit(i,next,static_cast<unsigned>(ticks));
        }
    },128);
    if (bot.plan.state!=ai::PlanState::reached) { bot.phase=Phase::blocked; return; }
    depart(bot);
}

void Game::depart(Partner& bot) {
    bot.elapsed=0;
    bot.stalled=0;
    bot.route={};
    if (bot.current>=bot.plan.actions.size()) { bot.phase=Phase::done; return; }
    bot.phase=Phase::travel;
    bot.route=grid_.find(bot.at,bot.sites[bot.target()]);
    bot.next=1;
    if (!bot.route) bot.phase=Phase::blocked;
}

int Game::maintain(Partner& bot,int manual) {
    if (bot.expected!=power(progress_) || bot.route.revision!=grid_.revision()) replan(bot);
    if (!bot.busy()) return -1;
    if (bot.phase==Phase::travel) {
        if (bot.next<bot.route.points.size()) {
            auto delta=bot.route.points[bot.next]-bot.at;
            auto motion=space_.slide(bot.at,drone_radius,length(delta)>flight_step?unit(delta)*flight_step:delta,
                                     {wall_layer,false});
            bot.at=motion.position;
            if (length(bot.route.points[bot.next]-bot.at)<0.0001f) ++bot.next;
            else if (++bot.stalled>600) { bot.phase=Phase::blocked; return -1; }
            else return -1;
            bot.stalled=0;
        }
        if (bot.next>=bot.route.points.size()) bot.phase=Phase::work;
        return -1;
    }
    if (++bot.elapsed<bot.duration()) return -1;
    const int i=bot.target();
    if (i==manual) return -1; // the player's activation is already in the event queue
    if (i==dock) {
        if (length(bot.at-map_.spawn)>0.01f) { bot.phase=Phase::blocked; return -1; }
        bot.energy=2;
        ++bot.charges;
    } else {
        if (!bot.energy || !in_range(space_,bot.at,map_.relays[i],i)) {
            bot.phase=Phase::blocked;
            return -1;
        }
        --bot.energy;
        ++bot.repairs;
        bot.completed|=1u<<i;
        bot.expected|=1u<<i;
    }
    ++bot.current;
    depart(bot);
    return i==dock?-1:i;
}
} // namespace relay
