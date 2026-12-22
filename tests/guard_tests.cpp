#include "relay/game.hpp"

#include <filesystem>
#include <fstream>
#include <gtest/gtest.h>

namespace {
using namespace relay;
Map sector() {
    std::ifstream in(std::filesystem::path{u8"" RELAY_TEST_MAP});
    if (!in) throw std::runtime_error("sector.map missing");
    return parse_map(std::string(std::istreambuf_iterator<char>(in),{}));
}

const Drone& guard(const Game& game, ai::AgentId id) {
    const Drone* result=nullptr;
    game.entities().each<Drone>([&](sentinel::Entity,const Drone& d){if (d.id==id) result=&d;});
    if (!result) throw std::runtime_error("missing guard");
    return *result;
}

TEST(Guards, ExerciseUsesRealInputsAndAllBehaviorBranches) {
    Game game(sector());
    game.start_drill();
    ASSERT_EQ(game.map().flights.size(),4u);
    std::array<bool,7> visited{};
    bool coordinated=false,lost=false,recovered=false;
    std::array<Vec,4> previous{};
    std::size_t paths_with_turns=0;
    while (game.playing_demo() && game.stats().ticks<1000) {
        game.step({});
        const auto tick=game.stats().ticks;
        SCOPED_TRACE(tick);
        int tracking=0,flanks=0,blocks=0;
        const auto intel=game.squad().contact();
        for (unsigned id=1;id<=4;++id) {
            const auto& d=guard(game,id);
            visited.at(static_cast<unsigned>(d.intent.action))=true;
            tracking+=d.intent.action==Action::track;
            flanks+=d.intent.action==Action::flank;
            blocks+=d.intent.action==Action::intercept;
            EXPECT_EQ(d.execution.status(0),ai::Status::running);
            EXPECT_EQ(d.path.revision,game.grid().revision());
            EXPECT_TRUE(game.space().overlaps(d.at,drone_radius).empty());
            EXPECT_TRUE(d.path);
            if (d.path.points.size()>2) ++paths_with_turns;
            if (tick>1) {
                EXPECT_LT(length(previous[id-1]-d.at),0.066f);
            }
            for (unsigned k=1;k<id;++k) EXPECT_GE(length(d.at-guard(game,k).at),drone_radius*2);
            previous[id-1]=d.at;
        }
        if (tracking==1 && flanks==1 && blocks==2) coordinated=true;
        if (coordinated && intel && intel->observation.tick<tick && game.pilot().captures==0) {
            if (length(intel->observation.at-game.pilot().at)>1.0f) lost=true;
        }
        if (lost && !intel) recovered=true;
    }
    for (bool seen : visited) EXPECT_TRUE(seen);
    EXPECT_TRUE(coordinated && lost && recovered);
    EXPECT_GT(paths_with_turns,0u);
    EXPECT_GT(game.telemetry().interruptions,0u);
    EXPECT_GT(game.telemetry().expansions,100u);
    EXPECT_LT(game.telemetry().plans,100u);
    EXPECT_EQ(game.telemetry().failed,0u);
    EXPECT_FALSE(game.playing_demo());
    EXPECT_FALSE(game.squad().contact());
    for (unsigned id=1;id<=4;++id) EXPECT_EQ(guard(game,id).intent.action,Action::patrol);
}

TEST(Guards, WingDoesNotHavePrivateKnowledgeOfUnseenPlayer) {
    Game game(sector());
    game.start_drill();
    for (int i=0;i<128;++i) game.step({});
    const auto& wing=guard(game,3);
    ASSERT_TRUE(game.squad().contact());
    EXPECT_EQ(game.squad().contact()->reporter,1u);
    EXPECT_FALSE(wing.memory.visible);
    EXPECT_FALSE(wing.memory.sight.has_value());
    EXPECT_EQ(wing.memory.evidence,0u);
    EXPECT_EQ(wing.intent.action,Action::flank);
    EXPECT_GT(wing.path.points.size(),2u);
    EXPECT_NE(wing.requested,game.pilot().at);
    EXPECT_EQ(wing.execution.status(guard_tree().program()[0].children[1]),ai::Status::running);
}

TEST(Guards, DifferentHiddenMovementsProduceIdenticalOrders) {
    auto map=sector();
    map.flights={{{-4,0},{-4,0},0,200},{{4,0},{4,0},0,200}};
    Game a(map),b(map);
    for (int i=0;i<45;++i) {
        const bool lure=i==0;
        a.step({i?Vec{0,1}:Vec{},false,false,lure});
        b.step({i?Vec{0,-1}:Vec{},false,false,lure});
        for (unsigned id=1;id<=2;++id) {
            ASSERT_FALSE(guard(a,id).sees || guard(b,id).sees);
            EXPECT_EQ(guard(a,id).at,guard(b,id).at);
            EXPECT_EQ(guard(a,id).intent.target,guard(b,id).intent.target);
            EXPECT_EQ(guard(a,id).intent.action,guard(b,id).intent.action);
        }
    }
    EXPECT_GT(length(a.pilot().at-b.pilot().at),6.0f);
    ASSERT_TRUE(a.squad().contact());
    EXPECT_EQ(a.squad().contact()->observation.source,ai::Source::sound);
}

TEST(Guards, SoundInputIsLatchedLimitedAndBlockedByWalls) {
    using namespace std::chrono_literals;
    Game game(sector());
    for (int i=0;i<40;++i) game.step({{1,0}});
    game.advance(1ms,{{0,-1},false,false,true});
    EXPECT_FALSE(game.pulse());
    game.advance(20ms,{{0,-1}});
    ASSERT_TRUE(game.pulse());
    const auto p=game.pulse()->at;
    EXPECT_NEAR(p.z,-2.08f,0.01f);
    EXPECT_TRUE(game.space().overlaps(p,drone_radius).empty());
    for (int i=0;i<30;++i) game.step({{1,0},false,false,true});
    ASSERT_TRUE(game.pulse());
    EXPECT_EQ(game.pulse()->at,p);
    EXPECT_GT(game.pulse()->age,0.45f);
    EXPECT_GT(game.pilot().lure_cooldown,2.0f);
    EXPECT_EQ(game.telemetry().investigations,1u);
}

TEST(Guards, GateChangeInvalidatesAllCachedPathsOnNextTick) {
    Game game(sector(),true);
    EXPECT_FALSE(game.grid().find({10,0},exit_pad));
    const auto old=game.grid().revision();
    for (int i=0;i<800 && !game.progress().open();++i) game.step({});
    ASSERT_TRUE(game.progress().open());
    EXPECT_GT(game.grid().revision(),old);
    EXPECT_TRUE(game.grid().find({10,0},exit_pad));
    game.step({});
    game.entities().each<Drone>([&](sentinel::Entity,const Drone& d) {
        EXPECT_EQ(d.path.revision,game.grid().revision());
    });
    EXPECT_EQ(game.pilot().captures,0u);
}

TEST(Guards, CachedPatrolPlansAreReusedAndDrillCanBeInterrupted) {
    Game game(sector());
    for (int i=0;i<80;++i) game.step({});
    EXPECT_EQ(game.telemetry().plans,4u);
    EXPECT_THROW(game.start_drill(),std::logic_error);
    Game manual(sector());
    manual.start_drill();
    manual.step({});
    manual.take_control();
    manual.step({{0,1}});
    EXPECT_GT(manual.pilot().at.z,0);
    EXPECT_FALSE(manual.playing_demo());
}

TEST(Guards, AuthoredPatrolCanRouteAroundAWallButCannotCrossIslands) {
    const std::string map="spawn -12.6 0\nrelay -12 -6.1\nrelay 0 6.5\nrelay 11.6 -6.2\n"
                          "drone -5 0 5 0 1.57 8\n";
    EXPECT_THROW((void)parse_map(map+"tower -2 0 1 18 1\n"),std::invalid_argument);
    EXPECT_THROW((void)parse_map(map+"tower 5 0 1 2 1\n"),std::invalid_argument);
    Game game(parse_map(map+"crate 0 0 3 4 1\n"));
    bool reached=false,detour=false;
    for (int i=0;i<350;++i) {
        game.step({});
        const auto& d=guard(game,1);
        EXPECT_TRUE(game.space().overlaps(d.at,drone_radius).empty());
        reached|=length(d.at-Vec{5,0})<0.06f;
        detour|=std::abs(d.at.z)>2.3f;
    }
    EXPECT_TRUE(detour);
    EXPECT_TRUE(reached);
    EXPECT_EQ(game.telemetry().failed,0u);
}

TEST(Guards, SameFixedTicksWithDifferentRenderIntervalsGiveSameDecisions) {
    using namespace std::chrono_literals;
    Game a(sector()),b(sector());
    a.start_drill();
    b.start_drill();
    for (int i=0;i<130;++i) {
        for (int j=0;j<6;++j) a.step({});
        b.advance(11ms,{});
        b.advance(38ms,{});
        b.advance(51ms,{});
        ASSERT_EQ(a.stats().ticks,b.stats().ticks);
        EXPECT_EQ(a.pilot().at,b.pilot().at);
        for (unsigned id=1;id<=4;++id) {
            const auto& d=guard(a,id);
            const auto& e=guard(b,id);
            EXPECT_EQ(d.at,e.at);
            EXPECT_EQ(d.intent.action,e.intent.action);
            EXPECT_EQ(d.memory.evidence,e.memory.evidence);
            EXPECT_EQ(d.path.points,e.path.points);
        }
    }
}
} // namespace
