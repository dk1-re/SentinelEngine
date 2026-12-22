#pragma once
#include "sentinel/ai/flow.hpp"
#include "sentinel/core/job_pool.hpp"
#include <array>
#include <stdexcept>

namespace sentinel::ai {

// Counting sort into contiguous bins. Entries refer to indices in the same
// immutable snapshot for the duration of a simulation tick.
class NeighbourIndex {
public:
    NeighbourIndex(physics::Box bounds,float bin);
    template<class Snapshot>
    void build(const Snapshot& input) {
        ids_.resize(input.size());
        keys_.resize(input.size());
        std::fill(offsets_.begin(),offsets_.end(),0);
        for (std::size_t i=0;i<input.size();++i) {
            const int id=key(input[i].at);
            if (id<0) throw std::out_of_range("neighbour outside world");
            keys_[i]=id;
            ++offsets_[id+1];
        }
        for (std::size_t i=1;i<offsets_.size();++i) offsets_[i]+=offsets_[i-1];
        cursor_=offsets_;
        for (std::size_t i=0;i<input.size();++i) ids_[cursor_[keys_[i]]++]=i;
    }
    // The caller filters by exact radius <= bin size. A bin is never
    // visited twice, even on an edge or in a one-cell scene.
    template<class Visit>
    void nearby(std::size_t index,Visit visit) const {
        int id=keys_.at(index);
        const int x=id%width_, z=id/width_;
        const int left=std::max(0,x-1), right=std::min(width_-1,x+1);
        for (int row=std::max(0,z-1);row<=std::min(height_-1,z+1);++row) {
            const auto end=offsets_[row*width_+right+1];
            for (auto k=offsets_[row*width_+left];k<end;++k) visit(ids_[k]);
        }
    }
private:
    int key(Vec p) const;
    physics::Box bounds_;
    float bin_;
    int width_,height_;
    std::vector<std::size_t> offsets_,cursor_,ids_;
    std::vector<int> keys_;
};

enum class Solver { exhaustive, indexed, parallel };
struct Mover {
    Vec at{},velocity{};
    unsigned group{}, arrivals{};
    bool operator==(const Mover&) const=default;
};
struct CrowdStats {
    std::uint64_t candidates{},neighbours{},contacts{},unreachable{},deliveries{};
    std::size_t chunks{};
};
struct CrowdStep {
    CrowdStats stats{};
    double index_ms{},motion_ms{},total_ms{};
};

// The two buffers double as the snapshot for reads and the commit point.
// Indices are permanent agent IDs. No ECS or scene mutation occurs on jobs.
class Crowd {
public:
    static constexpr float reach=0.46f;
    explicit Crowd(const NavGrid& grid,std::vector<Mover> initial);
    CrowdStep step(const NavGrid& grid,std::span<const FlowField> fields,
                   Solver solver,JobPool* pool=nullptr);
    std::span<const Mover> agents() const { return current_; }
    std::uint64_t tick() const { return tick_; }
    std::uint64_t checksum() const;
private:
    void integrate(std::size_t first,std::size_t last,const NavGrid& grid,
                   std::span<const FlowField> fields,bool indexed,std::size_t chunk);
    std::vector<Mover> current_,next_;
    NeighbourIndex bins_;
    std::vector<CrowdStats> parts_;
    std::uint64_t tick_{};
    const int island_;
    std::shared_ptr<const int> geometry_;
};
} // namespace sentinel::ai
