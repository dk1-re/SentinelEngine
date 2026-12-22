#include "sentinel/ai/squad.hpp"

#include <algorithm>
#include <numbers>
#include <stdexcept>
#include <tuple>

namespace sentinel::ai {
Squad::Squad(Tactics settings) : cfg_(settings) {
    if (!cfg_.shift_sector || !cfg_.pursue || cfg_.pursue>=cfg_.search || !cfg_.investigate) {
        throw std::invalid_argument("invalid squad timing");
    }
}
void Squad::reset() {
    roster_.clear();
    orders_.clear();
    contact_.reset();
    flank_=0;
}
const Order& Squad::order(AgentId id) const {
    const auto it=std::lower_bound(orders_.begin(),orders_.end(),id,
        [](const Order& a,AgentId key) { return a.id<key; });
    if (it==orders_.end() || it->id!=id) throw std::out_of_range("unknown member");
    return *it;
}

void Squad::coordinate(Step now, std::span<const Member> members) {
    roster_.assign(members.begin(),members.end());
    std::sort(roster_.begin(),roster_.end(),[](const auto& a,const auto& b){return a.id<b.id;});
    orders_.clear();
    for (const auto& m : roster_) {
        if (!m.id || (!orders_.empty() && m.id==orders_.back().id)) {
            throw std::invalid_argument("invalid squad member ID");
        }
        orders_.push_back({m.id,Duty::patrol,m.at});
    }
    if (roster_.empty()) { reset(); return; }
    const auto present=[&](AgentId id) {
        return std::any_of(roster_.begin(),roster_.end(),[&](const Member& m){return m.id==id;});
    };
    if (contact_) {
        const Step ttl=contact_->observation.source==Source::visual?cfg_.search:cfg_.investigate;
        if (now-contact_->observation.tick>=ttl) contact_.reset();
    }
    const Member* best=nullptr;
    // Prefer confirmed sight, then retain a still-seeing leader to avoid
    // oscillation, then signal quality, distance and finally stable ID.
    const auto rank=[&](const Member& m) {
        const auto& o=*m.report;
        return std::tuple{o.source==Source::visual,
            o.source==Source::visual && contact_ && m.id==contact_->reporter,
            o.strength,-length(m.at-o.at)};
    };
    for (const auto& m : roster_) {
        if (!m.report || m.report->tick!=now) continue;
        if (!best || rank(m)>rank(*best)) best=&m;
    }
    if (best && (best->report->source==Source::visual || !contact_ ||
                 contact_->observation.source==Source::sound ||
                 now-contact_->observation.tick>=cfg_.pursue)) {
        const auto& o=*best->report;
        const bool same=contact_ && contact_->reporter==best->id && contact_->observation.source==o.source;
        Vec heading=length(o.motion)>0.001f ? unit(o.motion) :
                    (same ? contact_->heading : unit(o.at-best->at));
        if (length(heading)<0.5f) heading={1,0};
        if (!same) flank_=0;
        contact_=Contact{best->id,o,heading};
    }
    if (!contact_) { flank_=0; return; }

    const auto& intel=contact_->observation;
    const auto age=now-intel.tick;
    const auto pivot=intel.at;
    const auto front=contact_->heading;
    const Vec side{-front.z,front.x};
    const auto nearest=[&](Vec p,AgentId skip) {
        AgentId choice=0;
        float distance=0;
        for (const auto& member : roster_) {
            if (member.id==skip) continue;
            const float d=length(member.at-p);
            if (!choice || d<distance) { choice=member.id; distance=d; }
        }
        return choice;
    };
    const auto leader=present(contact_->reporter)?contact_->reporter:nearest(pivot,0);
    if (intel.source==Source::sound) {
        // Only the best listener breaks patrol for an unverified noise.
        for (auto& o : orders_) if (o.id==leader) o={leader,Duty::investigate,pivot};
    } else if (age<cfg_.pursue) {
        const Vec wing=pivot+side*cfg_.flank_range;
        if (!present(flank_) || flank_==leader) flank_=nearest(wing,leader);
        int extra=0;
        for (auto& o : orders_) {
            if (o.id==leader) o={o.id,Duty::pursue,pivot};
            else if (o.id==flank_) o={o.id,Duty::flank,wing};
            else {
                o={o.id,Duty::intercept,pivot+front*cfg_.intercept_range-side*(1.5f*float(extra))};
                ++extra;
            }
        }
    } else {
        // Freeze the last sighting. Agents fan out, then rotate sectors.
        for (std::size_t i=0;i<orders_.size();++i) {
            const auto phase=(age-cfg_.pursue)/cfg_.shift_sector;
            const float a=2*std::numbers::pi_v<float>*float((i+phase)%orders_.size())/float(orders_.size());
            const auto offset=front*std::cos(a)+side*std::sin(a);
            orders_[i].duty=Duty::search;
            orders_[i].goal=pivot+offset*(phase==0?2.2f:cfg_.flank_range);
        }
    }
}
} // namespace sentinel::ai
