#include "relay/game.hpp"

#include <fstream>
#include <filesystem>
#include <gtest/gtest.h>

namespace {
using namespace relay;

Map shipped_map() {
    std::ifstream file(std::filesystem::path{u8"" RELAY_TEST_MAP});
    if (!file) throw std::runtime_error("cannot find shipped map");
    return parse_map(std::string{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()});
}
void move_player(Game& game, Vec direction, int steps) {
    for (int n = 0; n < steps; ++n) game.step({direction});
}

TEST(Relay, ShippedMapCanBeCompletedUsingNormalInputs) {
    Game game(shipped_map());
    move_player(game, {0,-1},66);
    game.step({{},true});
    ASSERT_EQ(game.progress().count(), 1);
    move_player(game, {0,1},66);
    move_player(game, {1,0},158);
    move_player(game, {0,1},66);
    game.step({{},true});
    ASSERT_EQ(game.progress().count(), 2);
    move_player(game, {0,-1},66);
    move_player(game, {1,0},130);
    move_player(game, {0,-1},69);
    game.step({{},true});
    ASSERT_TRUE(game.progress().open());
    EXPECT_FALSE(game.space().ray({10.5f,0}, {1,0},3));
    move_player(game, {0,1},69);
    move_player(game, {1,0},40);
    EXPECT_TRUE(game.progress().won);
    EXPECT_EQ(game.pilot().captures, 0u);
    const auto end = game.stats().ticks;
    game.step({});
    EXPECT_EQ(game.stats().ticks, end);
}

TEST(Relay, RecordedInputsWinWithUnevenFramesAndCanBeInterrupted) {
    using namespace std::chrono_literals;
    Game game(shipped_map(),true);
    for (int i=0;i<400 && !game.progress().won;++i) {
        game.advance(i%2==0?47ms:33ms,{});
    }
    EXPECT_TRUE(game.progress().won);
    EXPECT_EQ(game.progress().count(),3);
    EXPECT_EQ(game.pilot().captures,0u);
    Game manual(shipped_map(),true);
    manual.step({});
    const auto p=manual.pilot().at;
    manual.take_control();
    manual.step({{1,0}});
    EXPECT_GT(manual.pilot().at.x,p.x);
    EXPECT_FLOAT_EQ(manual.pilot().at.z,p.z);
}

TEST(Relay, ClosedGateStopsBothMotionAndSight) {
    Game game(shipped_map());
    move_player(game, {1,0},320);
    EXPECT_FALSE(game.progress().open());
    EXPECT_FALSE(game.progress().won);
    EXPECT_NEAR(game.pilot().at.x, gate.lo.x - pilot_radius, 0.001f);
    EXPECT_FALSE(visible(game.space(), {10,0}, 0, {13,0}));
    EXPECT_TRUE(visible(game.space(), {9,0}, 0, {10,0}));
    EXPECT_FALSE(visible(game.space(), {10,0}, 0, {9,0}));
}

TEST(Relay, EdgesSurviveZeroStepFramesWithoutRepeatedActivation) {
    Game game(shipped_map());
    move_player(game, {0,-1},66);
    game.advance(std::chrono::milliseconds(1), {{}, true});
    EXPECT_EQ(game.progress().count(), 0);
    game.advance(std::chrono::milliseconds(100), {});
    EXPECT_EQ(game.progress().count(), 1);
    EXPECT_EQ(game.stats().events, 1u);
    game.step({{}, true});
    EXPECT_EQ(game.stats().events, 1u);
}

TEST(Relay, DashCannotCrossSolidAndHasCooldown) {
    Game game(shipped_map());
    move_player(game, {-1,0},20);
    game.step({{-1,0},false,true});
    move_player(game, {-1,0},12);
    EXPECT_NEAR(game.pilot().at.x, -15 + pilot_radius, 0.001f);
    EXPECT_GT(game.pilot().cooldown, 0);
    const float x = game.pilot().at.x;
    game.step({{1,0},false,true});
    EXPECT_NEAR(game.pilot().at.x - x, 0.08f, 0.0001f);
}

TEST(Relay, SustainedExposureResetsPlayer) {
    auto layout = shipped_map();
    layout.flights = {{{-14,0}, {-14,0}, 0, 60}};
    Game game(layout);
    move_player(game, {},65);
    EXPECT_EQ(game.pilot().captures, 1u);
    EXPECT_GT(game.pilot().grace, 0);
}

TEST(Relay, BadMapsAreRejectedBeforeWorldCreation) {
    EXPECT_THROW((void)parse_map("spawn 1 2\n"), std::invalid_argument);
    EXPECT_THROW((void)parse_map("relay 1 2 extra"), std::invalid_argument);
    EXPECT_THROW((void)parse_map("spawn 0 0\nrelay 0 0\nrelay 5 4\nrelay 6 1"), std::invalid_argument);
    EXPECT_THROW((void)parse_map("crate 1 1 -1 4 5"), std::invalid_argument);
}
} // namespace
