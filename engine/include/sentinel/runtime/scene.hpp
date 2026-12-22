#pragma once

#include "sentinel/core/event_bus.hpp"
#include "sentinel/core/fixed_clock.hpp"
#include "sentinel/ecs/command_buffer.hpp"
#include "profile.hpp"

#include <span>
#include <string>

namespace sentinel {

struct World {
    Registry entities;
    EventBus events;
    CommandBuffer commands;
};

struct Tick {
    std::uint64_t number;
    std::uint32_t hz;
    [[nodiscard]] double seconds() const noexcept { return 1.0 / hz; }
};

class System {
public:
    virtual ~System() = default;
    virtual void start(World&) {}
    virtual void update(World&, Tick) = 0;
    virtual void stop(World&) noexcept {}
};

struct RuntimeStats {
    std::uint64_t ticks{};
    std::uint64_t dropped{};
    std::uint64_t events{};
    std::uint64_t commands{};
};

struct Timing {
    std::string name;
    std::uint64_t calls{};
    std::chrono::nanoseconds total{};
    std::chrono::nanoseconds peak{};
};

// A scene is a single run. Build systems, start once, then step or advance.
// Construct a fresh scene for a restart so no stale handles remain valid.
class Scene {
public:
    enum class State { building, starting, running, updating, stopping, stopped };

    explicit Scene(std::uint32_t hz = 60, std::uint32_t max_steps = 8)
        : clock_(hz, max_steps) {}
    ~Scene() { shutdown(); }
    Scene(const Scene&) = delete;
    Scene& operator=(const Scene&) = delete;

    template<std::derived_from<System> S, class... Args>
    S& add(std::string name, Args&&... args) {
        require(State::building);
        if (name.empty() || std::any_of(systems_.begin(), systems_.end(),
            [&](const auto& slot) { return slot.name == name; })) {
            throw std::invalid_argument("system name must be unique and non-empty");
        }
        auto instance = std::make_unique<S>(std::forward<Args>(args)...);
        auto& ref = *instance;
        systems_.push_back({std::move(name), std::move(instance)});
        return ref;
    }

    // Dependencies are validated as a single graph at start. Unrelated,
    // runnable systems keep their registration order.
    void after(std::string system, std::string prerequisite);
    void enable_profiling();
    [[nodiscard]] const Profile& profile() const noexcept { return profile_; }
    [[nodiscard]] std::span<const Timing> timings() const noexcept { return timings_; }
    void start();
    void step();
    FramePlan advance(std::chrono::nanoseconds elapsed);
    void stop();

    [[nodiscard]] State state() const noexcept { return state_; }
    [[nodiscard]] World& world() noexcept { return world_; }
    [[nodiscard]] const World& world() const noexcept { return world_; }
    [[nodiscard]] const RuntimeStats& stats() const noexcept { return stats_; }
    [[nodiscard]] std::uint32_t hz() const noexcept { return clock_.hz(); }

private:
    struct NamedSystem {
        std::string name;
        std::unique_ptr<System> instance;
    };
    void require(State expected) const;
    void compile_schedule();
    void shutdown() noexcept;

    template<class F>
    void measure(std::size_t index, F&& work) {
        if (!profiling_) {
            work();
            return;
        }
        using namespace std::chrono;
        const auto start_time = steady_clock::now();
        work();
        const auto elapsed = duration_cast<nanoseconds>(steady_clock::now() - start_time);
        auto& sample = timings_[index];
        profile_.record(index,duration_cast<nanoseconds>(start_time.time_since_epoch()),elapsed);
        ++sample.calls;
        sample.total += elapsed;
        sample.peak = std::max(sample.peak, elapsed);
    }

    World world_;
    FixedClock clock_;
    std::vector<NamedSystem> systems_;
    std::vector<std::pair<std::string, std::string>> dependencies_;
    std::vector<std::size_t> order_;
    std::vector<Timing> timings_;
    Profile profile_;
    bool profiling_{};
    std::size_t started_{};
    State state_{State::building};
    RuntimeStats stats_;
};

} // namespace sentinel
