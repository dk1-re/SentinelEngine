#include "front/tactics/director.hpp"
#include "front/tactics/bridge.h"
#include <gtest/gtest.h>
#include <algorithm>
#include <fstream>
#include <numeric>
#include <sstream>

namespace front::tactics {
namespace {
const auto folder=fs::path{u8"" RELAY_TEST_MAP}.parent_path()/"front";
const auto levels=missions(folder);
const auto brain=Brain::load(folder/"policies"/"squad.policy");
std::string asset(const fs::path& file) {
    std::ifstream in(folder/file,std::ios::binary);
    return {std::istreambuf_iterator<char>(in),{}};
}
Brain fixed(int choice) {
    std::ostringstream out;
    out<<"SE_POLICY 1 24 48 5\n";
    for (int i=0;i<48*25+48*5;++i) out<<"0 ";
    for (int i=0;i<5;++i) out<<(i==choice?10:0)<<' ';
    std::istringstream in(out.str());
    return {Policy::read(in),false};
}
TEST(Tactics, SeedZeroPreservesAuthoredBattle) {
    for (const auto& level:levels) {
        Battle a(level),b(variant(level,0));
        for (unsigned t=0;t<60;++t) {
            a.step(a.automatic());b.step(b.automatic(),{Maneuver::roles,0});
            ASSERT_EQ(a.checksum(),b.checksum());
        }
    }
}
TEST(Tactics, PerturbationsAreRepeatableClearAndSeparated) {
    for (const auto& m:levels) {
        const auto world=battlefield(m);
        for (unsigned i=1;i<=80;++i) {
            const auto a=variant(m,i),b=variant(m,i);
            for (unsigned w=0;w<a.waves.size();++w) for(unsigned j=0;j<a.waves[w].size();++j) {
                auto p=a.waves[w][j].at;
                ASSERT_EQ(p,b.waves[w][j].at);
                ASSERT_TRUE(world.overlaps(p,.9f).empty());
                ASSERT_GT(length(p-m.start),3.f);
                for(unsigned k=0;k<j;++k) ASSERT_GT(length(p-a.waves[w][k].at),2.f);
            }
        }
    }
    EXPECT_NE(Battle(variant(levels[0],1)).checksum(),Battle(variant(levels[0],2)).checksum());
}
TEST(Tactics, MaskRespectsObjectivesSightAndContacts) {
    Battle b(levels[1]);
    auto s=sense(b);
    EXPECT_EQ(s.active,b.alive());
    EXPECT_TRUE(s.defending);
    EXPECT_EQ(s.mask[4],1);
    EXPECT_EQ(s.mask[3],0);
    auto l=levels[0];l.waves.resize(1);l.waves.front().resize(1);
    Battle alone(l);
    EXPECT_EQ(sense(alone).mask,(Policy::Mask{1,1,0,0,0}));
    EXPECT_TRUE(std::ranges::all_of(s.observation,[](auto x){return std::isfinite(x);}));
}
TEST(Tactics, InvalidOrdersCannotConsumeAFrame) {
    Battle b(levels[0]);
    auto before=b.checksum();
    EXPECT_THROW(b.step({},{Maneuver::siege,0}),std::invalid_argument);
    EXPECT_THROW(b.step({},{Maneuver::roles,-2}),std::invalid_argument);
    EXPECT_THROW(b.step({},{Maneuver(999),0}),std::invalid_argument);
    EXPECT_EQ(b.checksum(),before);
}
TEST(Tactics, ActionSelectionHonorsMaskAndAbstainsOnTie) {
    Director engage(Mode::hybrid),blocked(Mode::hybrid),tie;
    Battle b(levels[1]),other(levels[0]);
    const auto policy=fixed(4);
    EXPECT_EQ(engage.advance(b,policy).tactic,Maneuver::siege);
    EXPECT_EQ(engage.last().reason,Reason::actor);
    EXPECT_EQ(blocked.advance(other,policy),Orders{});
    EXPECT_EQ(blocked.last().prediction.probability[4],0);
    EXPECT_EQ(tie.advance(b,fixed(-1)),Orders{});
    EXPECT_EQ(tie.last().reason,Reason::unsure);
    EXPECT_EQ(tie.stats().fallback,1u);
}
TEST(Tactics, DifferentTopologyAndMissingFileHaveDistinctDiagnostics) {
    ASSERT_TRUE(brain.policy);
    auto wrong=Brain::load(folder/"policies"/"final.policy");
    EXPECT_FALSE(wrong.policy);EXPECT_FALSE(wrong.missing);
    auto none=Brain::load(folder/"no-such.policy");
    EXPECT_FALSE(none.policy);EXPECT_TRUE(none.missing);
}
TEST(Tactics, OfflineAdaptiveModeRestoresExactSimulation) {
    Battle a(levels[2]),b(levels[2]);
    Director ai;
    for (int i=0;i<360;++i) {
        const auto input=a.automatic();
        a.step(input);b.step(input,ai.advance(b,{}));
        ASSERT_EQ(a.checksum(),b.checksum());
    }
    EXPECT_EQ(ai.stats().fallback,15u);
    EXPECT_FALSE(ai.stats().pressure);
}
TEST(Tactics, CommandIsStableUntilNextDecisionBoundary) {
    Battle b(levels[1]);
    Director ai(Mode::hybrid);
    const auto model=fixed(1);
    auto o=ai.advance(b,model);
    EXPECT_EQ(o.tactic,Maneuver::close);
    for (unsigned i=0;i<interval;++i) {
        ASSERT_EQ(ai.advance(b,{}),o);
        b.step({},o);
    }
    EXPECT_EQ(ai.stats().samples,1u);
    EXPECT_EQ(ai.advance(b,{}),Orders{});
    EXPECT_EQ(ai.last().tick,interval);EXPECT_EQ(ai.stats().samples,2u);
}
TEST(Tactics, ShadowDoesNotMutateAnyObservedFrame) {
    Battle a(variant(levels[1],7300000)),b(variant(levels[1],7300000));
    Director ai(Mode::shadow);
    Driver p{Pilot::cadet,7300000},q=p;
    while (a.result()==Result::running) {
        const auto o=ai.advance(b,brain);
        ASSERT_EQ(o,Orders{});
        a.step(p.act(a));b.step(q.act(b),o);
        ASSERT_EQ(a.checksum(),b.checksum());
    }
    EXPECT_GT(ai.stats().different,0u);EXPECT_EQ(ai.stats().committed,0u);
    EXPECT_FALSE(ai.advance(b,brain).tempo);
    EXPECT_EQ(sense(b).mask,Policy::Mask{});
}
TEST(Tactics, PressureUsesDwellAndStepsBackThroughNeutral) {
    Regulator r;
    r.update(119,150,180);EXPECT_EQ(r.tempo,0);
    r.update(120,150,180);EXPECT_EQ(r.tempo,1);
    r.update(240,110,180);EXPECT_EQ(r.tempo,1);
    r.update(360,70,180);EXPECT_EQ(r.tempo,0);
    r.update(480,70,130);EXPECT_EQ(r.tempo,0);
    r.update(600,70,90);EXPECT_EQ(r.tempo,-1);
    r.update(720,70,90);EXPECT_EQ(r.tempo,-1);
    r.update(840,70,90);EXPECT_EQ(r.tempo,0);
}
TEST(Tactics, WindupTimingCannotBeRewrittenInFlight) {
    Level l;l.start={0,0};l.waves={{{Role::hunter,{0,5}}}};
    Battle slow(l),fast(l);
    for (int i=0;i<32;++i) {
        slow.step({},{Maneuver::roles,-1});fast.step({},{Maneuver::roles,1});
    }
    ASSERT_EQ(slow.agents()[0].windup,28);
    ASSERT_EQ(fast.agents()[0].windup,18);
    for (int i=0;i<18;++i) {
        slow.step({},{Maneuver::roles,1});fast.step({},{Maneuver::roles,-1});
    }
    EXPECT_EQ(slow.agents()[0].windup,10);EXPECT_TRUE(slow.shots().empty());
    EXPECT_EQ(fast.agents()[0].cooldown,88);EXPECT_EQ(fast.shots().size(),1u);
    EXPECT_EQ(slow.hero().maximum,fast.hero().maximum);
}
TEST(Tactics, CriticalReactorTakesPriorityOverModel) {
    Level l;l.task=Objective::defend;l.start={10,6};l.duration=1800;
    l.waves={{{Role::gunner,{0,-5}},{Role::gunner,{0,5}},{Role::gunner,{-5,0}}}};
    Battle b(l);
    while (b.core()>40 && b.result()==Result::running) b.step({});
    ASSERT_TRUE(b.core()<=40 && b.core()>0);
    Director ai(Mode::hybrid);
    EXPECT_EQ(ai.advance(b,fixed(1)).tactic,Maneuver::siege);
    EXPECT_EQ(ai.last().reason,Reason::critical);
    EXPECT_FALSE(ai.last().inferred);
    EXPECT_EQ(sense(b).mask,(Policy::Mask{0,0,0,0,1}));
}
TEST(Tactics, BetweenWavesDoesNotInvokeModel) {
    Level l;l.waves={{{Role::hunter,{0,3}}},{{Role::gunner,{0,-4}}}};
    Battle b(l);
    for (int i=0;i<70 && b.alive();++i) b.step(b.automatic());
    ASSERT_FALSE(b.alive());
    Director ai;
    EXPECT_EQ(ai.advance(b,brain),Orders{});
    EXPECT_EQ(ai.last().reason,Reason::idle);
    EXPECT_EQ(ai.stats().inferred,0u);
}
TEST(Tactics, AdaptiveDefenseUsesBothTemposAndPreservesBookkeeping) {
    Battle b(variant(levels[1],7300000));
    Driver p{Pilot::cadet,7300000};
    Director ai;
    while (b.result()==Result::running) b.step(p.act(b),ai.advance(b,brain));
    const auto& s=ai.stats();
    EXPECT_GT(s.relief,0u);EXPECT_GT(s.pressure,0u);EXPECT_GT(s.forced,0u);
    EXPECT_EQ(s.samples,(b.tick()+interval-1)/interval);
    EXPECT_EQ(std::accumulate(s.actions.begin(),s.actions.end(),0u),s.samples);
    EXPECT_LE(s.committed+s.forced+s.fallback,s.samples);
}
TEST(Tactics, PilotRoutesAroundCoverAtItsOwnClearance) {
    for (auto seed:{6200001u,6200009u}) {
        Battle b(variant(levels[seed==6200001u?2:0],seed));
        Driver p{Pilot::line,seed};
        while (b.result()==Result::running && b.tick()<limit) b.step(p.act(b));
        EXPECT_NE(b.result(),Result::running);
        ASSERT_TRUE(p.navigation);
        EXPECT_EQ(p.navigation->radius(),b.hero().radius());
    }
}
const auto json=asset("sectors.json");
using Handle=std::unique_ptr<void,decltype(&tac_destroy)>;
Handle worlds(int n,int workers) {
    return Handle(tac_create(n,workers,json.data(),int(json.size())),tac_destroy);
}
TEST(TacticsABI, RejectsInvalidBoundsAndMissingResets) {
    EXPECT_EQ(tac_version(),1);EXPECT_FALSE(worlds(0,1));EXPECT_FALSE(worlds(1,0));
    EXPECT_FALSE(worlds(257,1));EXPECT_FALSE(worlds(1,17));
    EXPECT_FALSE(tac_create(1,1,"{}",2));EXPECT_FALSE(tac_create(1,1,nullptr,9));
    auto h=worlds(1,1);ASSERT_TRUE(h);
    float obs[24];int mask[5];
    EXPECT_EQ(tac_read(h.get(),1,obs,mask),1);
    EXPECT_EQ(tac_read(h.get(),2,obs,mask),1);
    EXPECT_EQ(tac_reset(h.get(),1,nullptr),1);
}
TEST(TacticsABI, BadLastRowCannotAdvanceOrResetEarlierRows) {
    auto h=worlds(2,2);ASSERT_TRUE(h);
    int rules[]{7,1,2,9,0,0};
    ASSERT_EQ(tac_reset(h.get(),2,rules),0);
    std::array<float,48> old{},after{};
    int mask[10],out[10],actions[]{0,4};float reward[2];
    ASSERT_EQ(tac_read(h.get(),2,old.data(),mask),0);
    EXPECT_EQ(tac_step(h.get(),2,actions,reward,out),1);
    rules[0]=77;rules[4]=5;
    EXPECT_EQ(tac_reset(h.get(),2,rules),1);
    ASSERT_EQ(tac_read(h.get(),2,after.data(),mask),0);
    EXPECT_EQ(old,after);
    actions[1]=1;
    ASSERT_EQ(tac_step(h.get(),2,actions,reward,out),0);
    EXPECT_EQ(out[1],24);EXPECT_EQ(out[6],24);
    rules[1]=-1;rules[4]=1;
    ASSERT_EQ(tac_reset(h.get(),2,rules),0);
    ASSERT_EQ(tac_step(h.get(),2,actions,reward,out),0);
    EXPECT_EQ(out[1],48);EXPECT_EQ(out[6],24);
}
TEST(TacticsABI, SerialAndParallelSteppingAgreeWithGame) {
    auto a=worlds(3,1),b=worlds(3,3);ASSERT_TRUE(a && b);
    int rules[]{114,1,1,115,2,0,116,0,2};
    for (void* h:{a.get(),b.get()}) ASSERT_EQ(tac_reset(h,3,rules),0);
    Driver driver{Pilot::line,114};
    Battle game(variant(levels[1],114));
    for (int i=0;i<10;++i) {
        int cmd[]{i%2?1:4,1,0};
        std::array<int,15> first{},second{},mask{};
        std::array<float,3> reward{},other{};
        std::array<float,72> obs{},obs2{};
        ASSERT_EQ(tac_step(a.get(),3,cmd,reward.data(),first.data()),0);
        ASSERT_EQ(tac_step(b.get(),3,cmd,other.data(),second.data()),0);
        for (unsigned k=0;k<interval;++k) game.step(driver.act(game),{Maneuver(cmd[0]),0});
        EXPECT_EQ(first,second);EXPECT_EQ(reward,other);
        ASSERT_EQ(tac_read(a.get(),3,obs.data(),mask.data()),0);
        ASSERT_EQ(tac_read(b.get(),3,obs2.data(),mask.data()),0);
        EXPECT_EQ(obs,obs2);
        auto scene=sense(game);
        EXPECT_TRUE(std::ranges::equal(scene.observation,std::span(obs).first<24>()));
        EXPECT_EQ(first[2],game.hero().hp);EXPECT_EQ(first[3],game.core());
    }
}
TEST(TacticsABI, TerminalRowsRequireExplicitReset) {
    auto h=worlds(1,1);ASSERT_TRUE(h);
    int rules[]{7300000,1,0};int a=0,stats[5]{};float reward;
    ASSERT_EQ(tac_reset(h.get(),1,rules),0);
    for (int i=0;i<75 && !stats[0];++i) {
        int mask[5];float obs[24];
        ASSERT_EQ(tac_read(h.get(),1,obs,mask),0);
        a=mask[0]?0:4;
        ASSERT_EQ(tac_step(h.get(),1,&a,&reward,stats),0);
    }
    EXPECT_GT(stats[0],0);EXPECT_EQ(tac_step(h.get(),1,&a,&reward,stats),1);
    std::array<int,5> mask{};float obs[24];
    ASSERT_EQ(tac_read(h.get(),1,obs,mask.data()),0);
    EXPECT_EQ(mask,Policy::Mask{});
}
TEST(TacticsABI, ExportMatchesDeploymentAndRejectsCorruptInputs) {
    const auto bytes=asset("policies/squad.policy");
    const auto s=sense(Battle(levels[1]));
    auto m=s.mask;
    std::array<float,5> probs{};
    ASSERT_TRUE(brain.policy);
    auto predict=[&](){return tac_predict(bytes.data(),int(bytes.size()),1,s.observation.data(),m.data(),probs.data());};
    ASSERT_EQ(predict(),0);
    EXPECT_EQ(probs,(*brain.policy)(s.observation,s.mask).probability);
    EXPECT_NEAR(std::accumulate(probs.begin(),probs.end(),0.f),1.f,1e-6f);
    EXPECT_EQ(tac_predict(bytes.data(),14,1,s.observation.data(),m.data(),probs.data()),1);
    m={};EXPECT_EQ(predict(),1);
}
} // namespace
} // namespace front::tactics
