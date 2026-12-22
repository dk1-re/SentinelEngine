#pragma once

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <cstddef>
#include <deque>
#include <functional>
#include <future>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <type_traits>
#include <utility>
#include <vector>

namespace sentinel {

// CPU work only. Workers consume immutable snapshots or disjoint spans. World
// mutation and the event bus stay on the simulation thread.
class JobPool {
public:
    explicit JobPool(std::size_t workers);
    ~JobPool();
    JobPool(const JobPool&) = delete;
    JobPool& operator=(const JobPool&) = delete;

    template<class Fn>
    [[nodiscard]] auto submit(Fn&& fn) {
        using Result = std::invoke_result_t<std::decay_t<Fn>&>;
        auto job = std::make_shared<std::packaged_task<Result()>>(std::forward<Fn>(fn));
        auto future = job->get_future();
        {
            std::lock_guard lock(mutex_);
            if (closing_) throw std::logic_error("job pool closed");
            jobs_.emplace_back([job = std::move(job)] { (*job)(); });
        }
        ready_.notify_one();
        return future;
    }

    // fn(begin,end) may run concurrently. The call returns only after every
    // accepted range has finished, including when one of the ranges throws.
    template<class Fn>
    void parallel_for(std::size_t count, std::size_t grain, Fn&& fn) {
        if (grain == 0) throw std::invalid_argument("zero grain");
        if (count == 0) return;
        if (current_ == this) {
            // A worker must never wait for a second free worker in its own pool.
            for (std::size_t i = 0; i < count;) {
                const auto next = i + std::min(grain, count - i);
                std::invoke(fn, i, next);
                i = next;
            }
            return;
        }
        std::vector<std::future<void>> done;
        done.reserve(1 + (count - 1) / grain);
        std::exception_ptr error;
        try {
            for (std::size_t i = 0; i < count;) {
                const auto next = i + std::min(grain, count - i);
                done.push_back(submit([&fn, i, next] { std::invoke(fn, i, next); }));
                i = next;
            }
        } catch (...) {
            error = std::current_exception();
        }
        for (auto& task : done) {
            try {
                task.get();
            } catch (...) {
                if (!error) error = std::current_exception();
            }
        }
        if (error) std::rethrow_exception(error);
    }

    // Keep at most one task per worker in flight for irregular, fine-grained
    // jobs. Re-entrant callers still use the serial fallback in parallel_for.
    template<class Fn>
    void distribute(std::size_t count, std::size_t grain, Fn&& fn) {
        if (!grain) throw std::invalid_argument("zero grain");
        if (!count) return;
        if (current_==this) {
            parallel_for(count,grain,fn);
            return;
        }
        const auto blocks=1+(count-1)/grain;
        std::atomic<std::size_t> next{};
        parallel_for(std::min(size(),blocks),1,[&](auto,auto) {
            for (;;) {
                auto block=next.load(std::memory_order_relaxed);
                do {
                    if (block>=blocks) return;
                } while (!next.compare_exchange_weak(block,block+1,std::memory_order_relaxed));
                const auto i=block*grain;
                std::invoke(fn,i,i+std::min(grain,count-i));
            }
        });
    }

    // Reject new tasks. Already accepted tasks drain before destruction returns.
    void close() noexcept;
    [[nodiscard]] std::size_t size() const noexcept { return workers_.size(); }

private:
    void run();
    static thread_local JobPool* current_;
    std::mutex mutex_;
    std::condition_variable ready_;
    std::deque<std::function<void()>> jobs_;
    bool closing_{};
    // Destroy first so joins complete before the synchronization primitives die.
    std::vector<std::jthread> workers_;
};

} // namespace sentinel
