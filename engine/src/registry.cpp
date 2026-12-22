#include "sentinel/ecs/registry.hpp"

#include <atomic>

namespace sentinel {

namespace {
std::atomic<std::uint64_t> next_world{1};
}

Registry::Registry() : id_(next_world.fetch_add(1, std::memory_order_relaxed)) {}

void Registry::check_writable() const {
    if (depth_ != 0) throw std::logic_error("use deferred commands inside a query");
}

Entity Registry::create() {
    check_writable();
    auto index = free_;
    if (index == Entity::invalid) {
        if (slots_.size() == Entity::invalid) throw std::length_error("no free entity slots");
        index = static_cast<std::uint32_t>(slots_.size());
        slots_.emplace_back();
    } else {
        free_ = slots_[index].next;
    }
    auto& slot = slots_[index];
    slot.used = true;
    ++live_;
    return {index, slot.generation, id_};
}

bool Registry::alive(Entity e) const noexcept {
    return e.world == id_ && e.index < slots_.size() && slots_[e.index].used
        && slots_[e.index].generation == e.generation;
}

bool Registry::destroy(Entity e) {
    check_writable();
    if (!alive(e)) return false;
    for (auto& [_, pool] : pools_) pool->erase(e);
    auto& slot = slots_[e.index];
    slot.used = false;
    --live_;
    // Retire an exhausted slot permanently instead of wrapping the generation.
    if (slot.generation != std::numeric_limits<std::uint32_t>::max()) {
        ++slot.generation;
        slot.next = free_;
        free_ = e.index;
    }
    return true;
}

} // namespace sentinel
