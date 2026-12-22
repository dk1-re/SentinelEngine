#include "director.hpp"
#include <algorithm>
#include <fstream>

namespace front::tactics {
namespace {
unsigned mix(unsigned v) {
    v^=v>>16;v*=0x7feb352du;v^=v>>15;v*=0x846ca68bu;
    return v^(v>>16);
}
float noise(unsigned n) {return float(mix(n)%2001)*.001f-1.f;}
}
Level variant(Level level,unsigned seed) {
    if (!seed) return level; // original authored layout
    auto world=battlefield(level);
    unsigned index=0;
    for (auto& wave:level.waves) for (auto& foe:wave) {
        const auto key=seed+7919u*(++index);
        Vec p=foe.at+Vec{noise(key),noise(key+1)}*.78f;
        if (!arena.contains(Box::around(p,{.9f,.9f})) || !world.overlaps(p,.9f).empty() ||
            length(p-level.start)<=3 || (level.task==Objective::defend && length(p)<=1.8f)) continue;
        bool free=true;
        for (const auto& other:wave)
            if (&other!=&foe && length(p-other.at)<=2) free=false;
        if (free) foe.at=p;
    }
    return level;
}
Input Driver::act(const Battle& b) {
    if (b.tick()<next) return cached;
    // The shared enemy grid has clearance for the boss. A pilot touching
    // a wall is outside that grid, so use its own swept-disk clearance here.
    if (!navigation) navigation.emplace(b.world(),arena,.42f,b.hero().radius());
    cached=b.automatic(&*navigation);
    if (skill==Pilot::ace) return cached;
    const bool recruit=skill==Pilot::cadet;
    next=b.tick()+(recruit?22u:10u);
    if (!cached.fire && length(cached.move)>.001f)
        next=std::min(next,b.tick()+std::max(1u,unsigned(length(cached.move)*60/5.05f)));
    // Simulated reaction lag and aim error. No damage or durability multipliers.
    auto& a=cached.aim;
    a=a+Vec{-a.z,a.x}*(noise(seed*853u+b.tick())*(recruit?.22f:.10f));
    return cached;
}
Situation sense(const Battle& b) {
    Situation s;
    const auto& hero=b.hero();
    const auto task=b.level().task;
    s.hp=hero.hp;s.core=b.core();s.defending=task==Objective::defend;
    int aiming=0,ready=0,stunned=0,gunners=0,shots=0,volleys=0;
    float health=0,nearest=32,mean=0,base=32;
    for (const auto& a:b.agents()) if (a.alive()) {
        ++s.active;
        const auto delta=hero.pos-a.pos;
        const auto distance=length(delta);
        nearest=std::min(nearest,distance);
        base=std::min(base,length(a.pos));
        mean+=distance;
        health+=float(a.hp)/float(a.maximum);
        s.visible+=!b.world().sweep(a.pos,.10f,delta);
        s.nearby+=distance<=4.7f;
        aiming+=a.windup>0;
        ready+=!a.cooldown && !a.stun && !a.windup;
        stunned+=a.stun>0;
        gunners+=a.role==Role::gunner;
    }
    for (const auto& bullet:b.shots()) {
        if (bullet.friendly) ++shots; else ++volleys;
    }
    const auto n=float(std::max(1,s.active));
    s.observation={
        float(task==Objective::clear),float(s.defending),float(task==Objective::overload),
        float(hero.hp)/150,float(b.core())/180,float(b.dash())/dash_delay,float(b.pulse())/pulse_delay,
        length(hero.velocity)/16,length(hero.pos)/16,float(b.shield()),
        float(s.active)/12,health/n,nearest/32,mean/(32*n),base/32,float(s.visible)/n,
        float(s.nearby)/n,float(aiming)/n,float(ready)/n,float(stunned)/n,float(gunners)/n,
        float(shots)/10,float(volleys)/20,float(b.tick())/float(limit)
    };
    const bool incoming=shots>0 || (!b.pulse() && s.nearby);
    s.mask={1,int(s.active>0),int(s.active>=2),int(s.visible && incoming),int(s.active && s.defending)};
    if (s.defending && s.active && s.core<=40) s.mask={0,0,0,0,1};
    if (b.result()!=Result::running) s.mask={};
    return s;
}
Missions missions(const fs::path& folder) {
    std::ifstream f(folder/"sectors.json",std::ios::binary);
    if (!f || fs::file_size(folder/"sectors.json")>131072) throw std::runtime_error("cannot open campaign");
    return parse_levels(std::string(std::istreambuf_iterator<char>(f),{}));
}
} // namespace front::tactics
