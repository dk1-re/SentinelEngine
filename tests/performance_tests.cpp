#include "front/field.hpp"
#include "sentinel/render/visibility.hpp"
#include "sentinel/runtime/samples.hpp"
#include <gtest/gtest.h>
#include <glm/gtc/matrix_transform.hpp>
#include <memory>
#include <atomic>
#include <limits>

namespace {
using namespace sentinel;
struct Position {int x=0;};
struct Delta {int x=1;};
TEST(ParallelJoin, VisitsSparseIntersectionOnceAcrossDeletedAndReusedEntities) {
    Registry ecs;
    JobPool pool(4);
    for (int i=0;i<1029;++i) {
        auto e=ecs.create();
        if (i%13==0) {ecs.destroy(e);e=ecs.create();}
        if (i%5) ecs.emplace<Delta>(e,i+1);
        if (i%3) ecs.emplace<Position>(e,i);
    }
    ecs.parallel_each<Position,Delta>(pool,23,[](Entity,Position& a,const Delta& d){a.x+=d.x;});
    ecs.each<Position>([&](Entity e,const Position& a) {
        const int i=int(e.index);
        EXPECT_EQ(a.x,i+(i%5?i+1:0));
    });
}
TEST(ParallelJoin, EmptyZeroGrainAndClosedPoolAreSafe) {
    JobPool pool(2);
    Registry ecs;
    std::atomic<int> count{};
    auto add=[&](Entity,Position&){++count;};
    ecs.parallel_each<Position>(pool,1,add);
    EXPECT_EQ(count.load(),0);
    EXPECT_THROW(ecs.parallel_each<Position>(pool,0,add),std::invalid_argument);
    for(int i=0;i<4;++i) ecs.emplace<Position>(ecs.create());
    pool.close();
    EXPECT_THROW(ecs.parallel_each<Position>(pool,1,add),std::logic_error);
    EXPECT_TRUE(ecs.alive(ecs.create()));
}
TEST(ParallelJoin, RejectsStructuralChangesAndNestedEnumerationThenUnlocks) {
    Registry ecs;
    JobPool pool(3);
    for (int i=0;i<100;++i) ecs.emplace<Position>(ecs.create());
    auto destroy=[&](Entity e,Position&){ecs.destroy(e);};
    EXPECT_THROW(ecs.parallel_each<Position>(pool,8,destroy),std::logic_error);
    auto nested=[&](Entity,Position&){ecs.each<Position>([](Entity,Position&){});};
    EXPECT_THROW(ecs.parallel_each<Position>(pool,8,nested),std::logic_error);
    EXPECT_EQ(ecs.size(),100u);
    auto e=ecs.create();
    EXPECT_TRUE(ecs.destroy(e));
}
TEST(ParallelJoin, SingleWorkerCanEnterAndFinishANestedDispatch) {
    JobPool pool(1);
    auto result=pool.submit([&]{
        Registry ecs;
        for (int i=0;i<137;++i) ecs.emplace<Position>(ecs.create());
        int sum=0;
        ecs.parallel_each<Position>(pool,4,[&](Entity,Position& p){sum+=++p.x;});
        return sum;
    });
    EXPECT_EQ(result.get(),137);
}
TEST(ParallelJoin, DynamicChunksRespectGrainAndNeverOverlap) {
    JobPool pool(4);
    std::array<std::atomic<int>,973> touched{};
    pool.distribute(touched.size(),13,[&](auto from,auto to){
        if (to<=from || to>touched.size() || to-from>13) throw std::runtime_error("bad chunk");
        for (;from<to;++from) ++touched[from];
    });
    for (auto& visits:touched) EXPECT_EQ(visits.load(),1);
}
TEST(SlotPool, StaleTokensCannotAffectReplacementOrOtherPools) {
    SlotPool<int> a(1),b(1);
    auto old=a.acquire(123);
    EXPECT_FALSE(b.get(old));
    EXPECT_TRUE(a.release(old));
    auto fresh=a.acquire(456);
    EXPECT_NE(fresh.generation,old.generation);
    EXPECT_EQ(fresh.index,old.index);
    EXPECT_FALSE(a.release(old));
    EXPECT_FALSE(a.get(old));
    ASSERT_TRUE(a.get(fresh));
    EXPECT_EQ(*a.get(fresh),456);
}
TEST(SlotPool, RejectsExcessAndReusesCapacityWithoutMovingSurvivors) {
    SlotPool<int> pool(4);
    auto first=pool.acquire(1);
    auto* stable=pool.get(first);
    for (int i=2;i<=4;++i) pool.acquire(i);
    EXPECT_FALSE(pool.acquire(5));
    pool.erase_if([](int i){return i>1;});
    EXPECT_EQ(pool.size(),1u);
    EXPECT_TRUE(pool.acquire(8));
    EXPECT_EQ(pool.get(first),stable);
    EXPECT_EQ(pool.dropped(),1u);
    EXPECT_EQ(pool.peak(),4u);
    int total=0;
    pool.each([&](int i){total+=i;});
    EXPECT_EQ(total,9);
}
TEST(SlotPool, DestroysOwnedResourcesAndSurvivesThrowingConstruction) {
    struct Item {
        std::shared_ptr<int> data;
        explicit Item(std::shared_ptr<int> p):data(std::move(p)) {if(!data)throw std::invalid_argument("no data");}
    };
    auto value=std::make_shared<int>(15);
    std::weak_ptr<int> watch=value;
    SlotPool<Item> pool(1);
    EXPECT_THROW((void)pool.acquire(nullptr),std::invalid_argument);
    ASSERT_TRUE(pool.acquire(std::move(value)));
    EXPECT_FALSE(watch.expired());
    pool.erase_if([](const auto&){return true;});
    EXPECT_TRUE(watch.expired());
    EXPECT_THROW((void)SlotPool<int>(0),std::invalid_argument);
}
TEST(Visibility, RejectsOutsideAllSixPlanesButKeepsTouchingSpheres) {
    gfx::Frustum frustum(glm::mat4(1));
    for(int i=0;i<3;++i) for(float s:{-1.f,1.f}) {
        glm::vec3 c(0);
        c[i]=s*1.25f;
        EXPECT_TRUE(frustum.intersects(c,.25f));
        EXPECT_FALSE(frustum.intersects(c,.24f));
    }
    EXPECT_THROW((void)frustum.intersects({},-1),std::invalid_argument);
    EXPECT_THROW((void)gfx::Frustum(glm::mat4(0)),std::invalid_argument);
}
TEST(Visibility, TranslatedPerspectiveClipsBehindTheCameraAndPastFarPlane) {
    const auto view=glm::lookAt(glm::vec3(10,0,0),glm::vec3(9,0,0),glm::vec3(0,1,0));
    gfx::Frustum f(glm::perspective(.98f,1.6f,.1f,30.f)*view);
    EXPECT_TRUE(f.intersects({4,0,0},.2f));
    EXPECT_FALSE(f.intersects({11,0,0},.2f));
    EXPECT_FALSE(f.intersects({-21,0,0},.2f));
    EXPECT_FALSE(f.intersects({4,10,0},.2f));
}
TEST(Visibility, LodHysteresisKeepsSmallChangesStable) {
    EXPECT_EQ(gfx::detail_for(100),0u);
    EXPECT_EQ(gfx::detail_for(68,0),0u);
    EXPECT_EQ(gfx::detail_for(68,1),1u);
    EXPECT_EQ(gfx::detail_for(28,1),1u);
    EXPECT_EQ(gfx::detail_for(28,2),2u);
    EXPECT_EQ(gfx::detail_for(8,0),2u);
}
TEST(MeterHistory, WindowWrapsAndQuantilesUseTheLastSamples) {
    Samples<20> history;
    EXPECT_EQ(history.size(),0u);
    for (int i=1;i<=29;++i) history.push(i);
    EXPECT_EQ(history.size(),20u);
    EXPECT_EQ(history[0],10);
    EXPECT_EQ(history[19],29);
    EXPECT_EQ(history.summary().first,19);
    EXPECT_EQ(history.summary().second,28);
    EXPECT_THROW((void)history[20],std::out_of_range);
    EXPECT_THROW(history.push(-1),std::invalid_argument);
    EXPECT_THROW(history.push(std::numeric_limits<double>::quiet_NaN()),std::invalid_argument);
}

using front::Field;
using front::Solver;
TEST(Firefight, RejectsInvalidCountsAndMissingWorkerPool) {
    EXPECT_THROW((void)Field(1),std::invalid_argument);
    EXPECT_THROW((void)Field(4097),std::invalid_argument);
    Field field(50);
    auto before=field.digest();
    EXPECT_THROW(field.step(Solver::parallel),std::invalid_argument);
    EXPECT_EQ(field.digest(),before);
}
TEST(Firefight, AllSolversMatchStepByStepOnOddFormationIncludingBeams) {
    Field a(193),b(193),c(193);
    JobPool jobs(3);
    std::vector<front::Pulse> expected,actual;
    for(int i=0;i<190;++i) {
        a.step(Solver::scan);
        b.step(Solver::grid);
        c.step(Solver::parallel,&jobs);
        ASSERT_EQ(a.digest(),b.digest())<<i;
        ASSERT_EQ(b.digest(),c.digest())<<i;
        ASSERT_EQ(b.counters(),c.counters());
        expected.clear();
        actual.clear();
        a.beams().each([&](const auto& p){expected.push_back(p);});
        c.beams().each([&](const auto& p){actual.push_back(p);});
        ASSERT_EQ(expected,actual);
    }
    EXPECT_GT(a.counters().shots,0u);
    EXPECT_GT(a.counters().kills[0]+a.counters().kills[1],0u);
}
TEST(Firefight, VisualPoolSaturationDoesNotAlterDamage) {
    Field full(260),tiny(260,1);
    for(int i=0;i<220;++i) {
        full.step(Solver::grid);
        tiny.step(Solver::grid);
        ASSERT_EQ(full.digest(),tiny.digest());
    }
    EXPECT_GT(tiny.beams().dropped(),0u);
    EXPECT_EQ(full.beams().dropped(),0u);
}
TEST(Firefight, RespawnsStayOnTheMapAndCountOnlyActiveFighters) {
    Field sim(128);
    const auto extent=sim.half_size();
    bool respawn=false;
    std::array<int,128> prior{};
    for (int k=0;k<270;++k) {
        sim.step(Solver::grid);
        std::array<unsigned,2> active{};
        for(unsigned i=0;i<prior.size();++i) {
            const auto& f=sim.units()[i];
            ASSERT_LE(std::abs(f.at.x),extent.x);
            ASSERT_LE(std::abs(f.at.z),extent.z);
            ASSERT_EQ(f.hp==0,f.respawn>0);
            if (!f.respawn) ++active[f.side];
            if (prior[i]==1){respawn=true;ASSERT_EQ(f.hp,90);}
            prior[i]=f.respawn;
        }
        ASSERT_EQ(active,sim.counters().active);
    }
    EXPECT_TRUE(respawn);
}
TEST(Firefight, FineGridReducesCandidateWorkAtCapacity) {
    Field world(Field::limit);
    JobPool workers(4);
    world.step(Solver::parallel,&workers);
    EXPECT_GT(world.counters().queries,0u);
    EXPECT_LT(world.counters().queries,Field::limit*(Field::limit-1)/8);
    EXPECT_EQ(world.beams().capacity(),Field::limit);
}
TEST(Firefight, WorkerCountCanChangeDuringAnExistingBattle) {
    Field a(320),b(320);
    JobPool one(1),four(4);
    for (int i=0;i<90;++i) {
        a.step(Solver::grid);
        b.step(Solver::parallel,(i%2)?&one:&four);
        ASSERT_EQ(a.digest(),b.digest());
    }
}
} // namespace
