#include "bridge.h"
#include "director.hpp"
#include "sentinel/core/job_pool.hpp"
#include <algorithm>
#include <memory>
#include <sstream>

namespace {
using namespace front;
using namespace front::tactics;

struct Episode {
    Battle battle;
    Driver driver;
    Situation state;
    explicit Episode(const Level& map,unsigned seed,Pilot pilot)
        :battle(variant(map,seed)),driver{pilot,seed},state(sense(battle)){}
    int outcome() const {
        if (battle.result()!=Result::running) return int(battle.result());
        return battle.tick()>=limit?3:0;
    }
    float play(int action) {
        auto hp=battle.hero().hp,core=battle.core(),kills=battle.stats().kills;
        // Training and deployment share the control horizon and simulation.
        for (unsigned j=0;j<interval && !outcome();++j)
            battle.step(driver.act(battle),{Maneuver(action),0});
        state=sense(battle);
        if (outcome()) state.mask={};
        const auto damage=hp-state.hp+core-state.core;
        const auto loss=battle.stats().kills-kills;
        const float terminal=outcome()==2?2.f:outcome()==1?-1.f:outcome()==3?-.5f:0.f;
        return terminal+.035f*float(damage)-.08f*float(loss);
    }
};
struct Batch {
    Missions maps;
    std::vector<std::unique_ptr<Episode>> rows;
    sentinel::JobPool pool;
    Batch(int n,int workers,std::string_view file)
        :maps(parse_levels(file)),rows(std::size_t(n)),pool(std::size_t(workers)){}
};
Batch* get(void* handle,int count) {
    auto* b=static_cast<Batch*>(handle);
    return b && count>0 && b->rows.size()==std::size_t(count)?b:nullptr;
}
}
extern "C" {
int tac_version(void){return 1;}
void* tac_create(int count,int workers,const char* json,int length) {
    if (!json || length<1 || length>=131072 || count<1 || count>256 || workers<1 || workers>16)
        return nullptr;
    try {return new Batch(count,workers,{json,std::size_t(length)});}
    catch (...) {return nullptr;}
}
void tac_destroy(void* handle){delete static_cast<Batch*>(handle);}
int tac_reset(void* handle,int count,const int32_t* rules) {
    auto* b=get(handle,count);
    if (!b || !rules) return 1;
    for (int i=0;i<count;++i) {
        const auto* p=rules+i*3;
        if (p[1]==-1) continue;
        if (p[0]<0 || p[1]<0 || p[1]>2 || p[2]<0 || p[2]>2) return 1;
    }
    try {
        b->pool.distribute(b->rows.size(),1,[&](auto from,auto to) {
            for (auto i=from;i<to;++i) {
                auto* p=rules+i*3;
                if (p[1]>=0) b->rows[i]=std::make_unique<Episode>(b->maps[p[1]],unsigned(p[0]),Pilot(p[2]));
            }
        });
        return 0;
    } catch (...) {return 2;}
}
int tac_read(void* handle,int count,float* obs,int32_t* masks) {
    auto* b=get(handle,count);
    if (!b || !obs || !masks) return 1;
    for (auto& row:b->rows) if (!row) return 1;
    for (auto& row:b->rows) {
        const auto& s=row->state;
        obs=std::copy(s.observation.begin(),s.observation.end(),obs);
        masks=std::copy(s.mask.begin(),s.mask.end(),masks);
    }
    return 0;
}
int tac_step(void* handle,int count,const int32_t* actions,float* rewards,int32_t* results) {
    auto* b=get(handle,count);
    if (!b || !actions || !rewards || !results) return 1;
    // Check every row before mutating any world.
    for (int i=0;i<count;++i) {
        auto& e=b->rows[i];
        if (!e || e->outcome() || actions[i]<0 || actions[i]>=5 || !e->state.mask[actions[i]]) return 1;
    }
    try {
        b->pool.distribute(b->rows.size(),1,[&](auto from,auto to){
            for (auto i=from;i<to;++i) {
                auto& e=*b->rows[i];
                rewards[i]=e.play(actions[i]);
                auto* r=results+i*5;
                r[0]=e.outcome();r[1]=int(e.battle.tick());r[2]=e.state.hp;
                r[3]=e.state.core;r[4]=e.battle.stats().kills;
            }
        });
        return 0;
    } catch (...) {return 2;}
}
int tac_predict(const char* model,int length,int count,const float* obs,
                const int32_t* masks,float* probabilities) {
    if (!model || length<1 || length>131072 || count<1 || count>65536 ||
        !obs || !masks || !probabilities) return 1;
    try {
        std::istringstream file(std::string(model,std::size_t(length)));
        auto policy=Policy::read(file);
        for (int i=0;i<count;++i) {
            Policy::Observation state;Policy::Mask mask;
            std::copy_n(obs,state.size(),state.begin());obs+=state.size();
            std::copy_n(masks,mask.size(),mask.begin());masks+=mask.size();
            auto p=policy(state,mask);
            probabilities=std::copy(p.probability.begin(),p.probability.end(),probabilities);
        }
        return 0;
    } catch (...) {return 1;}
}
} // extern C
