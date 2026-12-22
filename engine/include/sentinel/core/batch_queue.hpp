#pragma once

#include <functional>
#include <stdexcept>
#include <utility>
#include <vector>

namespace sentinel::detail {

// A batch is closed before its first callback. Work posted from a callback is
// always part of the next batch, even if a callback throws.
template<class... Args>
class BatchQueue {
public:
    using Task = std::function<void(Args...)>;

    void push(Task task) {
        if (!task) throw std::invalid_argument("empty queued task");
        pending_.push_back(std::move(task));
    }

    std::size_t drain(Args... args) {
        if (busy_) throw std::logic_error("recursive queue drain");
        if (pending_.empty()) return 0;
        busy_ = true;
        active_.swap(pending_);
        struct Reset {
            BatchQueue& queue;
            ~Reset() {
                queue.active_.clear();
                queue.busy_ = false;
            }
        } reset{*this};
        for (auto& task : active_) task(args...);
        return active_.size();
    }

    [[nodiscard]] std::size_t size() const noexcept { return pending_.size(); }
    void clear() noexcept { pending_.clear(); }

private:
    std::vector<Task> pending_;
    std::vector<Task> active_;
    bool busy_{};
};

} // namespace sentinel::detail
