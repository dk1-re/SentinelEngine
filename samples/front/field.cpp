#include "field.hpp"
#include <bit>
#include <charconv>
#include <chrono>
#include <iomanip>
#include <iostream>
#include <cmath>

namespace front {
namespace {
constexpr float range=8;
constexpr float lane=1.92f;
unsigned valid(unsigned n) {
    if (n<2 || n>Field::limit) throw std::invalid_argument("combatants must be in [2,4096]");
    return n;
}
Vec limit_length(Vec d,float maximum) {
    const float squared=dot(d,d);
    return squared>maximum*maximum?d*(maximum/std::sqrt(squared)):d;
}
}
Field::Field(unsigned count,std::size_t pool_size):snapshot_(valid(count)),next_(count),damage_(count),
    beams_(pool_size?pool_size:count) {
    rows_=std::max(2,int(std::sqrt(float(count)*.77f)));
    columns_=(int(count)+2*rows_-1)/(2*rows_);
    half_={lane*float(columns_)+3.4f,lane*float(rows_)*.5f+.65f};
    // A one-cell border lets the inner loop read all nine cells without branches.
    stride_=int(2*half_.x/range)+3;
    first_.resize(std::size_t(stride_)*(int(2*half_.z/range)+3));
    for (unsigned i=0;i<count;++i) {
        auto e=ecs_.create();
        snapshot_[i]=spawn(i,0);
        ecs_.emplace<Fighter>(e,snapshot_[i]);
        ecs_.emplace<Order>(e);
        ++counters_.active[i%2];
    }
}
Fighter Field::spawn(unsigned i,unsigned wave) const {
    const unsigned side=i%2;
    const auto rank=int(i/2);
    float sign=side?-1.f:1.f;
    auto hash=(i+1)*2654435761u+wave*1103515245u;
    float x=wave?half_.x-1-float(hash%700)*.001f:2.35f+float(rank/rows_)*lane;
    float z=(float(rank%rows_)+.5f-.5f*float(rows_))*lane+float(hash%31)*.016f-.24f;
    return {{-sign*x,z},{sign,0},90,int(hash%36),0,0,side};
}
int Field::cell(Vec p) const {
    return 1+int((p.x+half_.x)/range)+stride_*(1+int((p.z+half_.z)/range));
}
void Field::plan(unsigned i,const Fighter& f,Order& order,bool all) const {
    order={};
    if (f.respawn) return;
    // Stable secondary key makes results independent of bucket traversal order.
    int enemy=-1,nearby=-1;
    float best=range*range,near=1.70f*1.70f;
    auto consider=[&](int j) {
        if (unsigned(j)==i || snapshot_[j].respawn) return;
        ++order.tests;
        const Vec delta=snapshot_[j].at-f.at;
        const float d=dot(delta,delta);
        if (d>range*range) return;
        if (snapshot_[j].side!=f.side && (d<best || (d==best && (enemy<0 || j<enemy)))) {
            enemy=j;
            best=d;
        }
        if (d<near || (d==near && j<nearby)) {
            nearby=j;
            near=d;
        }
    };
    if (all) {
        for (int j=0;j<int(snapshot_.size());++j) consider(j);
    } else {
        const auto center=cell(f.at);
        for (int z=-1;z<=1;++z)
            for (int x=-1;x<=1;++x)
                for (int j=first_[center+x+stride_*z];j!=-1;j=next_[j]) consider(j);
    }
    const float sign=f.side?-1.f:1.f;
    Vec dir{sign,0};
    const float flank=((i/2)%2)?1.f:-1.f;
    float home_z=(float(int(i/2)%rows_)+.5f-.5f*float(rows_))*lane;
    Vec speed{sign*3.8f,std::clamp((home_z-f.at.z)*.6f,-2.f,2.f)};
    if (enemy>=0) {
        if (best>.00001f) dir=(snapshot_[enemy].at-f.at)*(1/std::sqrt(best));
        Vec side{-dir.z,dir.x};
        auto spacing=4.f+float(i%5)*.4f;
        speed=dir*std::clamp((std::sqrt(best)-spacing)*1.2f,-2.3f,3.4f)+side*flank*1.22f;
        if (!f.cooldown) order.target=enemy;
    } else if (sign*f.at.x>half_.x*.5f) {
        speed.x=-sign*2;
    }
    if (nearby>=0) {
        auto push=f.at-snapshot_[nearby].at;
        speed=speed+push*(4.6f*(1.70f-std::sqrt(near))/std::max(.01f,std::sqrt(near)));
    }
    order.velocity=limit_length(speed,4.6f);
    order.aim=dir;
}
void Field::step(Solver mode,sentinel::JobPool* jobs) {
    if (mode==Solver::parallel && !jobs) throw std::invalid_argument("parallel solver requires workers");
    if (mode!=Solver::scan) {
        std::fill(first_.begin(),first_.end(),-1);
        for (int i=0;i<int(snapshot_.size());++i) if (!snapshot_[i].respawn) {
            auto& head=first_[cell(snapshot_[i].at)];
            next_[i]=head;
            head=i;
        }
    }
    auto work=[&](sentinel::Entity e,const Fighter& unit,Order& order) {
        plan(e.index,unit,order,mode==Solver::scan);
    };
    if (mode==Solver::parallel) ecs_.parallel_each<Fighter,Order>(*jobs,64,work);
    else ecs_.each<Fighter,Order>(work);
    // Resolve damage in stable entity order. A unit killed in this step can
    // still fire a shot it had already planned at the start of the step.
    beams_.erase_if([](auto& bolt){return --bolt.life==0;});
    std::fill(damage_.begin(),damage_.end(),0);
    counters_.queries=0;
    ecs_.each<Order>([&](sentinel::Entity,const Order& o) {
        counters_.queries+=o.tests;
        if (o.target>=0) damage_[o.target]+=18;
    });
    ecs_.each<Order>([&](sentinel::Entity e,const Order& o) {
        if (o.target<0) return;
        const auto& hit=snapshot_[o.target];
        const auto& src=snapshot_[e.index];
        beams_.acquire(Pulse{src.at,hit.at,src.side,7,damage_[o.target]>=hit.hp});
        ++counters_.shots;
    });
    ++counters_.step;
    counters_.active={};
    ecs_.each<Fighter,Order>([&](sentinel::Entity e,Fighter& f,const Order& order) {
        const auto i=e.index;
        if (f.respawn) {
            if (--f.respawn==0) f=spawn(i,counters_.step);
        } else {
            f.at=f.at+order.velocity*(1.f/60);
            f.at.x=std::clamp(f.at.x,.70f-half_.x,half_.x-.70f);
            f.at.z=std::clamp(f.at.z,.70f-half_.z,half_.z-.70f);
            f.axis=order.aim;
            f.cooldown=order.target>=0?29+int(i%11):std::max(0,f.cooldown-1);
            f.flash=damage_[i]?4:std::max(0,f.flash-1);
            f.hp=std::max(0,f.hp-damage_[i]);
            if (!f.hp) {
                f.respawn=90+int(i%17);
                ++counters_.kills[1-f.side];
            }
        }
        if (!f.respawn) ++counters_.active[f.side];
        snapshot_[i]=f;
    });
}
std::uint64_t Field::digest() const {
    std::uint64_t hash=14695981039346656037ull;
    auto mix=[&](std::uint64_t n){hash=(hash^n)*1099511628211ull;};
    for (const auto& f:snapshot_) {
        for (auto a:{f.at.x,f.at.z,f.axis.x,f.axis.z}) mix(std::bit_cast<std::uint32_t>(a));
        mix(f.hp);mix(f.cooldown);mix(f.respawn);mix(f.flash);mix(f.side);
    }
    mix(counters_.step);mix(counters_.shots);mix(counters_.kills[0]);mix(counters_.kills[1]);
    return hash;
}
namespace {
unsigned argument(const char* value,unsigned high) {
    std::string_view str(value);
    unsigned n{};
    auto result=std::from_chars(str.data(),str.data()+str.size(),n);
    if (result.ec!=std::errc{} || result.ptr!=str.data()+str.size() || n<2 || n>high)
        throw std::invalid_argument("invalid count or steps");
    return n;
}
}
int field_trace() {
    sentinel::JobPool jobs(4);
    Field a(512),b(512);
    for (unsigned t=1;t<=480;++t) {
        a.step(Solver::grid);
        b.step(Solver::parallel,&jobs);
        if (!std::ranges::equal(a.units(),b.units()) || a.counters()!=b.counters()) return 1;
        if (t%30==0) std::cout<<"step="<<t<<" units=512 shots="<<b.counters().shots
            <<" score="<<b.counters().kills[0]<<"/"<<b.counters().kills[1]
            <<" pool="<<b.beams().size()<<" digest="<<std::hex<<b.digest()<<std::dec<<'\n';
    }
    if (!b.counters().kills[0] || !b.counters().kills[1] || b.beams().dropped()) return 1;
    std::cout<<"battle=complete\n";
    return 0;
}
int field_cli(bool stress,int argc,char** argv) {
    const auto count=argc>=3?argument(argv[2],Field::limit):1024u;
    const auto steps=argc>=4?argument(argv[3],stress?36000u:600u):(stress?1800u:90u);
    const unsigned warm=stress?0:12;
    sentinel::JobPool pool(4);
    Field slow(count),serial(count),parallel(count);
    std::array<Field*,3> variants{&slow,&serial,&parallel};
    std::array<std::vector<double>,3> times;
    std::array<std::uint64_t,3> totals{};
    const unsigned first=stress?1:0;
    using Clock=std::chrono::steady_clock;
    for (unsigned i=0;i<warm+steps;++i) {
        // Rotate the leading variant. Comparison and hashing are outside timing.
        for (unsigned k=0;k<3-first;++k) {
            const unsigned j=first+(i+k)%(3-first);
            auto start=Clock::now();
            variants[j]->step(Solver(j),&pool);
            auto elapsed=std::chrono::duration<double,std::milli>(Clock::now()-start).count();
            if (i>=warm) {
                times[j].push_back(elapsed);
                totals[j]+=variants[j]->counters().queries;
            }
        }
        for (unsigned j=first;j<2;++j) {
            const auto& other=*variants[j];
            if (!std::ranges::equal(other.units(),parallel.units()) || other.digest()!=parallel.digest() ||
                other.beams().size()!=parallel.beams().size()) {
                std::cerr<<"divergent step "<<i+1<<" variant "<<j<<'\n';
                return 1;
            }
        }
    }
    std::cout<<"mode,agents,workers,warmup,steps,median_ms,p95_ms,candidates_per_step,shots,kills,pool_peak,dropped,digest,match\n";
    constexpr std::array names{"scan","grid","parallel"};
    for (unsigned j=first;j<3;++j) {
        auto& t=times[j];
        std::ranges::sort(t);
        auto& v=*variants[j];
        const auto& c=v.counters();
        std::cout<<names[j]<<','<<count<<','<<(j==2?4:1)<<','<<warm<<','<<steps<<','<<std::fixed<<std::setprecision(4)
                 <<t[(steps-1)/2]<<','<<t[(steps*95-1)/100]<<','<<totals[j]/steps<<','<<c.shots<<','
                 <<c.kills[0]+c.kills[1]<<','<<v.beams().peak()<<','<<v.beams().dropped()<<','
                 <<std::hex<<v.digest()<<std::dec<<",yes\n";
    }
    return 0;
}
} // namespace front
