#pragma once

#include <algorithm>
#include <cstddef>
#include <memory>
#include <memory_resource>
#include <span>
#include <stdexcept>
#include <type_traits>

namespace sentinel {

// A bounded scratch resource. Only the owning thread allocates. Worker jobs
// can use the resulting spans until they complete. Destroy all PMR containers
// before release(); the arena neither owns nor destroys their elements.
class FrameArena final : public std::pmr::memory_resource {
public:
    explicit FrameArena(std::size_t bytes)
        : storage_(std::make_unique_for_overwrite<std::byte[]>(bytes)), capacity_(bytes) {
        if (!bytes) throw std::invalid_argument("arena size must be positive");
    }
    FrameArena(const FrameArena&) = delete;
    FrameArena& operator=(const FrameArena&) = delete;

    // Explicitly start trivial object lifetimes without allocating a vector's
    // implementation-specific debug proxy. Write every element before reading.
    template<class T>
        requires (std::is_trivially_default_constructible_v<T> && std::is_trivially_destructible_v<T>)
    [[nodiscard]] std::span<T> uninitialized_array(std::size_t count) {
        if (count == 0) return {};
        auto* data = std::pmr::polymorphic_allocator<T>{this}.allocate(count);
        std::uninitialized_default_construct_n(data, count);
        return {data, count};
    }

    void release() noexcept { used_ = 0; }
    [[nodiscard]] std::size_t capacity() const noexcept { return capacity_; }
    [[nodiscard]] std::size_t used() const noexcept { return used_; }
    [[nodiscard]] std::size_t peak() const noexcept { return peak_; }

private:
    void* do_allocate(std::size_t bytes, std::size_t alignment) override {
        bytes = std::max<std::size_t>(bytes, 1);
        auto space = capacity_ - used_;
        void* start = storage_.get() + used_;
        if (bytes > space || !std::align(alignment, bytes, start, space)) throw std::bad_alloc{};
        used_ = capacity_ - space + bytes;
        peak_ = std::max(peak_, used_);
        return start;
    }
    void do_deallocate(void*, std::size_t, std::size_t) noexcept override {}
    bool do_is_equal(const std::pmr::memory_resource& other) const noexcept override {
        return this == &other;
    }

    std::unique_ptr<std::byte[]> storage_;
    std::size_t capacity_{};
    std::size_t used_{};
    std::size_t peak_{};
};

} // namespace sentinel
