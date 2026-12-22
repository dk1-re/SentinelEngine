#include "sentinel/ai/crowd.hpp"
#include <bit>
#include <chrono>
#include <cmath>

namespace sentinel::ai {
namespace {
using physics::dot;
using physics::length;
using physics::unit;
using Timer=std::chrono::steady_clock;
constexpr float dt=1.0f/60;
constexpr std::size_t grain=128;
double ms(Timer::time_point a,Timer::time_point b) {
    return std::chrono::duration<double,std::milli>(b-a).count();
}
}

NeighbourIndex::NeighbourIndex(physics::Box bounds,float bin):bounds_(bounds),bin_(bin) {
    const auto span=bounds.hi-bounds.lo;
    const auto w=std::ceil(span.x/bin), h=std::ceil(span.z/bin);
    if (!(bin>0 && w>=1 && h>=1 && w*h<=2'000'000))
        throw std::invalid_argument("invalid spatial bin geometry");
    width_=int(w);
    height_=int(h);
    offsets_.resize(std::size_t(width_)*height_+1);
}
int NeighbourIndex::key(Vec p) const {
    if (!(p.x>=bounds_.lo.x && p.x<=bounds_.hi.x && p.z>=bounds_.lo.z && p.z<=bounds_.hi.z)) return -1;
    const Vec q=p-bounds_.lo;
    return std::min(int(q.z/bin_),height_-1)*width_+std::min(int(q.x/bin_),width_-1);
}

Crowd::Crowd(const NavGrid& grid,std::vector<Mover> initial)
    :current_(std::move(initial)),next_(current_.size()),bins_(grid.bounds(),reach),
     island_(current_.empty()?-1:grid.island(grid.attach(current_.front().at))),geometry_(grid.identity_) {
    if (island_<=0 || current_.size()>65'536) throw std::invalid_argument("invalid crowd or spawn");
    for (const auto& a:current_) {
        if (grid.island(grid.attach(a.at))!=island_ || !std::isfinite(a.velocity.x) ||
            !std::isfinite(a.velocity.z)) throw std::invalid_argument("invalid mover state");
    }
}

CrowdStep Crowd::step(const NavGrid& grid,std::span<const FlowField> fields,Solver solver,JobPool* pool) {
    const auto begin=Timer::now();
    if (grid.identity_!=geometry_) throw std::invalid_argument("crowd must be respawned for new geometry");
    if (solver<Solver::exhaustive || solver>Solver::parallel) throw std::invalid_argument("invalid solver");
    if (fields.size()<2 || fields.size()%2 || fields.size()>64) throw std::invalid_argument("routes need pairs");
    if (solver==Solver::parallel && !pool) throw std::invalid_argument("missing worker pool");
    for (const auto& field:fields) if (!field.matches(grid) || grid.island(field.destination())!=island_)
        throw std::invalid_argument("stale or disconnected route field");
    for (const auto& a:current_) if (a.group>=fields.size()) throw std::invalid_argument("missing route");
    const bool indexed=solver!=Solver::exhaustive;
    if (indexed) bins_.build(current_);
    parts_.resize((current_.size()+grain-1)/grain);
    const auto built=Timer::now();
    auto work=[&](std::size_t a,std::size_t b) {
        for (auto i=a;i<b;++i) {
            const auto start=i*grain;
            integrate(start,std::min(start+grain,current_.size()),grid,fields,indexed,i);
        }
    };
    if (solver==Solver::parallel) pool->parallel_for(parts_.size(),1,work);
    else work(0,parts_.size());
    CrowdStats stats{};
    for (const auto& part:parts_) {
        stats.candidates+=part.candidates;
        stats.neighbours+=part.neighbours;
        stats.contacts+=part.contacts;
        stats.unreachable+=part.unreachable;
        stats.deliveries+=part.deliveries;
    }
    stats.chunks=parts_.size();
    current_.swap(next_);
    ++tick_;
    const auto end=Timer::now();
    return {stats,ms(begin,built),ms(built,end),ms(begin,end)};
}

void Crowd::integrate(std::size_t first,std::size_t last,const NavGrid& grid,
                      std::span<const FlowField> fields,bool indexed,std::size_t chunk) {
    CrowdStats stats{};
    thread_local std::vector<std::size_t> near;
    for (auto i=first;i<last;++i) {
        const auto& a=current_[i];
        auto b=a;
        const auto delta=grid.position(fields[a.group].destination())-a.at;
        // A station accepts any courier within the pad, provided no wall
        // separates the courier and the station. Pair routes run both ways.
        if (dot(delta,delta)<0.95f*0.95f && !grid.space().ray(a.at,delta,length(delta))) {
            b.group^=1;
            ++b.arrivals;
        }
        stats.deliveries+=b.arrivals;
        const auto& field=fields[b.group];
        int cell=grid.cell(a.at);
        if (field.cost(cell)<0) cell=grid.attach(a.at);
        if (field.cost(cell)<0) {
            ++stats.unreachable;
            b.velocity={};
            next_[i]=b;
            continue;
        }
        const int first_hop=field.next(cell);
        const int second=field.next(first_hop);
        Vec target=grid.position(second);
        if (grid.space().sweep(a.at,grid.radius(),target-a.at)) {
            target=grid.position(first_hop);
            if (grid.space().sweep(a.at,grid.radius(),target-a.at)) target=grid.position(cell);
        }
        const auto forward=unit(target-a.at);
        const auto right=Vec{-forward.z,forward.x};
        const float speed=1.65f+0.09f*float(i%7);
        auto drive=forward*speed;
        near.clear();
        const auto consider=[&](std::size_t j) {
            if (j==i) return;
            ++stats.candidates;
            const Vec offset=current_[j].at-a.at;
            if (dot(offset,offset)<reach*reach) near.push_back(j);
        };
        if (indexed) {
            bins_.nearby(i,consider);
            // Floating-point sums use exactly the same order as the full scan.
            std::sort(near.begin(),near.end());
        } else {
            for (std::size_t j=0;j<current_.size();++j) consider(j);
        }
        stats.neighbours+=near.size();
        for (const auto j:near) {
            const auto offset=a.at-current_[j].at;
            const float d=length(offset);
            const auto normal=d>0.0001f?offset*(1/d):Vec{i<j?1.f:-1.f,0};
            const float pressure=std::max(0.f,grid.radius()*2.75f-d);
            drive=drive+normal*(pressure*7.5f);
            if (dot(forward,normal)<-0.55f && dot(forward,current_[j].velocity)<-0.1f)
                drive=drive+right*(2.1f*(reach-d));
        }
        const auto desired=a.velocity*0.60f+drive*0.40f;
        const float cap=speed*1.18f;
        const auto movement=dot(desired,desired)>cap*cap?unit(desired)*cap:desired;
        const auto motion=grid.space().slide(a.at,grid.radius(),movement*dt);
        b.at=motion.position;
        b.velocity=(b.at-a.at)*(1/dt);
        stats.contacts+=motion.contacts.size();
        next_[i]=b;
    }
    parts_[chunk]=stats;
}

std::uint64_t Crowd::checksum() const {
    std::uint64_t value=14695981039346656037ull;
    const auto mix=[&](std::uint64_t n) { value^=n; value*=1099511628211ull; };
    mix(tick_);
    for (const auto& a:current_) {
        for (float v:{a.at.x,a.at.z,a.velocity.x,a.velocity.z}) mix(std::bit_cast<std::uint32_t>(v));
        mix(a.group);
        mix(a.arrivals);
    }
    return value;
}
} // namespace sentinel::ai
