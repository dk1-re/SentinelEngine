#include "sentinel/ai/perception.hpp"

#include <algorithm>
#include <stdexcept>
#include <tuple>

namespace sentinel::ai {
bool can_see(const physics::Space& world, const Senses& senses, Vec eye, Vec forward, Vec point) {
    const auto delta=point-eye;
    const float d=length(delta);
    return d==0 || (d<=senses.range && dot(unit(forward),delta)>=d*std::cos(senses.half_angle)
                    && !world.ray(eye,delta,d));
}

std::optional<Observation> Memory::report(Step now) const {
    if (visible && sight && sight->tick==now) return sight;
    if (heard && noise && noise->tick==now) return noise;
    return std::nullopt;
}

void observe(Memory& m, const physics::Space& world, const Senses& cfg, Step now,
             Vec eye, Vec forward, std::optional<Vec> subject, std::span<const Sound> sounds) {
    if (!cfg.confirmation || !cfg.retain || !(cfg.wall_gain>=0 && cfg.wall_gain<=1)) {
        throw std::invalid_argument("invalid sensor configuration");
    }
    const auto expire=[&](auto& observation) {
        if (observation && now-observation->tick>=cfg.retain) observation.reset();
    };
    expire(m.sight);
    expire(m.noise);
    m.visible=subject && can_see(world,cfg,eye,forward,*subject);
    if (m.visible) {
        if (m.evidence<cfg.confirmation) ++m.evidence;
        if (m.sight && now-m.sight->tick<=cfg.recall) m.evidence=cfg.confirmation;
        if (m.evidence>=cfg.confirmation) {
            Vec motion{};
            if (m.sight && now-m.sight->tick==1) motion=*subject-m.sight->at;
            m.sight=Observation{Source::visual,*subject,motion,now,1};
        }
    } else {
        m.evidence=m.evidence>1 ? m.evidence-2 : 0;
    }
    m.heard=false;
    for (const auto& s : sounds) {
        const auto delta=s.at-eye;
        const float d=length(delta);
        if (!(d<s.range)) continue;
        const float limit=s.range*(world.ray(eye,delta,d)?cfg.wall_gain:1.0f);
        if (d>=limit) continue;
        const float strength=1.0f-d/limit;
        if (m.heard && std::tie(strength,s.at.x,s.at.z)<=
                       std::tie(m.noise->strength,m.noise->at.x,m.noise->at.z)) continue;
        m.noise=Observation{Source::sound,s.at,{},now,strength};
        m.heard=true;
    }
}
} // namespace sentinel::ai
