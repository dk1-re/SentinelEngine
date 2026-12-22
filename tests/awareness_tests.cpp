#include "sentinel/ai/squad.hpp"

#include <algorithm>
#include <array>
#include <gtest/gtest.h>

namespace {
using namespace sentinel::ai;
using namespace sentinel::physics;
constexpr Box bounds{{-12,-12},{12,12}};
constexpr Vec origin{},east{1,0};
constexpr Senses fast{6,0.6f,0.5f,3,12,4};

TEST(Perception, ConeRangeAndOcclusionUsePhysicsGeometry) {
    Space space(bounds);
    const Collider obstacles[]{{1,{{2,-1},{2.2f,1}}},{2,{{0.5f,-1},{0.8f,1}},2,true}};
    space.rebuild(obstacles);
    EXPECT_TRUE(can_see(space,fast,origin,east,{1.5f,0}));
    EXPECT_FALSE(can_see(space,fast,origin,east,{3,0}));
    EXPECT_FALSE(can_see(space,fast,origin,east,{0.5f,1}));
    EXPECT_FALSE(can_see(space,fast,origin,east,{-1,0}));
    space.rebuild({});
    EXPECT_TRUE(can_see(space,fast,origin,{8,0},{6,0}));
    EXPECT_FALSE(can_see(space,fast,origin,east,{6.01f,0}));
}

TEST(Perception, ConfirmationDecayAndReacquisitionAreSeparateFromMemory) {
    Space space(bounds);
    Memory m;
    const auto sample=[&](Step now,std::optional<Vec> subject) {
        observe(m,space,fast,now,origin,east,subject,{});
    };
    sample(1,Vec{2,0});
    EXPECT_TRUE(m.visible);
    EXPECT_FALSE(m.report(1));
    sample(2,std::nullopt);
    EXPECT_EQ(m.evidence,0u);
    for (int i=3;i<=5;++i) sample(i,Vec{2,0});
    ASSERT_TRUE(m.report(5));
    sample(6,Vec{2.25f,0});
    ASSERT_TRUE(m.sight);
    EXPECT_EQ(m.sight->motion,(Vec{0.25f,0}));
    sample(7,Vec{-1,0});
    sample(8,Vec{-2,0});
    EXPECT_FALSE(m.report(8));
    EXPECT_EQ(m.sight->at,(Vec{2.25f,0}));
    sample(9,Vec{4,0});
    ASSERT_TRUE(m.report(9));
    EXPECT_EQ(m.sight->motion,origin);
    for (int i=10;i<=21;++i) sample(i,Vec{-5,0});
    EXPECT_FALSE(m.sight);
    sample(22,Vec{1,0});
    EXPECT_FALSE(m.report(22));
}

TEST(Perception, WallAttenuationStrongestSoundAndImpulseExpiry) {
    Space space(bounds);
    const Collider wall{1,{{2,-2},{2.1f,2}}};
    space.rebuild({&wall,1});
    Memory m;
    const Sound quiet{{3,0},5};
    observe(m,space,fast,1,origin,east,std::nullopt,{&quiet,1});
    EXPECT_FALSE(m.heard);
    const Sound stimuli[]{{{3,0},10},{{-2,0},6},{{0,-4},5}};
    observe(m,space,fast,2,origin,east,std::nullopt,stimuli);
    ASSERT_TRUE(m.report(2));
    EXPECT_EQ(m.report(2)->source,Source::sound);
    EXPECT_EQ(m.report(2)->at,(Vec{-2,0}));
    observe(m,space,fast,3,origin,east,std::nullopt,{});
    EXPECT_FALSE(m.heard);
    EXPECT_FALSE(m.report(3));
    ASSERT_TRUE(m.noise);
    observe(m,space,fast,14,origin,east,std::nullopt,{});
    EXPECT_FALSE(m.noise);
}

TEST(Perception, ConfirmedSightOutranksLocalSound) {
    Space space(bounds);
    Memory m;
    const Sound sound{{-1,0},8};
    for (Step i=1;i<=3;++i) observe(m,space,fast,i,origin,east,east,{&sound,1});
    ASSERT_TRUE(m.report(3));
    EXPECT_EQ(m.report(3)->source,Source::visual);
    EXPECT_TRUE(m.noise.has_value());
}

Observation visual(Step tick,Vec at={}) { return {Source::visual,at,{0.1f,0},tick,1.0f}; }
Observation sound(Step tick,float strength) { return {Source::sound,{1,1},{},tick,strength}; }
constexpr Tactics short_lived{5,3,10,3};

TEST(Squad, OrdersAreIndependentOfAgentIterationAndHaveDistinctGoals) {
    std::array<Member,4> crew{{{3,{0,4},{}},{4,{-2,0},visual(1)},
                               {1,{2,0},visual(1)},{2,{6,1},sound(1,1)}}};
    Squad a,b;
    a.coordinate(1,crew);
    std::reverse(crew.begin(),crew.end());
    b.coordinate(1,crew);
    ASSERT_TRUE(a.contact());
    EXPECT_EQ(a.contact()->reporter,1u);
    EXPECT_EQ(a.order(1).duty,Duty::pursue);
    EXPECT_EQ(a.order(3).duty,Duty::flank);
    EXPECT_EQ(a.order(2).duty,Duty::intercept);
    for (const auto& order : a.orders()) {
        EXPECT_EQ(b.order(order.id).duty,order.duty);
        EXPECT_EQ(b.order(order.id).goal,order.goal);
        for (const auto& other : a.orders()) {
            if (order.id!=other.id) {
                EXPECT_NE(order.goal,other.goal);
            }
        }
    }
}

TEST(Squad, OnlyBestListenerLeavesPatrolAndOldReportsCannotRefresh) {
    std::array<Member,3> crew{{{1,{},sound(1,0.3f)},{2,{},sound(1,0.7f)},{3,{},{}}}};
    Squad squad(short_lived);
    squad.coordinate(1,crew);
    EXPECT_EQ(squad.order(1).duty,Duty::patrol);
    EXPECT_EQ(squad.order(2).duty,Duty::investigate);
    EXPECT_EQ(squad.order(3).duty,Duty::patrol);
    squad.coordinate(6,crew);
    EXPECT_FALSE(squad.contact());
    EXPECT_EQ(squad.order(2).duty,Duty::patrol);
}

TEST(Squad, LastSightingIsFrozenUntilSearchExpires) {
    std::array<Member,3> crew{{{1,{1,0},visual(1,{3,0})},{2,{},{}},{3,{},{}}}};
    Squad squad(short_lived);
    squad.coordinate(1,crew);
    crew[0].report=sound(2,1);
    squad.coordinate(2,crew);
    ASSERT_TRUE(squad.contact());
    EXPECT_EQ(squad.contact()->observation.at,(Vec{3,0}));
    EXPECT_EQ(squad.order(1).goal,(Vec{3,0}));
    squad.coordinate(4,crew);
    EXPECT_EQ(squad.order(2).duty,Duty::search);
    const auto sector=squad.order(2).goal;
    squad.coordinate(7,crew);
    EXPECT_NE(sector,squad.order(2).goal);
    EXPECT_EQ(squad.contact()->observation.tick,1u);
    squad.coordinate(11,crew);
    EXPECT_FALSE(squad.contact());
    for (const auto& order : squad.orders()) EXPECT_EQ(order.duty,Duty::patrol);
}

TEST(Squad, KeepsSeeingLeaderAndTransfersWhenContactChanges) {
    std::array<Member,3> crew{{{1,{2,0},visual(1)},{2,{5,0},visual(1)},{3,{},{}}}};
    Squad squad;
    squad.coordinate(1,crew);
    crew[0].report=visual(2);
    crew[1].report=visual(2);
    crew[1].at={1,0};
    squad.coordinate(2,crew);
    EXPECT_EQ(squad.order(1).duty,Duty::pursue);
    crew[1].report=visual(3);
    squad.coordinate(3,crew);
    EXPECT_EQ(squad.order(2).duty,Duty::pursue);
    squad.coordinate(4,{crew.data()+2,1});
    EXPECT_EQ(squad.order(3).duty,Duty::pursue);
    squad.coordinate(5,{});
    EXPECT_FALSE(squad.contact());
    EXPECT_TRUE(squad.orders().empty());
}

TEST(Squad, InvalidRosterFailsLoudly) {
    Squad squad;
    const Member members[]{{1,{},{}},{1,{},{}}};
    EXPECT_THROW(squad.coordinate(1,members),std::invalid_argument);
    EXPECT_THROW((void)squad.order(4),std::out_of_range);
}
} // namespace
