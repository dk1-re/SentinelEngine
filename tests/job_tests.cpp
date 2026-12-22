#include "sentinel/core/job_pool.hpp"

#include <atomic>
#include <gtest/gtest.h>

namespace {
using namespace sentinel;

TEST(JobPool, SupportsMoveOnlyTasksAndPropagatesErrors) {
    JobPool jobs(2);
    auto future = jobs.submit([value = std::make_unique<int>(37)] { return *value + 5; });
    auto error = jobs.submit([] { throw std::runtime_error("failed job"); });
    EXPECT_EQ(future.get(), 42);
    EXPECT_THROW(error.get(), std::runtime_error);
    EXPECT_EQ(jobs.submit([] { return 7; }).get(), 7);
}

TEST(JobPool, RangePartitionCoversRemainderExactlyOnce) {
    JobPool jobs(4);
    std::vector<int> visits(4099);
    jobs.parallel_for(visits.size(), 64, [&](auto first, auto last) {
        for (auto i = first; i < last; ++i) ++visits[i];
    });
    EXPECT_TRUE(std::all_of(visits.begin(), visits.end(), [](int n) { return n == 1; }));
    jobs.parallel_for(0, 1, [](auto, auto) { FAIL(); });
    EXPECT_THROW(jobs.parallel_for(8, 0, [](auto, auto) {}), std::invalid_argument);
    EXPECT_THROW((void)JobPool(0), std::invalid_argument);
}

TEST(JobPool, WaitsForAcceptedJobsBeforeRethrowingRangeError) {
    JobPool jobs(3);
    std::atomic<int> processed{};
    auto batch = [&] {
        jobs.parallel_for(100, 1, [&](auto i, auto) {
            if (i == 13) throw std::runtime_error("bad range");
            ++processed;
        });
    };
    EXPECT_THROW(batch(), std::runtime_error);
    EXPECT_EQ(processed.load(), 99);
}

TEST(JobPool, SingleWorkerCanRunANestedParallelLoop) {
    JobPool jobs(1);
    auto total = jobs.submit([&] {
        std::size_t count{};
        jobs.parallel_for(97, 10, [&](auto first, auto last) { count += last - first; });
        return count;
    });
    EXPECT_EQ(total.get(), 97u);
}

TEST(JobPool, ShutdownDrainsAcceptedTasksAndRejectsNewOnes) {
    std::atomic<int> processed{};
    std::vector<std::future<void>> done;
    {
        JobPool jobs(3);
        for (int i = 0; i < 128; ++i) done.push_back(jobs.submit([&] { ++processed; }));
        jobs.close();
        jobs.close();
        EXPECT_THROW((void)jobs.submit([] {}), std::logic_error);
    }
    EXPECT_EQ(processed.load(), 128);
    for (auto& f : done) EXPECT_NO_THROW(f.get());
}
} // namespace
