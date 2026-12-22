#include "sentinel/ai/navigation.hpp"

#include <algorithm>
#include <functional>
#include <queue>
#include <stdexcept>
#include <tuple>

namespace sentinel::ai {
namespace {
// Opposite edges differ by four. Diagonals are odd.
constexpr int dx[]{1,1,0,-1,-1,-1,0,1};
constexpr int dz[]{0,1,1,1,0,-1,-1,-1};
bool finite(Vec p) { return std::isfinite(p.x) && std::isfinite(p.z); }
struct Candidate {
    int f, h, index;
    bool operator>(const Candidate& rhs) const {
        return std::tie(f,h,index)>std::tie(rhs.f,rhs.h,rhs.index);
    }
};
// One scratch arena per calling thread. A query never yields or invokes
// user code, so reusing its heap is safe even for simultaneous callers.
struct Search {
    std::vector<int> cost,parent;
    std::vector<Candidate> heap;
    std::vector<Vec> raw;
    void reset(std::size_t count) {
        cost.assign(count,std::numeric_limits<int>::max());
        parent.resize(count);
        heap.clear();
        raw.clear();
    }
    void push(Candidate value) {
        heap.push_back(value);
        std::push_heap(heap.begin(),heap.end(),std::greater<>{});
    }
    Candidate pop() {
        std::pop_heap(heap.begin(),heap.end(),std::greater<>{});
        auto item=heap.back();
        heap.pop_back();
        return item;
    }
};
} // namespace

NavGrid::NavGrid(const physics::Space& space, physics::Box bounds, float step, float radius)
    : space_(space), bounds_(bounds), step_(step), radius_(radius) {
    const auto span=bounds.hi-bounds.lo;
    if (!(step>0)) throw std::invalid_argument("invalid cell size");
    const float w=std::floor(span.x/step), h=std::floor(span.z/step);
    if (!finite(span) || !(radius>0) || !std::isfinite(radius) ||
        !(w>=1 && h>=1 && w*h<=1'000'000)) throw std::invalid_argument("invalid navigation grid");
    width_=int(w);
    height_=int(h);
    bake();
}

void NavGrid::rebuild(const physics::Space& space) {
    NavGrid next(space,bounds_,step_,radius_);
    next.revision_=revision_+1;
    *this=std::move(next);
}

Vec NavGrid::center(int id) const {
    return bounds_.lo + Vec{float(id%width_)+0.5f,float(id/width_)+0.5f}*step_;
}

bool NavGrid::valid(Vec p) const {
    return finite(p) && bounds_.contains(physics::Box::around(p,{radius_,radius_}))
        && space_.overlaps(p,radius_).empty();
}

bool NavGrid::clear(Vec from, Vec to) const {
    return valid(from) && valid(to) && !space_.sweep(from,radius_,to-from);
}

int NavGrid::neighbor(int id, int d) const {
    const int x=id%width_+dx[d], z=id/width_+dz[d];
    return x<0 || z<0 || x>=width_ || z>=height_ ? -1 : z*width_+x;
}

int NavGrid::cell(Vec at) const {
    if (!finite(at)) return -1;
    const auto q=(at-bounds_.lo)*(1.0f/step_);
    if (q.x<0 || q.z<0 || q.x>=float(width_) || q.z>=float(height_)) return -1;
    const int id=int(q.z)*width_+int(q.x);
    return island(id)>0?id:-1;
}
Vec NavGrid::position(int id) const {
    if (id<0 || id>=width_*height_) throw std::out_of_range("navigation cell");
    return center(id);
}
int NavGrid::island(int id) const {
    return id>=0 && id<width_*height_?cells_[id].component:-1;
}

void NavGrid::bake() {
    const int count=width_*height_;
    cells_.resize(count);
    for (int i=0;i<count;++i) {
        if (valid(center(i))) { cells_[i].component=0; ++free_count_; }
    }
    auto open=[&](int id) { return id>=0 && cells_[id].component==0; };
    for (int i=0;i<count;++i) {
        if (!open(i)) continue;
        for (int d=0;d<4;++d) {
            const int j=neighbor(i,d);
            if (!open(j)) continue;
            if ((d&1) && (!open(neighbor(i,d-1)) || !open(neighbor(i,d+1)))) continue;
            if (space_.sweep(center(i),radius_,center(j)-center(i))) continue;
            cells_[i].edges |= static_cast<std::uint8_t>(1u<<d);
            cells_[j].edges |= static_cast<std::uint8_t>(1u<<(d+4));
        }
    }
    // Label islands once so queries for disconnected endpoints are O(1)
    // after attachment, even when an entire room is sealed.
    std::vector<int> queue;
    int island=0;
    for (int i=0;i<count;++i) {
        if (!open(i)) continue;
        cells_[i].component=++island;
        queue.assign(1,i);
        for (std::size_t k=0;k<queue.size();++k) {
            const int n=queue[k];
            for (int d=0;d<8;++d) {
                if (!(cells_[n].edges & (1u<<d))) continue;
                const int j=neighbor(n,d);
                if (open(j)) { cells_[j].component=island; queue.push_back(j); }
            }
        }
    }
}

int NavGrid::anchor(Vec at) const {
    const auto exact=cell(at);
    if (exact>=0 && at==center(exact)) return exact;
    if (!valid(at)) return -1;
    const int x=int((at.x-bounds_.lo.x)/step_), z=int((at.z-bounds_.lo.z)/step_);
    int best=-1;
    float nearest=std::numeric_limits<float>::max();
    for (int row=std::max(0,z-2);row<=std::min(height_-1,z+2);++row) {
        for (int col=std::max(0,x-2);col<=std::min(width_-1,x+2);++col) {
            const int index=row*width_+col;
            if (cells_[index].component<0) continue;
            const auto delta=center(index)-at;
            const auto dist=dot(delta,delta);
            if (dist<nearest && !space_.sweep(at,radius_,delta)) {
                best=index;
                nearest=dist;
            }
        }
    }
    return best;
}

std::optional<Vec> NavGrid::project(Vec from, Vec target) const {
    const auto a=anchor(from);
    if (a<0 || !finite(target)) return std::nullopt;
    const auto component=cells_[a].component;
    const auto b=anchor(target);
    if (b>=0 && cells_[b].component==component) return target;
    float nearest=std::numeric_limits<float>::max();
    std::optional<Vec> result;
    for (int i=0;i<width_*height_;++i) {
        if (cells_[i].component!=component) continue;
        const auto p=center(i);
        const auto distance=length(p-target);
        if (distance<nearest) { result=p; nearest=distance; }
    }
    return result;
}

Path NavGrid::find(Vec from, Vec to, std::size_t budget) const {
    Path path;
    path.revision=revision_;
    const int start=anchor(from), goal=anchor(to);
    if (start<0) { path.state=PathState::invalid_start; return path; }
    if (goal<0) { path.state=PathState::invalid_goal; return path; }
    if (cells_[start].component!=cells_[goal].component) return path;
    const auto heuristic=[&](int i) {
        const int x=std::abs(i%width_-goal%width_), z=std::abs(i/width_-goal/width_);
        return 10*std::max(x,z)+4*std::min(x,z);
    };
    thread_local Search scratch;
    scratch.reset(cells_.size());
    auto& costs=scratch.cost;
    auto& parent=scratch.parent;
    parent[start]=-1;
    costs[start]=0;
    scratch.push({heuristic(start),heuristic(start),start});
    while (!scratch.heap.empty()) {
        const auto [f,h,n]=scratch.pop();
        if (f-h!=costs[n]) continue;
        if (path.expanded==budget) { path.state=PathState::budget; return path; }
        ++path.expanded;
        if (n==goal) break;
        for (int d=0;d<8;++d) {
            if (!(cells_[n].edges & (1u<<d))) continue;
            const int j=neighbor(n,d);
            const int candidate=costs[n]+((d&1)?14:10);
            if (candidate>=costs[j]) continue;
            parent[j]=n;
            costs[j]=candidate;
            const int estimate=heuristic(j);
            scratch.push({candidate+estimate,estimate,j});
        }
    }
    if (costs[goal]==std::numeric_limits<int>::max()) return path;
    path.state=PathState::found;
    path.cost=costs[goal];
    auto& raw=scratch.raw;
    raw.push_back(to);
    for (int n=goal;n!=-1;n=parent[n]) raw.push_back(center(n));
    path.raw_points=raw.size()-1;
    path.points.push_back(from);
    // String-pull against the very same swept disk used to bake edges.
    // The reversed list allows us to try the most distant waypoint first.
    for (std::size_t end=raw.size();end>0;) {
        std::size_t i=0;
        while (i+1<end && space_.sweep(path.points.back(),radius_,raw[i]-path.points.back())) ++i;
        if (raw[i]!=path.points.back()) path.points.push_back(raw[i]);
        end=i;
    }
    return path;
}
} // namespace sentinel::ai
