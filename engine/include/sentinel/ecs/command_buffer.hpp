#pragma once

#include "sentinel/core/batch_queue.hpp"
#include "sentinel/ecs/registry.hpp"

namespace sentinel {

class CommandBuffer {
public:
    void defer(std::function<void(Registry&)> command) { queue_.push(std::move(command)); }
    void destroy(Entity e) { defer([e](Registry& r) { r.destroy(e); }); }

    template<detail::Component T>
    void remove(Entity e) { defer([e](Registry& r) { r.remove<T>(e); }); }

    std::size_t flush(Registry& r) { return queue_.drain(r); }
    void clear() noexcept { queue_.clear(); }
    [[nodiscard]] std::size_t pending() const noexcept { return queue_.size(); }

private:
    detail::BatchQueue<Registry&> queue_;
};

} // namespace sentinel
