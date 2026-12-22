#include "sentinel/runtime/scene.hpp"

#include <gtest/gtest.h>

namespace {
using namespace sentinel;
using namespace std::chrono_literals;

TEST(Clock, IntegerPhaseNeverRoundsSixtyHertzToAnExtraTick) {
    FixedClock clock;
    std::uint64_t total{};
    for (int i = 0; i < 100'000; ++i) total += clock.consume(1ms).steps;
    EXPECT_EQ(total, 6000u);
    EXPECT_EQ(clock.consume(0ns).alpha, 0.0);
    EXPECT_EQ(clock.consume(16'666'666ns).steps, 0u);
    EXPECT_EQ(clock.consume(1ns).steps, 1u);
}

TEST(Clock, LimitsCatchUpAndPreservesOnlyFractionalRemainder) {
    FixedClock clock(60, 3);
    const auto frame = clock.consume(125ms);
    EXPECT_EQ(frame.steps, 3u);
    EXPECT_EQ(frame.dropped, 4u);
    EXPECT_DOUBLE_EQ(frame.alpha, 0.5);
    EXPECT_EQ(clock.consume(0ms).steps, 0u);
    EXPECT_EQ(clock.consume(25ms).steps, 2u);
    EXPECT_GT(clock.consume(std::chrono::nanoseconds::max()).dropped, 1'000'000'000u);
}

TEST(Clock, RejectsInvalidInputsWithoutModifyingPhase) {
    EXPECT_THROW((void)FixedClock(0), std::invalid_argument);
    EXPECT_THROW((void)FixedClock(60, 0), std::invalid_argument);
    EXPECT_THROW((void)FixedClock(1'000'001), std::invalid_argument);
    FixedClock clock;
    (void)clock.consume(10ms);
    EXPECT_THROW((void)clock.consume(-1ns), std::invalid_argument);
    EXPECT_EQ(clock.consume(7ms).steps, 1u);
}

TEST(Events, GlobalOrderAcrossTypesAndNextBatchForEventsPostedFromCallback) {
    EventBus bus;
    std::string history;
    auto ints = bus.subscribe<int>([&](int value) {
        history += std::to_string(value);
        if (value == 1) bus.post(3);
    });
    auto chars = bus.subscribe<char>([&](char value) { history += value; });
    bus.post(1);
    bus.post('x');
    bus.post(2);
    EXPECT_EQ(bus.dispatch(), 3u);
    EXPECT_EQ(history, "1x2");
    EXPECT_EQ(bus.pending(), 1u);
    EXPECT_EQ(bus.dispatch(), 1u);
    EXPECT_EQ(history, "1x23");
}

TEST(Events, SubscriptionChangesAreSafeDuringCallback) {
    EventBus bus;
    Connection late, removed;
    std::string history;
    auto first = bus.subscribe<int>([&](int value) {
        history += 'A';
        if (value == 1) {
            removed.reset();
            late = bus.subscribe<int>([&](int) { history += 'C'; });
        }
    });
    removed = bus.subscribe<int>([&](int) { history += 'B'; });
    bus.post(1);
    bus.post(2);
    bus.dispatch();
    EXPECT_EQ(history, "AAC");
    first.reset();
    late.reset();
    bus.post(3);
    bus.dispatch();
    EXPECT_EQ(history, "AAC");
}

TEST(Events, AConnectionMayOutliveTheBusOrDisconnectItself) {
    Connection persistent;
    int calls{};
    {
        EventBus bus;
        Connection once;
        once = bus.subscribe<int>([&](int) { ++calls; once.reset(); });
        persistent = bus.subscribe<int>([&](int) { ++calls; });
        bus.post(1);
        bus.post(2);
        bus.dispatch();
    }
    EXPECT_EQ(calls, 3);
    persistent.reset();
}

TEST(Events, ReentrancyBlockedAndThrowingListenerDoesNotPoisonQueue) {
    EventBus bus;
    int last{};
    auto sub = bus.subscribe<int>([&](int value) {
        EXPECT_THROW(bus.dispatch(), std::logic_error);
        if (value == 1) {
            bus.post(3);
            throw std::runtime_error("event");
        }
        last = value;
    });
    bus.post(1);
    bus.post(2);
    EXPECT_THROW(bus.dispatch(), std::runtime_error);
    EXPECT_EQ(bus.pending(), 1u);
    EXPECT_EQ(bus.dispatch(), 1u);
    EXPECT_EQ(last, 3);
}

struct Probe final : System {
    Probe(std::string& events, char tag) : history(events), id(tag) {}
    void start(World&) override {
        history += id;
        if (id == '!') throw std::runtime_error("init");
    }
    void update(World&, Tick t) override {
        history += id;
        last = t.number;
        if (id == '?') throw std::runtime_error("tick");
    }
    void stop(World&) noexcept override { history += id; }
    std::string& history;
    char id;
    std::uint64_t last{};
};

TEST(Schedule, StableOrderWithForwardReferencesDiamondAndDuplicateEdges) {
    std::string calls;
    Scene s;
    s.after("draw", "pose");
    s.after("draw", "light");
    s.after("pose", "time");
    s.after("light", "time");
    s.after("light", "time");
    s.add<Probe>("draw", calls, 'D');
    s.add<Probe>("light", calls, 'L');
    s.add<Probe>("pose", calls, 'P');
    s.add<Probe>("time", calls, 'T');
    s.start();
    EXPECT_EQ(calls, "TLPD");
    s.step();
    EXPECT_EQ(calls, "TLPDTLPD");
    s.stop();
    EXPECT_EQ(calls, "TLPDTLPDDPLT");
    EXPECT_TRUE(s.timings().empty());
}

TEST(Schedule, MissingSystemAndCycleFailBeforeAnyStartupSideEffect) {
    std::string calls;
    {
        Scene s;
        s.add<Probe>("source", calls, 'a');
        s.after("source", "typo");
        EXPECT_THROW(s.start(), std::invalid_argument);
        EXPECT_EQ(s.state(), Scene::State::stopped);
    }
    {
        Scene s;
        s.add<Probe>("free", calls, 'c');
        s.add<Probe>("alpha", calls, 'a');
        s.add<Probe>("beta", calls, 'b');
        s.after("alpha", "beta");
        s.after("beta", "alpha");
        EXPECT_THROW(s.start(), std::invalid_argument);
    }
    EXPECT_TRUE(calls.empty());
}

TEST(Schedule, OptionalTimingIncludesEventsAndCommandsInExecutionOrder) {
    std::string calls;
    Scene s;
    s.enable_profiling();
    s.add<Probe>("last", calls, 'l');
    s.add<Probe>("first", calls, 'f');
    s.after("last", "first");
    s.start();
    EXPECT_THROW(s.after("first", "last"), std::logic_error);
    EXPECT_THROW(s.enable_profiling(), std::logic_error);
    s.advance(100ms);
    s.stop();
    const auto metrics = s.timings();
    ASSERT_EQ(metrics.size(), 4u);
    EXPECT_EQ(metrics[0].name, "first");
    EXPECT_EQ(metrics[1].name, "last");
    EXPECT_EQ(metrics[2].name, "events.dispatch");
    EXPECT_EQ(metrics[3].name, "commands.flush");
    for (const auto& entry : metrics) {
        EXPECT_EQ(entry.calls, 6u);
        EXPECT_GE(entry.total, entry.peak);
        EXPECT_GE(entry.peak.count(), 0);
    }
}

TEST(Scene, OrderedStartUpdateAndReverseTeardown) {
    std::string calls;
    {
        Scene s;
        auto& probe = s.add<Probe>("first", calls, 'a');
        s.add<Probe>("second", calls, 'b');
        s.start();
        const auto plan = s.advance(50ms);
        EXPECT_EQ(plan.steps, 3u);
        EXPECT_EQ(probe.last, 3u);
        EXPECT_EQ(s.stats().ticks, 3u);
        EXPECT_EQ(calls, "abababab");
    }
    EXPECT_EQ(calls, "ababababba");
}

TEST(Scene, InitializationFailureRollsBackOnlyCompletedSystems) {
    std::string calls;
    Scene s;
    s.add<Probe>("one", calls, 'a');
    s.add<Probe>("two", calls, 'b');
    s.add<Probe>("broken", calls, '!');
    s.add<Probe>("never", calls, 'c');
    EXPECT_THROW(s.start(), std::runtime_error);
    EXPECT_EQ(calls, "ab!ba");
    EXPECT_EQ(s.state(), Scene::State::stopped);
    EXPECT_THROW(s.step(), std::logic_error);
}

TEST(Scene, FailedUpdateDiscardsQueuedWorkAndStops) {
    std::string calls;
    Scene s;
    s.add<Probe>("fails", calls, '?');
    s.start();
    s.world().commands.defer([](Registry&) { FAIL(); });
    s.world().events.post(1);
    EXPECT_THROW(s.step(), std::runtime_error);
    EXPECT_EQ(s.state(), Scene::State::stopped);
    EXPECT_EQ(s.stats().ticks, 0u);
    EXPECT_EQ(s.world().commands.pending(), 0u);
    EXPECT_EQ(s.world().events.pending(), 0u);
    EXPECT_EQ(calls, "???");
}

TEST(Scene, SystemThenEventThenCommandAtEachTickBoundary) {
    struct Sender final : System {
        void update(World& w, Tick t) override {
            EXPECT_EQ(w.entities.size(), t.number - 1);
            EXPECT_DOUBLE_EQ(t.seconds(), 1.0 / 60);
            w.events.post(42);
        }
    };
    Scene s;
    s.add<Sender>("send");
    auto receiver = s.world().events.subscribe<int>([&](int) {
        EXPECT_THROW(s.step(), std::logic_error);
        s.world().commands.defer([](Registry& r) { (void)r.create(); });
    });
    s.start();
    s.advance(1s);
    EXPECT_EQ(s.stats().events, 8u);
    EXPECT_EQ(s.stats().commands, 8u);
    EXPECT_EQ(s.stats().dropped, 52u);
    EXPECT_EQ(s.world().entities.size(), 8u);
}

TEST(Scene, InvalidTransitionsAndDuplicateNamesAreRejected) {
    std::string calls;
    Scene s;
    EXPECT_THROW(s.advance(1ms), std::logic_error);
    s.add<Probe>("unique", calls, 'a');
    EXPECT_THROW(s.add<Probe>("unique", calls, 'b'), std::invalid_argument);
    EXPECT_THROW(s.add<Probe>("", calls, 'c'), std::invalid_argument);
    s.start();
    EXPECT_THROW(s.start(), std::logic_error);
    EXPECT_THROW(s.add<Probe>("late", calls, 'd'), std::logic_error);
    s.stop();
    s.stop();
    EXPECT_EQ(calls, "aa");
    EXPECT_THROW(s.start(), std::logic_error);
}

} // namespace
