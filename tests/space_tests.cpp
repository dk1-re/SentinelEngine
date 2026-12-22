#include "sentinel/physics/space.hpp"

#include <gtest/gtest.h>
#include <algorithm>
#include <array>
#include <random>

namespace {
using namespace sentinel::physics;
constexpr Box domain{{-100,-100}, {100,100}};

Space make(std::initializer_list<Collider> set) {
    Space space(domain, 6, 1);
    space.rebuild(set);
    return space;
}

TEST(Space, RayUsesMetresSortedByDistanceAndStableId) {
    const auto s = make({{8, {{7,-1},{8,1}}}, {3, {{1,-2},{2,2}}}, {2, {{1,-1},{3,1}}}});
    const auto hit = s.ray({-5,0}, {30,0}, 10);
    ASSERT_TRUE(hit);
    EXPECT_EQ(hit->id, 2u);
    EXPECT_FLOAT_EQ(hit->distance, 6);
    EXPECT_FLOAT_EQ(hit->normal.x, -1);
    EXPECT_FALSE(s.ray({-5,0}, {30,0}, 5.99f));
    EXPECT_FALSE(s.ray({-5,0}, {0,1}, 50));
    EXPECT_THROW((void)s.ray({}, {}, 1), std::invalid_argument);
}

TEST(Space, SweepDoesNotTunnelAndConservesTangentialMotion) {
    const auto s = make({{1, {{0,-30},{0.001f,30}}}});
    const auto motion = s.slide({-10,-5}, 0.5f, {80,14});
    ASSERT_EQ(motion.contacts.size(), 1u);
    EXPECT_NEAR(motion.position.x, -0.5f, 0.001f);
    EXPECT_NEAR(motion.position.z, 9, 0.001f);
    EXPECT_FALSE(motion.exhausted);
    EXPECT_TRUE(s.overlaps(motion.position, 0.5f).empty());
}

TEST(Space, RoundedCornerDoesNotGenerateSquareFalsePositives) {
    const auto s = make({{7, {{2,2},{5,5}}}});
    EXPECT_FALSE(s.sweep({}, 1, {1.1f,1.1f}));
    const auto hit = s.sweep({}, 1, {6,6});
    ASSERT_TRUE(hit);
    EXPECT_NEAR(hit->center.x, 2 - std::sqrt(0.5f), 0.0001f);
    EXPECT_NEAR(hit->normal.z, -std::sqrt(0.5f), 0.0001f);
    EXPECT_NEAR(length(hit->normal), 1, 0.0001f);
}

TEST(Space, CircleAgainstCircleAndSeparatingContacts) {
    const auto s = make({Collider::circle(13, {5,2}, 1.5f)});
    const auto hit = s.sweep({0,2}, 0.5f, {10,0});
    ASSERT_TRUE(hit);
    EXPECT_FLOAT_EQ(hit->distance, 3);
    EXPECT_FALSE(s.sweep({3,2}, 0.5f, {-2,0}));
    EXPECT_TRUE(s.overlaps({3,2}, 0.5f).size() == 1u);
    EXPECT_TRUE(s.overlaps({3,0}, 0.5f).empty());
}

TEST(Space, RecoveryFromPenetrationAndInsideCorner) {
    const auto s = make({{1, {{1,-8},{4,8}}}, {2, {{-8,1},{8,4}}}});
    auto initial = s.slide({1.2f,0}, 0.2f, {});
    EXPECT_LT(initial.position.x, 0.8f);
    EXPECT_TRUE(s.overlaps(initial.position, 0.2f).empty());
    auto m = s.slide({0,0}, 0.25f, {3,3});
    EXPECT_EQ(m.contacts.size(), 2u);
    EXPECT_NEAR(m.position.x, 0.75f, 0.001f);
    EXPECT_NEAR(m.position.z, 0.75f, 0.001f);
    EXPECT_TRUE(s.slide({0,0}, 0.25f, {3,3}, {}, 1).exhausted);
}

TEST(Space, MasksSensorsAndIgnoreId) {
    const auto s = make({Collider::circle(4, {0,0}, 1, 2, true), {9, {{4,-1},{5,1}}, 4}});
    const auto solid = s.ray({-3,0}, {1,0}, 10);
    ASSERT_TRUE(solid);
    EXPECT_EQ(solid->id, 9u);
    EXPECT_FALSE(s.ray({-3,0}, {1,0}, 10, {4, true, 9}));
    EXPECT_EQ(s.query(domain, {2, true}), (std::vector<Id>{4}));
    EXPECT_EQ(s.overlaps({}, 0.1f, {2, true}), (std::vector<Id>{4}));
}

TEST(Space, InvalidRebuildPreservesPreviousTree) {
    auto s = make({{1, {{-5,-5},{5,5}}}});
    const std::array<Collider, 2> dup{{{1,domain}, {1,domain}}};
    EXPECT_THROW(s.rebuild(dup), std::invalid_argument);
    EXPECT_THROW((void)s.slide({}, -1, {}), std::invalid_argument);
    EXPECT_EQ(s.query(domain), (std::vector<Id>{1}));
}

TEST(Space, RandomBroadPhaseAndRaysAgreeWithFlatReference) {
    std::mt19937 rng(1729);
    std::uniform_real_distribution<float> coord(-90,90);
    std::vector<Collider> shapes;
    for (Id i = 1; i <= 250; ++i) {
        const Vec p{coord(rng),coord(rng)};
        if (i % 2) shapes.push_back({i, Box::around(p, {2,3})});
        else shapes.push_back(Collider::circle(i, p, 1.75f));
    }
    Space tree(domain, 5, 3), flat(domain, 0);
    tree.rebuild(shapes);
    flat.rebuild(shapes);
    ASSERT_GT(tree.partitions().size(), 4u);
    for (int i = 0; i < 1000; ++i) {
        const Vec p{coord(rng),coord(rng)}, d{coord(rng),coord(rng)};
        std::vector<Id> expected;
        const auto area = Box::around(p, {8,5});
        for (const auto& s : shapes) if (s.bounds.touches(area)) expected.push_back(s.id);
        ASSERT_EQ(tree.query(area), expected);
        auto a = tree.sweep(p, i % 2 ? 0.0f : 0.3f, d);
        auto b = flat.sweep(p, i % 2 ? 0.0f : 0.3f, d);
        ASSERT_EQ(a.has_value(), b.has_value());
        if (a) {
            ASSERT_EQ(a->id, b->id);
            ASSERT_FLOAT_EQ(a->distance, b->distance);
        }
    }
}

TEST(Triggers, EnterStayAndExitHaveNoDuplicates) {
    TriggerTracker tracker;
    EXPECT_EQ(tracker.update({10,2,2}).entered, (std::vector<Id>{2,10}));
    const auto next = tracker.update({1,10});
    EXPECT_EQ(next.entered, (std::vector<Id>{1}));
    EXPECT_EQ(next.stayed, (std::vector<Id>{10}));
    EXPECT_EQ(next.exited, (std::vector<Id>{2}));
    EXPECT_EQ(tracker.update({}).exited, (std::vector<Id>{1,10}));
}
} // namespace
