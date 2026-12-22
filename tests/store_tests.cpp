#include "sentinel/assets/store.hpp"

#include <array>
#include <fstream>
#include <gtest/gtest.h>
#include <random>

namespace {
using namespace sentinel::assets;
namespace fs = std::filesystem;
class Assets : public testing::Test {
public:
    void SetUp() override {
        root = fs::current_path() / ("asset-test-" + std::to_string(std::random_device{}()));
        ASSERT_TRUE(fs::create_directory(root));
        write("a", "one");
        write("b", "two");
    }
    void TearDown() override {
        for (const char* file : {"a","b"}) fs::remove(root / file);
        fs::remove(root);
    }
    void write(const char* name, const char* data) {
        std::ofstream(root / name, std::ios::binary) << data;
    }
    fs::path root;
    sentinel::JobPool workers{2};
};

TEST_F(Assets, CoalescesAndRetainsLiveImmutableHandles) {
    Store cache(root, workers);
    Handle first;
    {
        const std::array batch{cache.request("./a")};
        auto copy = cache.request("a");
        EXPECT_EQ(cache.stats().reads, 1u);
        EXPECT_EQ(cache.stats().coalesced, 1u);
        first = copy.get();
        EXPECT_EQ(first, batch[0].get());
        EXPECT_TRUE(copy.ready());
        EXPECT_FALSE(cache.current("a"));
        cache.publish(batch);
        EXPECT_EQ(cache.request("a").get(), first);
        EXPECT_EQ(cache.stats().cache_hits, 1u);
        EXPECT_EQ(cache.collect(), 0u);
    }
    first.reset();
    EXPECT_EQ(cache.collect(), 1u);
}

TEST_F(Assets, MissingFileAndStaleBatchCannotOverwriteValidData) {
    Store cache(root, workers);
    const std::array first{cache.request("a"), cache.request("b")};
    cache.publish(first);
    auto keep = cache.current("a");
    write("a","third version");
    EXPECT_TRUE(cache.changed("a"));
    const std::array bad{cache.request("a"), cache.request("missing")};
    EXPECT_THROW(cache.publish(bad), std::runtime_error);
    EXPECT_EQ(cache.current("a"), keep);
    const std::array newer{cache.request("a",true)};
    EXPECT_THROW(cache.publish(std::span(bad).first(1)), std::logic_error);
    cache.publish(newer);
    EXPECT_EQ(keep->bytes, "one");
    EXPECT_EQ(cache.current("a")->bytes, "third version");
    EXPECT_FALSE(cache.changed("a"));
}

TEST_F(Assets, RejectsPathEscapeAndForeignOrDuplicateTickets) {
    Store one(root, workers), two(root, workers);
    EXPECT_THROW((void)one.request("../escape.txt"), std::invalid_argument);
    EXPECT_THROW((void)one.request((root / "a").string()), std::invalid_argument);
    const std::array first{one.request("a")};
    const std::array second{two.request("a")};
    EXPECT_THROW(one.publish(second), std::logic_error);
    const std::array dup{first[0], first[0]};
    EXPECT_THROW(one.publish(dup), std::logic_error);
    EXPECT_FALSE(one.current("a"));
}

TEST_F(Assets, ByteBudgetEvictsLeastRecentlyUsedAndHonoursPins) {
    Store cache(root,workers);
    cache.publish(std::array{cache.request("a"),cache.request("b")});
    EXPECT_EQ(cache.stats().resident_bytes,6u);
    (void)cache.current("a");
    EXPECT_EQ(cache.trim(3),1u);
    EXPECT_FALSE(cache.current("b"));
    auto pin=cache.current("a");
    ASSERT_TRUE(pin);
    EXPECT_EQ(cache.trim(0),0u);
    pin.reset();
    EXPECT_EQ(cache.trim(0),1u);
    EXPECT_EQ(cache.stats().resident_bytes,0u);
    EXPECT_EQ(cache.stats().high_water,6u);
    EXPECT_EQ(cache.stats().evictions,2u);
}
TEST_F(Assets, InFlightReplacementAndOldHandlesHaveSeparateLifetimes) {
    Store cache(root,workers);
    cache.publish(std::array{cache.request("a")});
    write("a","changed");
    {
        auto reload=cache.request("a",true);
        EXPECT_EQ(cache.trim(0),0u);
        auto prior=cache.current("a");
        cache.publish(std::span(&reload,1));
        EXPECT_EQ(prior->bytes,"one");
        EXPECT_EQ(cache.stats().resident_bytes,7u);
        EXPECT_EQ(cache.trim(0),0u);
    }
    EXPECT_EQ(cache.collect(),1u);
    EXPECT_EQ(cache.stats().resident_bytes,0u);
}
TEST_F(Assets, FailedBatchDoesNotChangeCacheAccounting) {
    Store cache(root,workers);
    cache.publish(std::array{cache.request("b")});
    const std::array broken{cache.request("a"),cache.request("missing")};
    EXPECT_THROW(cache.publish(broken),std::runtime_error);
    EXPECT_EQ(cache.stats().resident_bytes,3u);
    EXPECT_EQ(cache.stats().high_water,3u);
    EXPECT_EQ(cache.stats().publications,1u);
}

TEST(Images, DecodeCommentsValidateDimensionsAndRejectTruncation) {
    auto texture = decode_ppm("P3\n# palette\n2 1\n15\n0 15 8  7 0 15");
    EXPECT_EQ(texture.rgb, (std::vector<std::uint8_t>{0,255,136,119,0,255}));
    EXPECT_THROW((void)decode_ppm("P3 9000 1 255 0 0 0"), std::invalid_argument);
    EXPECT_THROW((void)decode_ppm("P3 2 1 255 0 0 0"), std::invalid_argument);
    EXPECT_THROW((void)decode_ppm("P3 1 1 255 256 0 -1"), std::invalid_argument);
}
} // namespace
