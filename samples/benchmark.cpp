#include "benchmark.hpp"

#include "sentinel/core/frame_arena.hpp"
#include "sentinel/core/job_pool.hpp"
#include "sentinel/ecs/registry.hpp"

#include <chrono>
#include <iomanip>
#include <iostream>
#include <span>

namespace patrol {
namespace {

struct Location {
    int x, y;
    friend bool operator==(Location, Location) = default;
};
struct Velocity {
    int x, y;
    friend bool operator==(Velocity, Velocity) = default;
};
struct Body {
    Location pos;
    Velocity velocity;
    friend bool operator==(Body, Body) = default;
};

Body initial(std::size_t i) {
    return {{static_cast<int>((i * 31) % 8192), static_cast<int>((i * 63) % 8192)},
            {1 + static_cast<int>(i % 11), 1 + static_cast<int>(i % 17)}};
}

void integrate(Location& pos, Velocity& velocity) {
    pos.x += velocity.x;
    pos.y += velocity.y;
    if (pos.x < 0 || pos.x > 8191) velocity.x = -velocity.x;
    if (pos.y < 0 || pos.y > 8191) velocity.y = -velocity.y;
}

template<class F>
double time_ms(int ticks, F&& update) {
    using namespace std::chrono;
    const auto start = steady_clock::now();
    for (int frame = 0; frame < ticks; ++frame) update();
    return duration<double, std::milli>(steady_clock::now() - start).count();
}

void parallel_update(sentinel::JobPool& pool, std::span<Body> bodies) {
    const auto grain = std::max<std::size_t>(1024, bodies.size() / (pool.size() * 2));
    pool.parallel_for(bodies.size(), grain, [bodies](std::size_t first, std::size_t last) {
        for (auto& body : bodies.subspan(first, last - first)) integrate(body.pos, body.velocity);
    });
}

class Population {
public:
    explicit Population(std::size_t count) {
        for (std::size_t i = 0; i < count; ++i) {
            const auto body = initial(i);
            const auto e = entities_.create();
            entities_.emplace<Location>(e, body.pos);
            entities_.emplace<Velocity>(e, body.velocity);
        }
    }

    void update_direct() {
        entities_.each<Location, Velocity>([](sentinel::Entity, Location& p, Velocity& v) {
            integrate(p, v);
        });
    }

    void reset() {
        entities_.each<Location, Velocity>([](sentinel::Entity e, Location& p, Velocity& v) {
            const auto body = initial(e.index);
            p = body.pos;
            v = body.velocity;
        });
    }

    void update_staged(sentinel::JobPool& pool, sentinel::FrameArena& arena) {
        // Slots are dense for the entire benchmark: no create/destroy in the
        // timed section. This makes the slot index a valid snapshot offset.
        auto snapshot = arena.uninitialized_array<Body>(entities_.size());
        entities_.each<Location, Velocity>([&](sentinel::Entity e, const Location& p, const Velocity& v) {
            snapshot[e.index] = {p, v};
        });
        parallel_update(pool, snapshot);
        entities_.each<Location, Velocity>([&](sentinel::Entity e, Location& p, Velocity& v) {
            p = snapshot[e.index].pos;
            v = snapshot[e.index].velocity;
        });
    }

    bool matches(std::span<const Body> expected) const {
        std::size_t matched{};
        entities_.each<Location, Velocity>([&](sentinel::Entity e, const Location& p, const Velocity& v) {
            if (Body{p, v} == expected[e.index]) ++matched;
        });
        return matched == expected.size();
    }

private:
    sentinel::Registry entities_;
};

} // namespace

int benchmark(std::size_t count, int ticks) {
    const auto threads = std::clamp(std::thread::hardware_concurrency(), 1u, 8u);
    sentinel::JobPool pool(threads);
    sentinel::FrameArena arena(sizeof(Body) * count + alignof(Body));
    std::vector<Body> serial;
    serial.reserve(count);
    for (std::size_t i = 0; i < count; ++i) serial.push_back(initial(i));
    auto parallel = serial;
    Population population(count);

    const auto a = time_ms(ticks, [&] {
        for (auto& body : serial) integrate(body.pos, body.velocity);
    });
    const auto b = time_ms(ticks, [&] { parallel_update(pool, parallel); });
    const auto c = time_ms(ticks, [&] { population.update_direct(); });
    const bool direct_ok = population.matches(serial);
    population.reset();
    const auto d = time_ms(ticks, [&] {
        population.update_staged(pool, arena);
        arena.release(); // All worker jobs finished and the snapshot is out of scope.
    });
    const bool same = direct_ok && population.matches(serial) && serial == parallel;
    std::cout << "Motion benchmark | bodies=" << count << " ticks=" << ticks
              << " workers=" << pool.size() << std::fixed << std::setprecision(3)
              << " serial_ms=" << a << " parallel_ms=" << b
              << " ecs_ms=" << c << " staged_ms=" << d << " scratch_peak=" << arena.peak()
              << " match=" << (same ? "yes" : "no") << '\n';
    return same ? 0 : 1;
}

} // namespace patrol
