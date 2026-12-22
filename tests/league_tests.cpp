#include "front/league/lab.hpp"
#include "front/league/bridge.h"
#include <gtest/gtest.h>
#include <algorithm>
#include <fstream>
#include <memory>
#include <limits>
#include <numeric>
#include <sstream>

namespace front::league {
namespace {
const auto assets=fs::path{u8"" RELAY_TEST_MAP}.parent_path()/"front"/"policies";
State meet() {
    auto s=reset({1,0,9});
    s.mech[0].at=cell(5,4);s.mech[1].at=cell(7,4);s.beacon=cell(6,4);
    return s;
}
TEST(Duel,EverySpawnAndBeaconIsReachable) {
    for (int map=0;map<maps;++map) {
        auto& b=board(map);
        for (int p=0;p<cells;++p) if (!b.wall[p]) {
            for (int row=2;row<=6;++row) EXPECT_LT(b.steps[p][cell(6,row)],255);
            for (int q=0;q<cells;++q) EXPECT_EQ(b.sight[p][q],b.sight[q][p]);
        }
        for (unsigned seed=0;seed<100;++seed) {
            auto s=reset({seed,map,9});
            EXPECT_FALSE(b.wall[s.mech[0].at]);EXPECT_FALSE(b.wall[s.mech[1].at]);
        }
    }
}
TEST(Duel,RepairedGatesAreSymmetricAndShortenWestApproach) {
    auto& a=board(3);auto& b=board(4);
    EXPECT_GT(a.steps[cell(1,4)][cell(6,4)],a.steps[cell(11,4)][cell(6,4)]);
    EXPECT_EQ(b.steps[cell(1,4)][cell(6,4)],b.steps[cell(11,4)][cell(6,4)]);
    for (int id=0;id<cells;++id) EXPECT_EQ(b.wall[id],b.wall[cell(12-x(id),y(id))]);
}
TEST(Duel,IllegalMovesNeverPartiallyApply) {
    auto s=reset({});auto original=s;
    EXPECT_THROW(step(s,{Move::hunt,Move::fire}),std::invalid_argument);
    EXPECT_THROW(step(s,{Move(-1),Move::claim}),std::invalid_argument);
    EXPECT_EQ(s,original);
    EXPECT_THROW(reset({0,0,0}),std::invalid_argument);
    EXPECT_THROW(reset({0,5,9}),std::out_of_range);
    EXPECT_THROW(observe(s,-1),std::invalid_argument);
}
TEST(Duel,JointMovementResolvesContestedCellsAndSwaps) {
    auto s=meet();auto before=s.mech;
    EXPECT_TRUE(step(s,{Move::claim,Move::claim}).collision);
    EXPECT_EQ(s.mech[0].at,before[0].at);EXPECT_EQ(s.mech[1].at,before[1].at);
    s.mech[1].at=cell(6,4);
    EXPECT_TRUE(step(s,{Move::hunt,Move::hunt}).collision);
    EXPECT_EQ(s.mech[1].at,cell(6,4));
}
TEST(Duel,GuardReflectsFireButPulseBypassesGuard) {
    auto s=meet();
    auto a=step(s,{Move::fire,Move::guard});
    EXPECT_EQ(a.damage[0],1);EXPECT_EQ(a.damage[1],0);EXPECT_TRUE(a.reflected[1]);
    EXPECT_FALSE(legal(s,0)[int(Move::fire)]);
    EXPECT_FALSE(legal(s,1)[int(Move::guard)]);
    auto b=step(s,{Move::guard,Move::pulse});
    EXPECT_EQ(b.damage[0],2);EXPECT_FALSE(b.reflected[0]);
    EXPECT_TRUE(legal(s,0)[int(Move::fire)]);
    EXPECT_FALSE(legal(s,1)[int(Move::pulse)]);
}
TEST(Duel,CoverBlocksShotsEvenAtCloseRange) {
    auto s=meet();
    s.mech[0].at=cell(3,2);s.mech[1].at=cell(5,2);
    EXPECT_FALSE(legal(s,0)[int(Move::fire)]);
    EXPECT_FALSE(legal(s,1)[int(Move::pulse)]);
    EXPECT_EQ(observe(s,0)[14],0);
}
TEST(Duel,DoubleKnockoutUsesObjectiveScore) {
    for (int lead=0;lead<=1;++lead) {
        auto s=meet();
        s.mech[0].hp=s.mech[1].hp=2;s.mech[0].score=lead;
        auto t=step(s,{Move::fire,Move::fire});
        EXPECT_EQ(s.outcome,lead?Outcome::blue:Outcome::draw);
        EXPECT_EQ(t.damage[0],2);EXPECT_EQ(t.damage[1],2);
        EXPECT_EQ(t.reward,float(lead));
        EXPECT_THROW(step(s,{Move::fire,Move::fire}),std::logic_error);
        EXPECT_EQ(legal(s,1),Mask{});
    }
}
TEST(Duel,ControlWinAndRelocation) {
    auto s=meet();
    s.mech[1].at=cell(11,4);s.turn=11;
    auto t=step(s,{Move::claim,Move::hunt});
    EXPECT_EQ(t.points[0],1);EXPECT_TRUE(t.relocated);EXPECT_NE(s.beacon,cell(6,4));
    s.mech[0].at=s.beacon;s.mech[0].score=8;
    step(s,{Move::claim,Move::claim});
    EXPECT_EQ(s.outcome,Outcome::blue);
}
TEST(Duel,TimeLimitIsATerminalRule) {
    auto s=meet();s.turn=turn_limit-1;
    s.mech[0].hp=7;s.mech[0].score=3;
    step(s,{Move::claim,Move::claim});
    EXPECT_EQ(s.outcome,Outcome::blue);
    EXPECT_EQ(s.turn,turn_limit);
}
TEST(Duel,AllScriptPairsTerminateWithValidStates) {
    for (int map=0;map<maps;++map) for (int i=0;i<4;++i) for (int j=0;j<4;++j) {
        auto log=play({832,map,9},{nullptr,Script(i)},{nullptr,Script(j)});
        EXPECT_TRUE(log.size()<=turn_limit+1 && log.size()>1);
        EXPECT_NE(log.back().state.outcome,Outcome::active);
        for (auto& f:log) {
            auto& s=f.state;
            EXPECT_NE(s.mech[0].at,s.mech[1].at);
            for (auto& m:s.mech) {
                EXPECT_FALSE(board(map).wall[m.at]);
                EXPECT_GE(m.hp,0);EXPECT_LE(m.score,s.rules.goal);
            }
        }
    }
}
TEST(Policy,MaskedSoftmaxAndInvalidObservation) {
    auto p=load(assets/"final.policy");
    auto a=p(Observation{},Mask{0,0,1,0,0,0});
    EXPECT_EQ(a.action,2u);EXPECT_EQ(a.probability[2],1.f);
    EXPECT_THROW(p(Observation{},Mask{}),std::invalid_argument);
    Observation bad{};bad[7]=std::numeric_limits<float>::quiet_NaN();
    EXPECT_THROW(p(bad,Mask{1}),std::invalid_argument);
}
TEST(Policy,RejectsWrongTopologyBrokenWeightsAndJunk) {
    for (auto text:{"SE_POLICY 2 32 48 6","SE_POLICY 1 4 48 6","SE_POLICY 1 32 48 6 nan",
                    "SE_POLICY 1 32 48 6 101","SE_POLICY 1 32 48 6 0 0 0"}) {
        std::istringstream stream(text);
        EXPECT_THROW(Policy::read(stream),std::invalid_argument);
    }
    std::ifstream file(assets/"final.policy");
    auto text=std::string(std::istreambuf_iterator<char>(file),{});
    std::istringstream extra(text+" 0");
    EXPECT_THROW(Policy::read(extra),std::invalid_argument);
}
TEST(Policy,CheckpointsChooseLegalActionsWithNormalizedProbabilities) {
    for (auto name:{"initial","middle","final"}) {
        auto p=load(assets/(std::string(name)+".policy"));
        auto log=play({111,2,9},{&p},{&p});
        for (std::size_t i=1;i<log.size();++i) for (int k=0;k<2;++k) {
            auto& prediction=log[i].info[k];
            auto mask=legal(log[i-1].state,k);
            auto& probs=prediction.probability;
            EXPECT_NEAR(std::accumulate(probs.begin(),probs.end(),0.f),1.f,1e-5f);
            EXPECT_TRUE(mask[prediction.action]);
            for (int j=0;j<moves;++j) {
                if (!mask[j]) {
                    EXPECT_EQ(probs[j],0.f);
                }
            }
        }
    }
}
TEST(Policy,SwappingIdenticalControllersCancelsSideAdvantage) {
    auto p=load(assets/"final.policy");
    auto r=series({&p},{&p},{800000,3,9},8);
    EXPECT_EQ(r.games(),16);EXPECT_EQ(r.wins,r.losses);
    EXPECT_THROW(series({&p},{&p},{},0),std::invalid_argument);
}
TEST(Policy,ExportedActorBeatsInitialControllerAgainstHeldOutScriptSeeds) {
    auto initial=load(assets/"initial.policy"),trained=load(assets/"final.policy");
    Controller keeper{nullptr,Script::keeper};
    Rules start{8100000,4,9};
    auto a=series({&initial},keeper,start,16);
    auto b=series({&trained},keeper,start,16);
    EXPECT_GT(b.wins,a.wins);EXPECT_GE(b.wins,20);
}
TEST(DuelReplay,EveryTurnRoundTripsWithoutNetworkWeights) {
    auto log=replay_file(assets/"example.duel");
    std::stringstream out;write(out,log);auto check=read(out);
    ASSERT_EQ(log.size(),check.size());
    for (std::size_t i=0;i<check.size();++i) {
        EXPECT_EQ(log[i].state,check[i].state);
        EXPECT_EQ(log[i].turn.actions,check[i].turn.actions);
    }
    EXPECT_TRUE(check.at(9).turn.reflected[0]);
    EXPECT_EQ(check.back().state.outcome,Outcome::violet);
}
TEST(DuelReplay,DetectsTruncationCorruptionAndTrailingData) {
    auto log=replay_file(assets/"example.duel");
    std::stringstream out;write(out,log);
    auto text=out.str();auto idx=text.find('\n')+1;
    auto modified=text;
    modified[idx+6]=modified[idx+6]=='9'?'8':'9';
    for (auto bad:{modified,text.substr(0,text.size()-15),text+"extra",std::string("SE_DUEL 1 1 1 9 500")}) {
        std::istringstream in(bad);EXPECT_THROW(read(in),std::invalid_argument);
    }
}
TEST(DuelReplay,TimelineSeeksAndSaves) {
    Lab lab({}, {},assets/"example.duel");
    lab.seek(9);EXPECT_TRUE(lab.paused);
    lab.advance(1);EXPECT_EQ(lab.cursor,9u);
    lab.seek(-10);EXPECT_EQ(lab.cursor,0u);
    lab.paused=false;lab.advance(99);EXPECT_TRUE(lab.ended());
    lab.save(fs::path{u8"" REPLAY_TEST_DIR});
    EXPECT_FALSE(lab.message.empty());
}
TEST(ArenaBridge,VersionAndBatchBounds) {
    EXPECT_EQ(arena_version(),1);EXPECT_EQ(arena_create(-1),nullptr);EXPECT_EQ(arena_create(4097),nullptr);
    EXPECT_NE(arena_read(nullptr,1,nullptr,nullptr,nullptr),0);
    EXPECT_NE(arena_predict(nullptr,0,1,nullptr,nullptr,nullptr),0);
    arena_destroy(nullptr);
}
TEST(ArenaBridge,InvalidLastRowDoesNotAdvanceFirstRow) {
    std::unique_ptr<void,decltype(&arena_destroy)> batch(arena_create(2),arena_destroy);
    ASSERT_TRUE(batch);
    int32_t rules[]{12,0,9,33,1,6};
    ASSERT_EQ(arena_reset(batch.get(),2,rules),0);
    float rewards[4];int32_t stats[12];int32_t actions[]{0,0,0,5};
    EXPECT_NE(arena_step(batch.get(),2,actions,rewards,stats),0);
    actions[3]=0;
    ASSERT_EQ(arena_step(batch.get(),2,actions,rewards,stats),0);
    EXPECT_EQ(stats[1],1);EXPECT_EQ(stats[7],1);
    EXPECT_EQ(rewards[0],-rewards[1]);EXPECT_EQ(rewards[2],-rewards[3]);
    rules[1]=-1;
    ASSERT_EQ(arena_reset(batch.get(),2,rules),0);
    ASSERT_EQ(arena_step(batch.get(),2,actions,rewards,stats),0);
    EXPECT_EQ(stats[1],2);EXPECT_EQ(stats[7],1);
}
}
} // namespace front::league
