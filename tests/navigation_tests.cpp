#include "sentinel/ai/navigation.hpp"

#include <algorithm>
#include <functional>
#include <queue>
#include <random>
#include <gtest/gtest.h>

namespace {
using namespace sentinel::physics;
using namespace sentinel::ai;
constexpr Box area{{0,0},{10,10}};
Vec point(int id) { return {float(id%10)+0.5f,float(id/10)+0.5f}; }

void verify_segments(const Space& space, float radius, const Path& path, Vec from, Vec to) {
    ASSERT_TRUE(path);
    ASSERT_FALSE(path.points.empty());
    EXPECT_EQ(path.points.front(),from);
    EXPECT_EQ(path.points.back(),to);
    for (std::size_t i=1;i<path.points.size();++i) {
        const auto a=path.points[i-1], b=path.points[i];
        EXPECT_FALSE(space.sweep(a,radius,b-a));
        EXPECT_FALSE(space.sweep(b,radius,a-b));
    }
}

TEST(Navigation, SmoothsOpenSpaceAndRespectsExpansionBudget) {
    Space space(area);
    NavGrid grid(space,area,1,0.25f);
    const auto path=grid.find(point(0),point(79));
    verify_segments(space,0.25f,path,point(0),point(79));
    EXPECT_EQ(path.cost,7*14+2*10);
    EXPECT_EQ(path.points.size(),2u);
    EXPECT_EQ(path.raw_points,10u);
    EXPECT_EQ(grid.walkable(),100u);
    EXPECT_EQ(grid.find(point(0),point(79),3).state,PathState::budget);
    const auto same=grid.find(point(21),point(21));
    EXPECT_EQ(same.cost,0);
    EXPECT_EQ(same.points.size(),1u);
}

TEST(Navigation, RebuildOpensGateAndOldPathHasStaleRevision) {
    Space world(area);
    const Collider gate{1,{{4.95f,0},{5.05f,10}}};
    world.rebuild({&gate,1});
    NavGrid grid(world,area,1,0.25f);
    const auto before=grid.find(point(42),point(47));
    EXPECT_EQ(before.state,PathState::disconnected);
    EXPECT_EQ(before.expanded,0u);
    const auto target=grid.project(point(42),point(47));
    ASSERT_TRUE(target);
    EXPECT_LT(target->x,5);
    EXPECT_TRUE(grid.find(point(42),*target));
    world.rebuild({});
    EXPECT_FALSE(grid.find(point(42),point(47)));
    grid.rebuild(world);
    const auto after=grid.find(point(42),point(47));
    EXPECT_TRUE(after);
    EXPECT_GT(after.revision,before.revision);
    EXPECT_EQ(after.cost,50);
}

TEST(Navigation, RejectsDiagonalBetweenTouchingSolids) {
    Space world(area);
    const Collider shapes[]{{1,{{1,0},{2,1}}},{2,{{0,1},{1,2}}}};
    world.rebuild(shapes);
    NavGrid grid(world,area,1,0.05f);
    EXPECT_EQ(grid.find(point(0),point(11)).state,PathState::disconnected);
    EXPECT_EQ(grid.find(point(0),point(1)).state,PathState::invalid_goal);
    EXPECT_EQ(grid.find(point(10),point(11)).state,PathState::invalid_start);
    EXPECT_FALSE(grid.project(point(1),point(11)));
}

TEST(Navigation, NarrowGapDependsOnRadiusAndSensorsArePassable) {
    Space world(area);
    const Collider shapes[]{{1,{{4.2f,0},{5.8f,4.65f}}},{2,{{4.2f,5.35f},{5.8f,10}}},
                             {3,{{1,0},{3,10}},1,true}};
    world.rebuild(shapes);
    NavGrid small(world,area,0.25f,0.19f),large(world,area,0.25f,0.4f);
    verify_segments(world,0.19f,small.find({1,5},{9,5}),{1,5},{9,5});
    EXPECT_EQ(large.find({1,5},{9,5}).state,PathState::disconnected);
}

TEST(Navigation, ContinuousClearanceDuringStringPullingAroundMixedShapes) {
    Space world(area);
    const Collider shapes[]{{1,{{3,0},{4,6}}},Collider::circle(2,{6.5f,6.75f},1.15f),
                             {3,{{7.7f,4.0f},{8.0f,10}}}};
    world.rebuild(shapes);
    NavGrid grid(world,area,0.5f,0.3f);
    const Vec a{0.82f,2.25f},b{9.1f,7.9f};
    const auto path=grid.find(a,b);
    verify_segments(world,0.3f,path,a,b);
    EXPECT_GT(path.points.size(),3u);
    EXPECT_LT(path.points.size(),path.raw_points);
    EXPECT_EQ(path.points,grid.find(a,b).points);
    EXPECT_EQ(path.expanded,grid.find(a,b).expanded);
}

TEST(Navigation, InvalidInputsNeverCreateGiantGridOrInvalidRoute) {
    Space world(area);
    EXPECT_THROW((void)NavGrid(world,area,0,0.2f),std::invalid_argument);
    EXPECT_THROW((void)NavGrid(world,area,0.0001f,0.3f),std::invalid_argument);
    EXPECT_THROW((void)NavGrid(world,area,1,-1),std::invalid_argument);
    NavGrid grid(world,area,1,0.25f);
    const Vec wrong{std::numeric_limits<float>::quiet_NaN(),4};
    EXPECT_EQ(grid.find(wrong,point(50)).state,PathState::invalid_start);
    EXPECT_EQ(grid.find(point(0),{10,5}).state,PathState::invalid_goal);
    EXPECT_FALSE(grid.project(point(0),wrong));
}

// Independent integer Dijkstra on a binary map. Neither NavGrid's
// neighbourhood nor its collision or distance functions are reused.
int reference(const std::vector<bool>& wall,int start,int goal) {
    using Item=std::pair<int,int>;
    std::priority_queue<Item,std::vector<Item>,std::greater<>> pending;
    pending.push({0,start});
    std::vector<int> cost(100,99999);
    cost[start]=0;
    while (!pending.empty()) {
        const auto [distance,cell]=pending.top();
        pending.pop();
        if (cell==goal) return distance;
        if (distance!=cost[cell]) continue;
        for (int u=-1;u<=1;++u) for (int v=-1;v<=1;++v) {
            const int x=cell%10+u,y=cell/10+v;
            if (x<0 || x>=10 || y<0 || y>=10) continue;
            const int next=x+10*y;
            if (wall[next] || wall[cell+u] || wall[cell+10*v]) continue;
            const int alt=distance+((u && v)?14:10);
            if (alt<cost[next]) {
                cost[next]=alt;
                pending.emplace(alt,next);
            }
        }
    }
    return -1;
}

TEST(Navigation, MatchesDijkstraAcrossSeededMaps) {
    std::mt19937 random(2026);
    for (int trial=0;trial<128;++trial) {
        SCOPED_TRACE(trial);
        std::vector<bool> wall(100);
        std::vector<Collider> shapes;
        for (int i=1;i<99;++i) {
            if (random()%100>=29) continue;
            wall[i]=true;
            shapes.push_back({Id(i),Box::around(point(i),{0.5f,0.5f})});
        }
        Space world(area);
        world.rebuild(shapes);
        NavGrid grid(world,area,1,0.2f);
        const auto path=grid.find(point(0),point(99));
        const auto expected=reference(wall,0,99);
        ASSERT_EQ(bool(path),expected>=0);
        if (expected<0) continue;
        EXPECT_EQ(path.cost,expected);
        verify_segments(world,0.2f,path,point(0),point(99));
    }
}
} // namespace
