#pragma once

#include "sentinel/core/job_pool.hpp"

#include <cstdint>
#include <filesystem>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>

namespace sentinel::assets {

struct File {
    std::string key;
    std::string bytes;
    std::filesystem::file_time_type stamp;
    std::uint64_t version{};
};
using Handle = std::shared_ptr<const File>;

class Ticket {
public:
    [[nodiscard]] bool ready() const;
    [[nodiscard]] Handle get() const;

private:
    friend class Store;
    struct Load {
        std::string key;
        std::shared_future<Handle> result;
    };
    explicit Ticket(std::shared_ptr<Load> load) : load_(std::move(load)) {}
    std::shared_ptr<Load> load_;
};

struct Statistics {
    std::uint64_t reads{}, coalesced{}, cache_hits{}, publications{};
    std::uint64_t evictions{};
    std::size_t resident_bytes{}, high_water{};
};

// Request, publish and collect are owned by the application thread. Tickets
// and immutable handles can cross threads. The JobPool outlives the store.
class Store {
public:
    Store(std::filesystem::path root, JobPool& workers);
    Store(const Store&) = delete;
    Store& operator=(const Store&) = delete;
    [[nodiscard]] Ticket request(std::string_view path, bool force = false);
    [[nodiscard]] Handle current(std::string_view path) const;
    [[nodiscard]] bool changed(std::string_view path) const;
    // Validate CPU/GPU resources first. A stale ticket or a failed read
    // aborts the whole publication without disturbing the last good handles.
    void publish(std::span<const Ticket> tickets);
    std::size_t collect();
    // Best effort. In-flight reloads and handles held by clients stay pinned.
    std::size_t trim(std::size_t budget_bytes);
    [[nodiscard]] const Statistics& stats() const noexcept { return stats_; }

private:
    struct Entry {
        Handle current;
        std::weak_ptr<Ticket::Load> pending;
        std::uint64_t latest{};
        mutable std::uint64_t touched{};
    };
    std::string key(std::string_view path) const;
    std::filesystem::path root_;
    JobPool& workers_;
    std::unordered_map<std::string, Entry> entries_;
    std::uint64_t next_{1};
    mutable std::uint64_t clock_{};
    Statistics stats_{};
};

struct Image {
    int width{}, height{};
    std::vector<std::uint8_t> rgb;
};
[[nodiscard]] Image decode_ppm(std::string_view text);

} // namespace sentinel::assets
