#include "sentinel/core/job_pool.hpp"

namespace sentinel {

thread_local JobPool* JobPool::current_{};

JobPool::JobPool(std::size_t workers) {
    if (workers == 0) throw std::invalid_argument("pool needs at least one worker");
    workers_.reserve(workers);
    try {
        for (std::size_t i = 0; i < workers; ++i) {
            workers_.emplace_back([this] { run(); });
        }
    } catch (...) {
        close();
        throw;
    }
}

JobPool::~JobPool() {
    close();
}

void JobPool::close() noexcept {
    {
        std::lock_guard lock(mutex_);
        closing_ = true;
    }
    ready_.notify_all();
}

void JobPool::run() {
    current_ = this;
    for (;;) {
        std::function<void()> task;
        {
            std::unique_lock lock(mutex_);
            ready_.wait(lock, [this] { return closing_ || !jobs_.empty(); });
            if (jobs_.empty()) break;
            task = std::move(jobs_.front());
            jobs_.pop_front();
        }
        task();
    }
    current_ = nullptr;
}

} // namespace sentinel
