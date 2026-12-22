#include "sentinel/core/frame_arena.hpp"

#include <cstdint>
#include <gtest/gtest.h>

namespace {

TEST(FrameArena, AlignsOveralignedDataAndReusesBytesAfterRelease) {
    sentinel::FrameArena arena(512);
    struct alignas(64) Block { std::byte data[64]; };
    auto* first = arena.allocate(3, 1);
    {
        std::pmr::vector<Block> blocks(&arena);
        blocks.resize(3);
        EXPECT_EQ(reinterpret_cast<std::uintptr_t>(blocks.data()) % alignof(Block), 0u);
        EXPECT_GE(arena.used(), 3u + sizeof(Block) * blocks.size());
    }
    const auto high_water = arena.peak();
    EXPECT_GT(high_water, 0u);
    arena.release();
    EXPECT_EQ(arena.used(), 0u);
    EXPECT_EQ(arena.allocate(3, 1), first);
    EXPECT_EQ(arena.peak(), high_water);
}

TEST(FrameArena, TrivialSnapshotFitsAnExactBudgetInBothBuildModes) {
    struct Body { int x, y, vx, vy; };
    sentinel::FrameArena arena(5003 * sizeof(Body));
    EXPECT_TRUE(arena.uninitialized_array<Body>(0).empty());
    for (int pass = 0; pass < 3; ++pass) {
        auto bodies = arena.uninitialized_array<Body>(5003);
        ASSERT_EQ(bodies.size(), 5003u);
        for (auto& b : bodies) b = {pass, 2, 3, 4};
        EXPECT_EQ(bodies.back().x, pass);
        EXPECT_EQ(arena.used(), arena.capacity());
        EXPECT_THROW((void)arena.uninitialized_array<Body>(1), std::bad_alloc);
        arena.release();
    }
}

TEST(FrameArena, NeverFallsBackToHeapOnExhaustion) {
    EXPECT_THROW((void)sentinel::FrameArena(0), std::invalid_argument);
    sentinel::FrameArena arena(128);
    auto* first = arena.allocate(arena.capacity(), 1);
    EXPECT_THROW((void)arena.allocate(1, 1), std::bad_alloc);
    EXPECT_EQ(arena.used(), 128u);
    arena.deallocate(first, 128, 1);
    EXPECT_EQ(arena.used(), 128u);
    arena.release();
    EXPECT_EQ(arena.allocate(128, 1), first);
}

} // namespace
