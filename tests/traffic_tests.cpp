#include "relay/traffic.hpp"
#include <gtest/gtest.h>
#include <filesystem>
#include <fstream>
#include <random>

namespace {
using namespace relay;
constexpr Box room{{0,0},{12,8}};
Vec tile(int x,int z) { return {float(x)+0.5f,float(z)+0.5f}; }
Map sector() {
    std::ifstream file(std::filesystem::path{u8"" RELAY_TEST_MAP});
    if (!file) throw std::runtime_error("no map");
    return parse_map(std::string(std::istreambuf_iterator<char>(file),{}));
}

TEST(Flow, MatchesIndependentPointToPointSearchAndNeverCutsCorners) {
    Space space(room);
    const std::array walls{Collider{1,{{5,0},{6,6}}},Collider{2,{{6,5},{8,6}}}};
    space.rebuild(walls);
    ai::NavGrid grid(space,room,1,0.15f);
    const int target=grid.cell(tile(10,1));
    const ai::FlowField field(grid,target);
    EXPECT_EQ(field.reached(),grid.walkable());
    for (int i=0;i<96;++i) {
        if (grid.island(i)<1) {
            EXPECT_EQ(field.cost(i),-1);
            EXPECT_EQ(field.next(i),-1);
            continue;
        }
        const auto path=grid.find(grid.position(i),grid.position(target));
        ASSERT_TRUE(path);
        ASSERT_EQ(field.cost(i),path.cost);
        auto trace=field.trace(grid,i);
        ASSERT_EQ(trace.front(),grid.position(i));
        ASSERT_EQ(trace.back(),grid.position(target));
        for (std::size_t j=1;j<trace.size();++j) {
            EXPECT_TRUE(grid.clear(trace[j-1],trace[j]));
            EXPECT_LT(field.cost(grid.cell(trace[j])),field.cost(grid.cell(trace[j-1])));
        }
    }
}
TEST(Flow, ChargesEntryCostInForwardDirection) {
    ai::NavGrid grid(Space(room),room,1,0.1f);
    std::vector<std::uint8_t> weights(96,1);
    weights[1]=5;
    ai::FlowField f(grid,1,weights);
    EXPECT_EQ(f.cost(1),0);
    EXPECT_EQ(f.cost(0),50);
    EXPECT_EQ(f.cost(2),50);
    ai::FlowField detour(grid,2,weights);
    EXPECT_EQ(detour.cost(0),28);
    EXPECT_NE(detour.next(0),1);
}
TEST(Flow, HandlesIslandsAndRejectsMalformedCosts) {
    Space space(room);
    space.rebuild(std::array{Collider{1,{{5,0},{6,8}}}});
    ai::NavGrid grid(space,room,1,0.15f);
    const ai::FlowField f(grid,0);
    EXPECT_EQ(f.next(0),0);
    EXPECT_EQ(f.next(10),-1);
    EXPECT_TRUE(f.trace(grid,10).empty());
    EXPECT_THROW(ai::FlowField(grid,5),std::invalid_argument);
    std::vector<std::uint8_t> values(96,1);
    values[40]=17;
    EXPECT_THROW(ai::FlowField(grid,0,values),std::invalid_argument);
    values[40]=0;
    EXPECT_THROW(ai::FlowField(grid,0,values),std::invalid_argument);
    values.pop_back();
    EXPECT_THROW(ai::FlowField(grid,0,values),std::invalid_argument);
}
TEST(Flow, CellCoordinatesPreserveNegativeOriginsAndRejectInvalidInputs) {
    ai::NavGrid grid(Space(deck),deck,0.25f,0.09f);
    EXPECT_EQ(grid.cell({-14.875f,-8.875f}),0);
    EXPECT_EQ(grid.cell({14.875f,8.875f}),8639);
    EXPECT_EQ(grid.cell({15,0}),-1);
    EXPECT_EQ(grid.cell({-15.1f,0}),-1);
    EXPECT_EQ(grid.cell({std::numeric_limits<float>::quiet_NaN(),0}),-1);
    EXPECT_THROW((void)grid.position(-1),std::out_of_range);
}
TEST(Flow, SnapshotCopiesAreValidButUnrelatedOrRebuiltGridsAreRejected) {
    ai::NavGrid grid(Space(room),room,1,0.1f);
    const ai::NavGrid other(Space(room),room,1,0.1f);
    auto copy=grid;
    ai::FlowField f(grid,0);
    EXPECT_FALSE(f.matches(other));
    EXPECT_TRUE(f.matches(copy));
    grid.rebuild(Space(room));
    EXPECT_FALSE(f.matches(grid));
    EXPECT_THROW((void)f.trace(grid,1),std::logic_error);
    EXPECT_FALSE(f.trace(copy,1).empty());
}
TEST(Flow, SearchScratchIsIsolatedAcrossConcurrentGridsAndFailedQueries) {
    ai::NavGrid coarse(Space(room),room,1,0.1f),fine(Space(room),room,0.25f,0.08f);
    sentinel::JobPool pool(3);
    std::array<int,128> costs{};
    pool.parallel_for(costs.size(),7,[&](auto first,auto last){
        for (auto i=first;i<last;++i) {
            const auto& grid=i%2?coarse:fine;
            auto exhausted=grid.find(grid.position(0),grid.position(11),1);
            if (exhausted.state!=ai::PathState::budget) continue;
            costs[i]=grid.find(grid.position(0),grid.position(11)).cost;
        }
    });
    for (int value:costs) EXPECT_EQ(value,110);
}

TEST(NeighbourIndex, FullScanParityIncludingWorldCornersAndNegativePositions) {
    std::mt19937 rng(19);
    std::vector<ai::Mover> agents{{deck.lo},{deck.hi},{{-14.88f,-8.95f}},{{14.99f,8.98f}}};
    for (int i=0;i<335;++i)
        agents.push_back({{float(int(rng()%3000)-1500)/100,float(int(rng()%1800)-900)/100}});
    ai::NeighbourIndex index(deck,0.46f);
    index.build(agents);
    for (std::size_t i=0;i<agents.size();++i) {
        std::vector<std::size_t> a,b;
        auto close=[&](std::size_t j){return length(agents[i].at-agents[j].at)<0.46f;};
        for (std::size_t j=0;j<agents.size();++j) if (close(j)) a.push_back(j);
        index.nearby(i,[&](auto j){ if (close(j)) b.push_back(j); });
        std::sort(b.begin(),b.end());
        ASSERT_EQ(a,b);
    }
}
TEST(NeighbourIndex, SingleBinBuildResetAndInvalidBounds) {
    ai::NeighbourIndex index(room,12);
    std::vector<ai::Mover> movers{{tile(1,2)},{tile(1,1)}};
    index.build(movers);
    movers.resize(1);
    index.build(movers);
    unsigned visited=0;
    index.nearby(0,[&](auto){++visited;});
    EXPECT_EQ(visited,1u);
    movers[0].at={-1,2};
    EXPECT_THROW(index.build(movers),std::out_of_range);
    EXPECT_THROW(ai::NeighbourIndex(room,0),std::invalid_argument);
}

TEST(Crowd, RejectsInvalidInputWithoutPartialPublication) {
    ai::NavGrid grid(Space(room),room,1,0.1f);
    ai::Crowd crowd(grid,{{tile(0,1)}});
    std::vector<ai::FlowField> routes{ai::FlowField(grid,0),ai::FlowField(grid,95)};
    auto before=crowd.checksum();
    EXPECT_THROW(crowd.step(grid,routes,Solver::parallel),std::invalid_argument);
    EXPECT_THROW(crowd.step(grid,{},Solver::indexed),std::invalid_argument);
    grid.rebuild(Space(room));
    EXPECT_THROW(crowd.step(grid,routes,Solver::indexed),std::invalid_argument);
    EXPECT_EQ(crowd.checksum(),before);
    EXPECT_EQ(crowd.tick(),0u);
}
TEST(Crowd, CoincidentAgentsSeparateAndVisitedPadsReverseDirection) {
    ai::NavGrid grid(Space(room),room,1,0.1f);
    ai::Crowd crowd(grid,{{tile(0,0)},{tile(0,0)}});
    const std::array routes{ai::FlowField(grid,0),ai::FlowField(grid,95)};
    const auto sample=crowd.step(grid,routes,Solver::indexed);
    EXPECT_EQ(sample.stats.deliveries,2u);
    EXPECT_EQ(sample.stats.neighbours,2u);
    EXPECT_NE(crowd.agents()[0].at,crowd.agents()[1].at);
    EXPECT_EQ(crowd.agents()[0].group,1u);
}
TEST(Crowd, StableOutputAcrossWorkerCountsAndUnevenChunks) {
    auto run=Traffic(sector(),385);
    auto a=run.crowd(),b=run.crowd(),ref=run.crowd();
    sentinel::JobPool one(1),four(4);
    for (int i=0;i<24;++i) {
        auto x=a.step(run.grid(),run.fields(),Solver::parallel,&one);
        auto y=b.step(run.grid(),run.fields(),Solver::parallel,&four);
        auto z=ref.step(run.grid(),run.fields(),Solver::exhaustive);
        EXPECT_EQ(x.stats.chunks,4u);
        EXPECT_EQ(x.stats.candidates,y.stats.candidates);
        EXPECT_EQ(y.stats.neighbours,z.stats.neighbours);
        EXPECT_LT(x.stats.candidates,z.stats.candidates);
        ASSERT_TRUE(std::ranges::equal(a.agents(),b.agents()));
        ASSERT_TRUE(std::ranges::equal(b.agents(),ref.agents()));
    }
}
TEST(Crowd, JobFailureDoesNotPublishNewPositions) {
    Traffic run(sector(),200);
    sentinel::JobPool closed(1);
    closed.close();
    auto before=run.crowd().checksum();
    EXPECT_THROW(run.step(Solver::parallel,&closed),std::logic_error);
    EXPECT_EQ(run.crowd().checksum(),before);
    EXPECT_EQ(run.crowd().tick(),0u);
}
TEST(Traffic, NoStaticPenetrationsAndDeliveriesContinueAfterChangingCosts) {
    Traffic run(sector(),96);
    const auto& grid=run.grid();
    std::uint64_t deliveries=0;
    for (int i=0;i<960;++i) {
        if (i==120) {
            ASSERT_TRUE(run.avoid(Vec{0,0}));
        }
        if (i==360) {
            ASSERT_TRUE(run.move_pad(0,{5.1f,0}));
        }
        if (i==600) {
            ASSERT_TRUE(run.avoid({}));
        }
        const auto metrics=run.step(Solver::indexed);
        deliveries=metrics.stats.deliveries;
        ASSERT_EQ(metrics.stats.unreachable,0u);
        for (const auto& agent:run.crowd().agents()) {
            ASSERT_TRUE(grid.space().overlaps(agent.at,grid.radius()-0.001f).empty());
            ASSERT_LE(length(agent.velocity),2.6f);
        }
    }
    EXPECT_GT(deliveries,20u);
    EXPECT_EQ(run.builds(),13u);
}
TEST(Traffic, MovesExactlyOneDestinationAndRejectsWallsAndOutOfBounds) {
    auto map=sector();
    Traffic run(map,200);
    const auto a=run.pad(0);
    EXPECT_FALSE(run.move_pad(0,map.blocks[0].base.center()));
    EXPECT_FALSE(run.move_pad(0,run.pad(2)));
    EXPECT_FALSE(run.move_pad(0,{32,0}));
    EXPECT_FALSE(run.move_pad(4,{0,0}));
    EXPECT_FALSE(run.avoid(Vec{0,90}));
    EXPECT_EQ(run.pad(0),a);
    EXPECT_EQ(run.builds(),4u);
    EXPECT_TRUE(run.move_pad(1,{8,0}));
    EXPECT_EQ(run.builds(),5u);
    EXPECT_EQ(run.pad(0),a);
    EXPECT_TRUE(run.move_pad(1,run.pad(1)));
    EXPECT_EQ(run.builds(),5u);
}
TEST(Traffic, ActiveZoneChangesCostAndClearingRestoresExactRoute) {
    Traffic run(sector(),32);
    int origin=run.grid().cell({0,0});
    const int cost=run.fields()[0].cost(origin);
    auto path=run.fields()[0].trace(run.grid(),origin);
    ASSERT_TRUE(run.avoid(Vec{0,0}));
    EXPECT_GT(run.fields()[0].cost(origin),cost);
    EXPECT_TRUE(run.avoid(Vec{0,0}));
    EXPECT_EQ(run.builds(),8u);
    run.avoid({});
    EXPECT_EQ(run.fields()[0].trace(run.grid(),origin),path);
    EXPECT_EQ(run.fields()[0].cost(origin),cost);
}
TEST(Traffic, SeededResetDoesNotGenerateDuplicateStartsOrLeakTicks) {
    Traffic run(sector(),4096);
    auto first=run.crowd().checksum();
    std::vector<bool> used(8640);
    for (const auto& a:run.crowd().agents()) {
        auto cell=run.grid().cell(a.at);
        ASSERT_GE(cell,0);
        ASSERT_FALSE(used.at(cell));
        used.at(cell)=true;
    }
    run.step(Solver::indexed);
    run.spawn(4096);
    EXPECT_EQ(run.crowd().tick(),0u);
    EXPECT_EQ(run.crowd().checksum(),first);
    run.spawn(4096,8);
    EXPECT_NE(run.crowd().checksum(),first);
    EXPECT_THROW(run.spawn(0),std::invalid_argument);
    EXPECT_THROW(run.spawn(4097),std::invalid_argument);
}
TEST(Traffic, CompareUsesSameSnapshotAndLeavesLiveRunUnchanged) {
    Traffic run(sector(),259);
    run.step(Solver::indexed);
    const auto initial=run.crowd().checksum();
    const auto trial=run.compare(8,2,3);
    EXPECT_TRUE(trial.equal);
    EXPECT_EQ(trial.trials[0].mean_checks,259.0*258);
    EXPECT_GT(trial.trials[0].mean_checks,trial.trials[2].mean_checks);
    EXPECT_EQ(trial.trials[1].mean_checks,trial.trials[2].mean_checks);
    EXPECT_EQ(run.crowd().checksum(),initial);
    EXPECT_EQ(run.crowd().tick(),1u);
    EXPECT_THROW(run.compare(0,1,3),std::invalid_argument);
    std::stop_source cancelled;
    cancelled.request_stop();
    EXPECT_THROW(run.compare(5,1,1,cancelled.get_token()),std::runtime_error);
}
TEST(Traffic, PercentileUsesNearestRankAndHandlesEmptyWindow) {
    EXPECT_EQ(distribution({}).median,0);
    EXPECT_DOUBLE_EQ(distribution({4,1,3,2}).median,2.5);
    std::vector<double> values;
    for (int i=20;i>0;--i) values.push_back(i);
    EXPECT_DOUBLE_EQ(distribution(values).p95,19);
    EXPECT_DOUBLE_EQ(distribution(values).peak,20);
}
} // namespace
