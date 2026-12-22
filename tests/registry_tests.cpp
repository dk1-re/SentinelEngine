#include "sentinel/ecs/command_buffer.hpp"

#include <gtest/gtest.h>
#include <random>
#include <optional>

namespace {
using namespace sentinel;
struct X { int value; };
struct Y { int value; };
struct Tag {};

TEST(Registry, RecycleRejectsStaleDefaultAndForeignHandles) {
    Registry r, other;
    const auto old = r.create();
    const auto foreign = other.create();
    EXPECT_FALSE(r.alive({}));
    EXPECT_FALSE(r.alive(foreign));
    r.emplace<X>(old, 10);
    EXPECT_FALSE(r.has<X>(foreign));
    EXPECT_FALSE(r.destroy(foreign));
    EXPECT_TRUE(r.destroy(old));
    EXPECT_FALSE(r.destroy(old));
    const auto fresh = r.create();
    EXPECT_EQ(fresh.index, old.index);
    EXPECT_NE(fresh.generation, old.generation);
    r.emplace<X>(fresh, 30);
    EXPECT_EQ(r.try_get<X>(old), nullptr);
    EXPECT_THROW(r.emplace<Y>(old, 2), std::invalid_argument);
    EXPECT_FALSE(r.remove<X>(old));
    EXPECT_EQ(r.get<X>(fresh).value, 30);
    EXPECT_EQ(r.size(), 1u);
}

TEST(Registry, SwapEraseRepairsSparseIndexAndDoesNotRemoveOtherTypes) {
    Registry r;
    const auto a = r.create(), b = r.create(), c = r.create();
    r.emplace<X>(a, 1);
    r.emplace<X>(b, 2);
    r.emplace<X>(c, 3);
    r.emplace<Y>(b, 4);
    EXPECT_TRUE(r.remove<X>(b));
    EXPECT_FALSE(r.remove<X>(b));
    EXPECT_EQ(r.get<X>(c).value, 3);
    EXPECT_EQ(r.get<Y>(b).value, 4);
    EXPECT_EQ(r.count<X>(), 2u);
    EXPECT_THROW(r.emplace<X>(a, 99), std::logic_error);
    EXPECT_THROW((void)r.get<X>(b), std::out_of_range);
    r.destroy(c);
    EXPECT_EQ(r.count<X>(), 1u);
}

TEST(Registry, MultiPoolJoinConstQueryAndEmptyPool) {
    Registry r;
    for (int i = 0; i < 60; ++i) {
        const auto e = r.create();
        r.emplace<X>(e, i);
        if (i % 3 == 0) r.emplace<Y>(e, 2);
        if (i % 5 == 0) r.emplace<Tag>(e);
    }
    r.each<X, Y, Tag>([](Entity, X& x, const Y& y, Tag&) { x.value += y.value; });
    int sum{};
    std::as_const(r).each<Tag, X, Y>([&](Entity, const Tag&, const X& x, const Y&) {
        sum += x.value;
    });
    EXPECT_EQ(sum, 98);
    r.each<X, std::string>([](Entity, X&, std::string&) { FAIL(); });
    EXPECT_EQ(r.count<std::string>(), 0u);
}

TEST(Registry, FailingConstructorDoesNotPublishHalfAnEntry) {
    struct Fragile {
        explicit Fragile(bool fail) { if (fail) throw std::runtime_error("constructor"); }
    };
    Registry r;
    const auto e = r.create();
    EXPECT_THROW(r.emplace<Fragile>(e, true), std::runtime_error);
    EXPECT_FALSE(r.has<Fragile>(e));
    EXPECT_EQ(r.count<Fragile>(), 0u);
    r.emplace<Fragile>(e, false);
    EXPECT_EQ(r.count<Fragile>(), 1u);
}

TEST(Registry, NestedIterationRejectsStructuralWritesAndUnwinds) {
    Registry r;
    const auto e = r.create();
    r.emplace<X>(e, 7);
    auto visit = [&] {
        r.each<X>([&](Entity, X&) {
            std::as_const(r).each<X>([&](Entity, const X&) {
                EXPECT_THROW((void)r.create(), std::logic_error);
                EXPECT_THROW(r.emplace<Y>(e, 2), std::logic_error);
                EXPECT_THROW(r.remove<X>(e), std::logic_error);
            });
            r.destroy(e);
        });
    };
    EXPECT_THROW(visit(), std::logic_error);
    EXPECT_TRUE(r.destroy(e));
}

TEST(Commands, DeferDestructionAndReentrantCommandsToDifferentBatches) {
    Registry r;
    CommandBuffer cmds;
    for (int i = 0; i < 64; ++i) r.emplace<X>(r.create(), i);
    r.each<X>([&](Entity e, X& x) {
        if (x.value % 2 == 0) cmds.destroy(e);
        else cmds.remove<X>(e);
    });
    EXPECT_EQ(r.size(), 64u);
    cmds.defer([&](Registry& world) {
        EXPECT_THROW(cmds.flush(world), std::logic_error);
        cmds.defer([](Registry& target) { (void)target.create(); });
    });
    EXPECT_EQ(cmds.flush(r), 65u);
    EXPECT_EQ(r.size(), 32u);
    EXPECT_EQ(r.count<X>(), 0u);
    EXPECT_EQ(cmds.flush(r), 1u);
    EXPECT_EQ(r.size(), 33u);
}

TEST(Registry, RandomizedChurnMatchesReferenceModel) {
    struct Model { Entity e; std::optional<int> x; bool tagged{}; };
    Registry r;
    std::vector<Model> items;
    std::mt19937 rng(0x5EED);
    for (int i = 0; i < 20'000; ++i) {
        const auto op = rng() % 6;
        if (items.empty() || op == 0) {
            items.push_back({r.create(), {}, false});
            continue;
        }
        const auto index = rng() % items.size();
        auto& ref = items[index];
        if (op == 1) {
            ASSERT_TRUE(r.destroy(ref.e));
            items[index] = items.back();
            items.pop_back();
        } else if (op == 2 && !ref.x) {
            r.emplace<X>(ref.e, i);
            ref.x = i;
        } else if (op == 3) {
            ASSERT_EQ(r.remove<X>(ref.e), ref.x.has_value());
            ref.x.reset();
        } else if (op == 4) {
            if (!ref.tagged) r.emplace<Tag>(ref.e);
            else r.remove<Tag>(ref.e);
            ref.tagged = !ref.tagged;
        } else {
            ASSERT_TRUE(r.alive(ref.e));
            ASSERT_EQ(r.has<X>(ref.e), ref.x.has_value());
            if (ref.x) {
                ASSERT_EQ(r.get<X>(ref.e).value, *ref.x);
            }
        }
        if (i % 97 == 0) {
            int expected{}, actual{};
            for (const auto& m : items) if (m.x && m.tagged) expected += *m.x;
            r.each<Tag, X>([&](Entity, Tag&, const X& x) { actual += x.value; });
            ASSERT_EQ(expected, actual);
            ASSERT_EQ(items.size(), r.size());
        }
    }
}
} // namespace
