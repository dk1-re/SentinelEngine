#include "traffic.hpp"
#include <algorithm>
#include <random>
#include <stdexcept>

namespace relay {
namespace {
constexpr std::array depots{Vec{-13.35f,-5.65f},Vec{13.65f,4.45f},Vec{-13.8f,4.45f},Vec{13.7f,-5.4f}};
constexpr float pitch=0.25f;
constexpr float radius=0.085f;
}
Distribution distribution(std::vector<double> samples) {
    if (samples.empty()) return {};
    std::sort(samples.begin(),samples.end());
    auto n=samples.size();
    return {(samples[(n-1)/2]+samples[n/2])*0.5,samples[(n*95-1)/100],samples.back()};
}
Traffic::Traffic(const Map& map,std::size_t count,std::uint32_t seed)
    :grid_(build_space(map,true),deck,pitch,radius) {
    const int island=grid_.island(grid_.attach(map.spawn));
    if (island<1) throw std::invalid_argument("出生点没有可用的运输网格");
    for (int i=0;i<grid_.width()*grid_.height();++i)
        if (grid_.island(i)==island) available_.push_back(i);
    for (const auto p:depots) {
        float best=std::numeric_limits<float>::max();
        int cell=-1;
        for (auto i:available_) {
            const auto loc=grid_.position(i);
            auto delta=loc-p;
            if (dot(delta,delta)>=best) continue;
            if (std::any_of(fields_.begin(),fields_.end(),[&](const ai::FlowField& old) {
                return length(grid_.position(old.destination())-loc)<2.5f;
            })) continue;
            best=dot(delta,delta);
            cell=i;
        }
        if (cell<0) throw std::invalid_argument("可达区域过小，无法布置四座运输站");
        fields_.emplace_back(grid_,cell);
        ++builds_;
    }
    spawn(count,seed);
}
void Traffic::spawn(std::size_t count,std::uint32_t seed) {
    if (!count || count>capacity()) throw std::invalid_argument("当前地图可用的出生格不足");
    auto order=available_;
    std::mt19937 rng(seed);
    std::vector<ai::Mover> initial;
    initial.reserve(count);
    for (std::size_t i=0;i<count;++i) {
        const auto j=i+std::size_t(rng())%(order.size()-i);
        std::swap(order[i],order[j]);
        const Vec p=grid_.position(order[i]);
        const unsigned target=p.x<0?(p.z<0?1u:3u):(p.z<0?2u:0u);
        initial.push_back({p,{},target,0});
    }
    crowd_.emplace(grid_,std::move(initial));
}
bool Traffic::move_pad(unsigned group,Vec point) {
    if (group>=fields_.size()) return false;
    const int id=grid_.cell(point);
    if (id<0 || fields_.front().cost(id)<0) return false;
    for (unsigned i=0;i<fields_.size();++i)
        if (i!=group && length(grid_.position(id)-pad(i))<2.5f) return false;
    if (id!=fields_[group].destination()) {
        fields_[group]=ai::FlowField(grid_,id,weights_);
        ++builds_;
    }
    return true;
}
bool Traffic::avoid(std::optional<Vec> point) {
    if (point && !(std::abs(point->x)<=15 && std::abs(point->z)<=9)) return false;
    if (zone_==point) return true;
    std::vector<std::uint8_t> weights;
    if (point) {
        weights.assign(std::size_t(grid_.width())*grid_.height(),1);
        for (const auto i:available_) {
            const Vec d=grid_.position(i)-*point;
            if (dot(d,d)<=zone_radius*zone_radius) weights[i]=9;
        }
    }
    std::vector<ai::FlowField> next;
    for (const auto& field:fields_) next.emplace_back(grid_,field.destination(),weights);
    fields_.swap(next);
    weights_.swap(weights);
    zone_=point;
    builds_+=fields_.size();
    return true;
}
ai::CrowdStep Traffic::step(Solver method,sentinel::JobPool* pool) {
    return crowd_->step(grid_,fields_,method,pool);
}

Comparison Traffic::compare(unsigned ticks,unsigned warmup,std::size_t workers,std::stop_token stop) const {
    if (!ticks || ticks>2000 || warmup>2000 || !workers || workers>16)
        throw std::invalid_argument("invalid trial size");
    sentinel::JobPool workers_pool(workers);
    std::array<ai::Crowd,3> runs{crowd(),crowd(),crowd()};
    std::array<std::vector<double>,3> times;
    Comparison out{ticks,crowd().agents().size(),workers,{},true};
    for (auto& series:times) series.reserve(ticks);
    for (unsigned t=0;t<warmup+ticks;++t) {
        if (stop.stop_requested()) throw std::runtime_error("comparison cancelled");
        // Rotate execution order, exclude initialization and comparisons
        // from the measured interval, and compare every committed state.
        for (unsigned k=0;k<3;++k) {
            const auto i=(t+k)%3;
            auto measurement=runs[i].step(grid_,fields_,methods[i],&workers_pool);
            if (t>=warmup) {
                times[i].push_back(measurement.total_ms);
                out.trials[i].mean_checks+=double(measurement.stats.candidates);
            }
        }
        for (unsigned i=1;i<3;++i)
            if (!std::ranges::equal(runs[0].agents(),runs[i].agents())) out.equal=false;
    }
    for (unsigned i=0;i<3;++i) {
        out.trials[i].time=distribution(std::move(times[i]));
        out.trials[i].mean_checks/=ticks;
        out.trials[i].checksum=runs[i].checksum();
        if (out.trials[i].checksum!=out.trials[0].checksum) out.equal=false;
    }
    return out;
}
} // namespace relay
