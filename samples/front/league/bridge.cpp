#include "bridge.h"
#include "match.hpp"
#include <sstream>
#include <algorithm>
#include <vector>
namespace {
using namespace front::league;
struct Batch {
    explicit Batch(int n):rows(std::size_t(n),reset({})),trial(rows){}
    std::vector<State> rows,trial;
};
Batch& get(void* ptr,int count) {
    if (!ptr || count<1 || count>4096) throw 1;
    auto& b=*static_cast<Batch*>(ptr);
    if (b.rows.size()!=std::size_t(count)) throw 1;
    return b;
}
}
extern "C" {
int arena_version(void){return 1;}
void* arena_create(int count) {
    try {return count>0 && count<=4096?new Batch(count):nullptr;} catch (...) {return nullptr;}
}
void arena_destroy(void* batch){delete static_cast<Batch*>(batch);}
int arena_predict(const char* model,int length,int count,const float* obs,
                  const int32_t* masks,float* probabilities) {
    if (!model || length<=0 || length>131072 || count<1 || count>65536 ||
        !obs || !masks || !probabilities) return 1;
    try {
        std::istringstream file(std::string(model,std::size_t(length)));
        auto policy=Policy::read(file);
        for (int i=0;i<count;++i) {
            Observation input;
            Mask mask;
            std::copy_n(obs,features,input.begin());obs+=features;
            std::copy_n(masks,moves,mask.begin());masks+=moves;
            auto p=policy(input,mask);
            probabilities=std::copy(p.probability.begin(),p.probability.end(),probabilities);
        }
        return 0;
    } catch (...) {return 1;}
}
int arena_reset(void* batch,int count,const int32_t* rules) {
    if (!rules) return 1;
    try {
        auto& b=get(batch,count);b.trial=b.rows;
        for (int i=0;i<count;++i) {
            auto p=rules+i*3;
            if (p[1]>=0) b.trial[i]=reset({std::uint32_t(p[0]),p[1],p[2]});
        }
        b.rows.swap(b.trial);
        return 0;
    } catch (...) {return 1;}
}
int arena_read(void* batch,int count,float* obs,int32_t* masks,int32_t* scripts) {
    if (!obs || !masks || !scripts) return 1;
    try {
        for (auto& s:get(batch,count).rows) for (int side=0;side<2;++side) {
            auto o=observe(s,side);auto mask=legal(s,side);
            obs=std::copy(o.begin(),o.end(),obs);
            masks=std::copy(mask.begin(),mask.end(),masks);
            for (int k=0;k<4;++k) *scripts++=s.outcome==Outcome::active?int(scripted(s,side,Script(k))):-1;
        }
        return 0;
    } catch (...) {return 1;}
}
int arena_step(void* batch,int count,const int32_t* actions,float* rewards,int32_t* stats) {
    if (!actions || !rewards || !stats) return 1;
    try {
        auto& b=get(batch,count);b.trial=b.rows;
        for (auto& state:b.trial) {
            auto t=step(state,{Move(actions[0]),Move(actions[1])});
            actions+=2;
            *rewards++=t.reward;*rewards++=-t.reward;
            *stats++=int(state.outcome);*stats++=state.turn;
            for (auto& m:state.mech) *stats++=m.score;
            for (auto& m:state.mech) *stats++=m.hp;
        }
        b.rows.swap(b.trial);
        return 0;
    } catch (...) {return 1;}
}
} // extern C
