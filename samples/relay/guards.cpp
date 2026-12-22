#include "game.hpp"

#include <algorithm>
#include <numbers>

namespace relay {
namespace {
using ai::Duty;
using ai::Status;
constexpr float dt=1.0f/60;
constexpr float pi=std::numbers::pi_v<float>;

void cancel_move(Decision& context) {
    auto& d=context.drone;
    d.path={};
    d.waypoint=0;
    d.stuck=0;
}

Status patrol(Decision& c) {
    auto& d=c.drone;
    const auto& f=d.flight;
    const auto goal=d.returning?f.from:f.to;
    if (length(d.at-goal)<0.025f && f.from!=f.to) d.returning=!d.returning;
    const float speed=length(f.to-f.from)*2/f.period;
    // Come back to the route even if this is a stationary sentry.
    d.intent={Action::patrol,d.returning?f.from:f.to,
              length(d.at-goal)>length(f.to-f.from)+0.1f || speed==0 ? 2.2f : speed,{}};
    return Status::running;
}

Tree::Node investigate(bool audio) {
    return Tree::selector("approach or inspect",{
            Tree::sequence("inspect",{
                Tree::condition("at goal",[](const Decision& c) {
                    const auto& d=c.drone;
                    return (d.path && length(d.at-d.path.points.back())<0.16f &&
                            d.requested==d.order.goal) || length(d.at-d.order.goal)<0.16f;
                }),
                Tree::action("scan",[](Decision& c) {
                    auto& d=c.drone;
                    d.intent={Action::scan,d.order.goal,0,{}};
                    return Status::running;
                })
            }),
            Tree::action("navigate",[audio](Decision& c) {
                auto& d=c.drone;
                d.intent={audio?Action::investigate:Action::search,d.order.goal,audio?2.8f:3.1f,{}};
                return Status::running;
            })
        });
}

bool matches(const Decision& c, Rule rule) {
    const auto& d=c.drone;
    const auto duty=d.order.duty;
    switch (rule.check) {
    case Check::confirmed:
        return duty==Duty::pursue && d.memory.sight && d.memory.sight->tick==c.now;
    case Check::assigned: return c.intel && (duty==Duty::flank || duty==Duty::intercept);
    case Check::lost: return duty==Duty::search || duty==Duty::pursue;
    case Check::noise: return duty==Duty::investigate;
    case Check::always: return true;
    case Check::evidence: return d.memory.evidence>=rule.threshold;
    case Check::report: return c.intel.has_value();
    default: return false;
    }
}

Tree::Node task_node(Task task) {
    switch (task) {
    case Task::track:
        return Tree::action("close in",[](Decision& c) {
            auto& d=c.drone;
            if (!d.memory.sight) return Status::failure;
            const auto p=d.memory.sight->at;
            d.intent={Action::track,p,length(p-d.at)>1.15f?3.8f:0.0f,p};
            return Status::running;
        },cancel_move);
    case Task::support:
        return Tree::action("take position",[](Decision& c) {
            if (!c.intel) return Status::failure;
            auto& d=c.drone;
            const bool side=d.order.duty==Duty::flank;
            d.intent={side?Action::flank:Action::intercept,d.order.goal,
                      side?3.35f:3.65f,c.intel->observation.at};
            return Status::running;
        },cancel_move);
    case Task::search: return investigate(false);
    case Task::investigate: return investigate(true);
    case Task::patrol: return Tree::action("patrol",patrol,cancel_move);
    case Task::scan:
        return Tree::action("scan in place",[](Decision& c) {
            c.drone.intent={Action::scan,c.drone.at,0,{}};
            return Status::running;
        },cancel_move);
    default: throw std::invalid_argument("invalid guard task");
    }
}
} // namespace

std::shared_ptr<const Tree> compile_rules(std::span<const Rule> rules) {
    if (rules.empty() || rules.size()>32 || rules.back().check!=Check::always ||
        (rules.back().task!=Task::patrol && rules.back().task!=Task::scan))
        throw std::invalid_argument("last branch must always patrol or scan");
    std::vector<Tree::Node> branches;
    for (const auto& rule : rules) {
        if (rule.check<Check::confirmed || rule.check>=Check::count || !rule.threshold || rule.threshold>180)
            throw std::invalid_argument("invalid guard condition");
        branches.push_back(Tree::sequence(check_keys.at(std::size_t(rule.check)),{
            Tree::condition("condition",[rule](const Decision& c){return matches(c,rule);}),
            task_node(rule.task)
        }));
    }
    return std::make_shared<Tree>(Tree::selector("guard",std::move(branches)));
}

const Tree& guard_tree() {
    static const auto tree=compile_rules(default_rules);
    return *tree;
}

void Game::sense(sentinel::World& w,sentinel::Tick tick) {
    if (progress_.won) return;
    const auto& p=w.entities.get<Pilot>(player_);
    const std::optional<Vec> subject=p.grace>0 ? std::nullopt : std::optional<Vec>{p.at};
    members_.clear();
    w.entities.each<Drone>([&](sentinel::Entity, Drone& d) {
        ai::observe(d.memory,space_,d.flight.tuning.sensor,tick.number,d.at,direction(d.angle),subject,sounds_);
        d.sees=d.memory.visible;
        members_.push_back({d.id,d.at,d.memory.report(tick.number)});
        telemetry_.observations+=d.sees;
    });
    std::sort(members_.begin(),members_.end(),[](const auto& a,const auto& b){return a.id<b.id;});
}

void Game::assign(sentinel::World& w,sentinel::Tick tick) {
    if (progress_.won) return;
    squad_.coordinate(tick.number,members_);
    w.entities.each<Drone>([&](sentinel::Entity, Drone& d) {
        const auto order=squad_.order(d.id);
        if (order.duty==ai::Duty::investigate && d.order.duty!=order.duty) ++telemetry_.investigations;
        d.order=order;
    });
}

void Game::plan(Drone& d,ai::Step now) {
    const Vec goal=d.intent.target;
    const bool moved=length(d.requested-goal)>0.3f ||
                     (d.intent.action==Action::patrol && d.requested!=goal);
    const bool displaced=d.path && d.waypoint>=d.path.points.size() &&
                         length(d.at-d.path.points.back())>0.18f;
    const bool changed=grid_.revision()!=d.path.revision;
    const bool blocked=d.path && d.waypoint<d.path.points.size() &&
                       !grid_.clear(d.at,d.path.points[d.waypoint]);
    if (changed || blocked || d.stuck>=20 || (now>=d.next_plan && (moved || displaced || !d.path))) {
        d.requested=goal;
        const auto projected=grid_.project(d.at,goal);
        d.path=grid_.find(d.at,projected.value_or(goal),4096);
        d.waypoint=1;
        d.next_plan=now+(d.path?9:30);
        ++d.plans;
        d.expansions+=d.path.expanded;
        ++telemetry_.plans;
        telemetry_.expansions+=d.path.expanded;
        telemetry_.failed+=!d.path;
        d.stuck=0;
    }
    d.desired_motion={};
    if (!d.path) return;
    const auto& points=d.path.points;
    while (d.waypoint<points.size() && length(points[d.waypoint]-d.at)<0.001f) ++d.waypoint;
    if (d.waypoint==points.size()) return;
    const auto delta=points[d.waypoint]-d.at;
    d.desired_motion=unit(delta)*std::min(length(delta),d.intent.speed*d.flight.tuning.speed*dt*effects_.guards);
}

void Game::decide(sentinel::World& w,sentinel::Tick tick) {
    if (progress_.won) return;
    w.entities.each<Drone>([&](sentinel::Entity, Drone& d) {
        const auto previous=d.intent.action;
        const auto interrupts=d.execution.interruptions();
        Decision context{d,tick.number,squad_.contact()};
        behavior().tick(d.execution,context);
        telemetry_.interruptions+=d.execution.interruptions()-interrupts;
        if (previous!=d.intent.action) d.next_plan=0;
        plan(d,tick.number);
    });
}

void Game::steer(sentinel::World& w,sentinel::Tick tick) {
    if (progress_.won) return;
    // Neighbours are read exclusively from the pre-move snapshot. Do not let
    // registry traversal order determine which guard gets to move first.
    w.entities.each<Drone>([&](sentinel::Entity, Drone& d) {
        auto delta=d.desired_motion;
        for (const auto& other : members_) {
            if (d.id==other.id) continue;
            const auto away=d.at-other.at;
            const auto distance=length(away);
            if (distance>=1.25f) continue;
            const auto normal=distance>0.0001f?unit(away):Vec{d.id<other.id?1.0f:-1.0f,0};
            const float closing=std::max(0.0f,-dot(delta,normal));
            const float weight=std::clamp((1.25f-distance)/0.52f,0.0f,1.0f);
            const float push=std::max(0.0f,0.76f-distance)*0.35f;
            delta=delta+normal*(closing*weight+push)
                        +Vec{-normal.z,normal.x}*(closing*weight*0.92f);
        }
        const float limit=std::max(length(d.desired_motion),0.035f);
        if (length(delta)>limit) delta=unit(delta)*limit;
        const auto result=space_.slide(d.at,drone_radius,delta);
        const auto motion=result.position-d.at;
        d.at=result.position;
        if (length(motion)<0.003f && length(d.desired_motion)>0.01f) ++d.stuck;
        else d.stuck=0;
        float heading=d.angle;
        if (d.intent.action==Action::patrol) {
            const auto phase=float(tick.number)*dt*4*pi/d.flight.period;
            heading=d.flight.heading+0.82f*std::sin(phase);
        } else if (d.intent.action==Action::scan) {
            // Pause a sweep on a silhouette while the visual evidence builds.
            if (!d.sees) heading+=2.65f*dt;
        } else {
            const auto look=d.intent.face?*d.intent.face-d.at:motion;
            if (length(look)>0.0001f) heading=std::atan2(look.z,look.x);
        }
        d.angle=std::remainder(d.angle+std::clamp(std::remainder(heading-d.angle,2*pi),-0.12f,0.12f),2*pi);
    });
    capture(w);
}
} // namespace relay
