#include "raid.hpp"
#include <algorithm>
#include <cmath>

namespace front::duo {
namespace {
Vec side(Vec v){return {-v.z,v.x};}
void decay(int& n){if(n>0) --n;}
void timers(Agent& a) {
    decay(a.flash);decay(a.muzzle);decay(a.cooldown);decay(a.stun);decay(a.dash);
}
void animate(Agent& a) {
    a.anim.set(!a.alive()?Action::down:a.dash?Action::dash:a.muzzle?Action::fire:
               length(a.velocity)>.05f?Action::walk:Action::idle);
}
Agent spawn(unsigned id,Role role,Vec at,int hp) {
    Agent a;
    a.id=id;a.role=role;a.pos=at;
    a.hp=a.maximum=hp;
    a.facing=role==Role::pilot?Vec{0,-1}:Vec{0,1};
    a.cooldown=role==Role::pilot?0:35+int(id)*9;
    return a;
}
float intersection(Vec p,Vec axis,Vec center,float radius) {
    const auto delta=center-p;
    const auto lateral=dot(delta,side(axis));
    const auto disc=radius*radius-lateral*lateral;
    if (disc<0) return 100.f;
    const auto d=dot(delta,axis),half=std::sqrt(disc);
    return d+half<0?100.f:std::max(0.f,d-half);
}
float ray(const Space& world,Vec p,Vec axis) {
    auto hit=world.ray(p,axis,36);
    return hit?hit->distance:36.f;
}
Vec navigate(const Map& map,Vec from,Vec to) {
    if (map.nav.clear(from,to)) return to-from;
    auto dest=map.nav.project(from,to);
    if (dest) {
        const auto route=map.nav.find(from,*dest);
        if (route.points.size()>1) return route.points[1]-from;
    }
    return to-from;
}
}
Map::Map():level{"双星熔炉",Objective::overload,{},deadline,{
    {{-7.5f,-3.6f},{-5.2f,-2.3f}},{{5.2f,-3.6f},{7.5f,-2.3f}},
    {{-5.4f,1.f},{-4.1f,3.2f}},{{4.1f,1.f},{5.4f,3.2f}}},{}},
    world(battlefield(level)),nav(world,arena,.45f,.50f) {}
unsigned State::escorts() const {
    return unsigned(std::count_if(guards.begin()+1,guards.end(),[](const auto& a){return a.alive();}));
}
void History::save(const State& s) {
    Sample sample;
    sample.tick=s.tick;
    for (unsigned i=0;i<enemies;++i) sample.poses[i]=s.guards[i].pos;
    frames.push_back(sample);
    if (frames.size()>max_age+1) frames.pop_front();
}
const History::Sample& History::rewind(unsigned requested) const {
    if (frames.empty()) throw std::logic_error("no combat history");
    return frames[std::clamp(requested,frames.front().tick,frames.back().tick)-frames.front().tick];
}
// Run exactly the same locomotion function on the server and predicting client.
// No damage, revivals or hit confirmations are ever applied by prediction.
void predict(Pilot& p,const Space& world,Input input) {
    auto& a=p.body;
    if (!a.alive()) return;
    timers(a);
    decay(p.dash);decay(p.pulse);
    if (length(input.aim)>.001f) a.facing=unit(input.aim);
    if (!p.dash && input.dash) {
        p.dash=dash_delay;
        a.dash=11;
        p.thrust=length(input.move)>.01f?unit(input.move):a.facing;
    }
    const auto before=a.pos;
    Vec velocity=a.dash?p.thrust*15.f:unit(input.move)*5.15f;
    a.pos=world.slide(before,a.radius(),velocity*step_time).position;
    a.velocity=(a.pos-before)*60;
    if (!p.pulse && input.pulse) {p.center=a.pos;p.pulse=pulse_delay;}
    if (!a.cooldown && input.fire) {
        a.cooldown=11;
        a.muzzle=6;
        a.target=a.pos+a.facing*ray(world,a.pos,a.facing);
    }
    animate(a);
}
Raid::Raid(const Map& map):map_(map) {
    now_.pilots[0].body=spawn(0,Role::pilot,{-1.9f,5.4f},180);
    now_.pilots[1].body=spawn(1,Role::pilot,{1.9f,5.4f},180);
    now_.guards={spawn(0,Role::warden,{0,-4.8f},1680),
        spawn(1,Role::flanker,{-10,-5.6f},225),spawn(2,Role::flanker,{10,-5.6f},225),
        spawn(3,Role::gunner,{-9,4.8f},200),spawn(4,Role::gunner,{9,4.8f},200),
        spawn(5,Role::hunter,{-10,0},0),spawn(6,Role::hunter,{10,0},0)};
    for (auto& a:now_.guards) if (!a.alive()) {a.anim.current=Action::down;a.anim.elapsed=60;}
    past_.save(now_);
}
void Raid::damage(unsigned slot,Agent& a,int amount) {
    if (!a.alive() || (a.role==Role::warden && now_.shield())) return;
    auto& pair=recent_[a.id];
    if (pair[1-slot] && now_.tick-pair[1-slot]<=24) {amount+=amount/2;++now_.combos;}
    pair[slot]=now_.tick;
    amount=std::min(a.hp,amount);
    now_.pilots[slot].damage+=unsigned(amount);
    a.hp-=amount;
    a.flash=5;
    if (!a.alive()) {a.windup=0;a.muzzle=0;a.intent=Intent::defeat;}
}
void Raid::fire(unsigned slot,unsigned view) {
    auto& p=now_.pilots[slot];
    auto& body=p.body;
    ++p.shots;
    const auto& old=past_.rewind(view);
    if (old.tick<past_.frames.back().tick) ++now_.rewinds;
    now_.oldest=std::max(now_.oldest,past_.frames.back().tick-old.tick);
    float limit=ray(map_.world,body.pos,body.facing);
    Agent* hit=nullptr;
    for (auto& a:now_.guards) {
        if (!a.alive() || old.tick<birth_[a.id]) continue;
        const float t=intersection(body.pos,body.facing,old.poses[a.id],a.radius()+.10f);
        if (t<limit) {hit=&a;limit=t;}
    }
    body.target=body.pos+body.facing*limit;
    if (hit && (hit->id || !now_.shield())) {++p.hits;damage(slot,*hit,18);}
}
void Raid::enemy(Agent& a) {
    if (!a.alive()) {animate(a);return;}
    timers(a);
    a.velocity={};
    const bool boss=a.role==Role::warden;
    if (a.stun) {a.windup=0;a.intent=Intent::stunned;}
    else if (a.windup) {
        if (!--a.windup) {
            a.muzzle=8;
            float t=ray(map_.world,a.pos,a.lock);
            Agent* hit=nullptr;
            for (auto& p:now_.pilots) {
                if (!p.body.alive() || p.body.dash) continue;
                auto d=intersection(a.pos,a.lock,p.body.pos,boss?.94f:.65f);
                if (d<t) {t=d;hit=&p.body;}
            }
            a.target=a.pos+a.lock*t;
            if (hit) {hit->hp=std::max(0,hit->hp-(boss?31:14));hit->flash=6;}
            a.cooldown=boss?45:61;
        }
    } else {
        const Agent* aim=nullptr;
        float best=1000;
        for (auto& p:now_.pilots) {
            if (!p.body.alive()) continue;
            const auto diff=p.body.pos-a.pos;
            float cost=length(diff)+(map_.world.sweep(a.pos,.07f,diff)?5.f:0.f);
            if (cost<best) {aim=&p.body;best=cost;}
        }
        if (!aim) return;
        auto diff=aim->pos-a.pos;
        const auto distance=length(diff);
        const bool visible=!map_.world.sweep(a.pos,.07f,diff);
        if (distance>.001f) a.facing=unit(diff);
        if (!a.cooldown && visible && distance<(boss?16.f:a.role==Role::gunner?12.f:7.f)) {
            a.intent=Intent::aim;
            a.lock=a.facing;
            a.windup=boss?33:25;
        } else {
            const float speed=boss?1.35f:a.role==Role::flanker?3.45f:2.4f;
            auto direction=a.facing;
            a.intent=Intent::seek;
            if (!visible && !boss) {
                if (now_.tick==1 || now_.tick%15==a.id || length(waypoint_[a.id]-a.pos)<.26f)
                    waypoint_[a.id]=a.pos+navigate(map_,a.pos,aim->pos);
                direction=unit(waypoint_[a.id]-a.pos);
            } else if (distance<(boss?8.f:4.f) || (visible && a.role==Role::flanker)) {
                a.intent=Intent::flank;
                const float sign=((now_.tick/110+a.id)%2)?1.f:-1.f;
                direction=side(a.facing)*sign+a.facing*(distance<3.f?-.6f:.4f);
            }
            for (const auto& b:now_.guards) if (a.id!=b.id && b.alive()) {
                auto gap=a.pos-b.pos;
                direction=direction+unit(gap)*std::max(0.f,2.f-length(gap));
            }
            auto start=a.pos;
            a.pos=map_.world.slide(a.pos,a.radius(),unit(direction)*(speed*step_time)).position;
            a.velocity=(a.pos-start)*60;
        }
    }
    animate(a);
}
void repair(Pilot& p,const Agent& buddy,const Space& world) {
    if (p.body.alive()) return;
    animate(p.body);
    Vec delta=buddy.pos-p.body.pos;
    if (!buddy.alive() || length(delta)>repair_radius || world.sweep(p.body.pos,.05f,delta)) {
        p.repair=0;
        return;
    }
    if (++p.repair>=repair_time) {
        p.body.hp=90;p.body.dash=0;p.body.muzzle=0;p.repair=0;
    }
}
void Raid::step(const std::array<Command,2>& inputs) {
    if (now_.result!=Result::running) return;
    ++now_.tick;
    for (unsigned i=0;i<2;++i) {
        auto& p=now_.pilots[i];
        if (!p.body.alive()) {p.body.muzzle=0;p.body.flash=0;continue;}
        auto in=inputs[i].input;
        predict(p,map_.world,in);
        if (p.body.muzzle==6) fire(i,inputs[i].view);
        if (p.pulse==pulse_delay) {
            for (auto& a:now_.guards) {
                auto v=a.pos-p.body.pos;
                if (!a.alive() || length(v)>4.7f || map_.world.sweep(p.body.pos,.05f,v)) continue;
                if (!a.id && now_.shield()) continue;
                a.stun=a.id?83:24;
                damage(i,a,38);
            }
        }
    }
    for (auto& a:now_.guards) enemy(a);
    for (unsigned i=0;i<2;++i) repair(now_.pilots[i],now_.pilots[1-i].body,map_.world);
    auto& boss=now_.guards[0];
    if (!now_.reinforced && boss.hp*2<=boss.maximum && boss.alive()) {
        now_.reinforced=true;
        for (unsigned i:{5u,6u}) {
            auto& a=now_.guards[i];
            a=spawn(i,Role::hunter,a.pos,240);
            birth_[i]=now_.tick; // earliest history sample with this spawn
        }
    }
    if ((!now_.pilots[0].body.alive() && !now_.pilots[1].body.alive()) || now_.tick>=deadline)
        now_.result=Result::lost;
    else if (!boss.alive()) now_.result=Result::won;
    past_.save(now_);
}
Input automatic(const Map& map,const State& s,unsigned slot) {
    Input in;
    const auto& me=s.pilots.at(slot);
    const auto& buddy=s.pilots.at(1-slot);
    const auto pos=me.body.pos;
    if (!me.body.alive()) return in;
    const Agent* goal=nullptr;
    float best=1e5f;
    for (const auto& a:s.guards) {
        if (!a.alive() || (!a.id && s.shield())) continue;
        auto v=a.pos-pos;
        float cost=length(v)+(map.world.sweep(pos,.07f,v)?50.f:0.f);
        if (cost<best) {goal=&a;best=cost;}
    }
    if (!goal) return in;
    in.aim=goal->pos-pos;
    auto axis=unit(in.aim);
    in.fire=best<50;
    in.pulse=best<4.35f;
    if (!buddy.body.alive()) {
        if (length(buddy.body.pos-pos)>1.5f || map.world.sweep(pos,.08f,buddy.body.pos-pos))
            in.move=navigate(map,pos,buddy.body.pos);
    } else if (!in.fire) in.move=navigate(map,pos,goal->pos);
    else {
        float sign=((s.tick/75+slot)%2)?1.f:-1.f;
        in.move=side(axis)*sign+axis*(best<3.f?-.46f:best>6.f?1.f:.08f);
        if (map.world.sweep(pos,.49f,in.move)) in.move=axis*(best>3.f?1.f:-1.f);
        for (auto& a:s.guards) if (a.windup>0 && a.windup<=9 && !me.dash &&
            intersection(a.pos,a.lock,pos,1.1f)<30) {
            in.move=side(a.lock)*sign;
            in.dash=true;
            break;
        }
    }
    return in;
}
} // namespace front::duo
