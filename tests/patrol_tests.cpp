#include "patrol.hpp"

#include <gtest/gtest.h>

namespace {
using namespace patrol;
using namespace std::chrono_literals;

TEST(Patrol, StartsWithFourIndependentRoutesAndRejectsInvalidSignals) {
    Sandbox s;
    EXPECT_EQ(s.entities().count<Unit>(), unit_count);
    EXPECT_EQ(s.entities().count<Position>(), unit_count);
    EXPECT_EQ(s.entities().count<Travel>(), unit_count);
    EXPECT_EQ(s.entities().count<Beacon>(), 0u);
    EXPECT_THROW(s.signal({-1, 20}), std::out_of_range);
    EXPECT_THROW(s.signal({0, height}), std::out_of_range);
    EXPECT_THROW(s.signal({width, 0}), std::out_of_range);
    EXPECT_EQ(s.stats().events, 0u);
}

TEST(Patrol, RespondScanReturnAndReleaseBeacon) {
    Sandbox s;
    const auto guard = s.guards()[0];
    const Point at{109, 88};
    s.signal(at);
    EXPECT_EQ(s.entities().size(), 4u);
    s.step();
    const auto marker = s.beacon();
    ASSERT_TRUE(s.entities().alive(marker));
    EXPECT_EQ(s.entities().get<Beacon>(marker).responder, 0u);
    EXPECT_EQ(s.entities().get<Unit>(guard).mode, Mode::respond);
    s.step();
    EXPECT_EQ(s.entities().get<Unit>(guard).mode, Mode::scan);
    for (int i = 0; i < scan_ticks - 1; ++i) s.step();
    EXPECT_EQ(s.entities().get<Unit>(guard).remaining, 1);
    s.step();
    EXPECT_FALSE(s.entities().alive(marker));
    EXPECT_EQ(s.entities().get<Unit>(guard).mode, Mode::returning);
    EXPECT_EQ(s.entities().size(), 4u);
    for (int i = 0; i < 250; ++i) s.step();
    EXPECT_EQ(s.entities().get<Unit>(guard).mode, Mode::patrol);
}

TEST(Patrol, SignalAndWaypointOnSameTickResolveAfterArrival) {
    Sandbox s;
    for (int i = 0; i < 213; ++i) s.step();
    const Point at{320, 102};
    s.signal(at);
    s.step();
    const auto e = s.guards()[0];
    EXPECT_EQ(s.entities().get<Unit>(e).mode, Mode::respond);
    EXPECT_EQ(s.entities().get<Unit>(e).next, 2u);
    EXPECT_EQ(s.entities().get<Travel>(e).to, at);
}

TEST(Patrol, LastSignalWinsOnlyOneResponderAndNoLeakedBeacon) {
    Sandbox s;
    s.signal({100, 90});
    s.step();
    const auto old = s.beacon();
    s.signal({250, 155});
    s.signal({800, 200});
    s.step();
    EXPECT_FALSE(s.entities().alive(old));
    EXPECT_EQ(s.entities().count<Beacon>(), 1u);
    EXPECT_EQ(s.entities().get<Beacon>(s.beacon()).responder, 1u);
    EXPECT_EQ(s.entities().get<Unit>(s.guards()[0]).mode, Mode::returning);
    EXPECT_EQ(s.entities().get<Unit>(s.guards()[1]).mode, Mode::respond);
    for (int i = 0; i < 2000; ++i) {
        s.signal({i % width, (i * 71) % height});
        s.step();
        ASSERT_EQ(s.entities().size(), unit_count + 1);
        ASSERT_EQ(s.entities().count<Beacon>(), 1u);
    }
    EXPECT_EQ(s.journal().size(), 32u);
}

TEST(Patrol, WallTimePartitionAndExplicitStepsGiveSameState) {
    Sandbox manual, timed;
    manual.signal({510, 230});
    timed.signal({510, 230});
    for (int i = 0; i < 600; ++i) manual.step();
    for (int i = 0; i < 100; ++i) {
        timed.advance(17ms);
        timed.advance(33ms);
        timed.advance(50ms);
    }
    EXPECT_EQ(timed.stats().ticks, 600u);
    EXPECT_EQ(manual.checksum(), timed.checksum());
    EXPECT_EQ(manual.stats().events, timed.stats().events);
}

TEST(Patrol, ScriptedNineHundredTickRegression) {
    Sandbox s;
    for (int i = 0; i < 900; ++i) {
        if (i == 60) s.signal({420, 260});
        if (i == 420) s.signal({715, 310});
        if (i == 450) s.signal({130, 415});
        s.step();
    }
    EXPECT_EQ(s.stats().events, 24u);
    EXPECT_EQ(s.stats().commands, 5u);
    EXPECT_EQ(s.entities().size(), 4u);
    EXPECT_EQ(s.checksum(), 0xfc6bfb2b2c484657ull);
}
} // namespace
