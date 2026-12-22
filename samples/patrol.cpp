#include "patrol.hpp"

#include <cstdlib>
#include <limits>

namespace patrol {
namespace {

using namespace sentinel;

struct Arrived { Entity guard; };
struct Signal { Point at; };

void record(Journal& journal, Record entry) {
    constexpr std::size_t max_entries = 32;
    if (journal.size() == max_entries) journal.pop_back();
    journal.push_front(entry);
}

// Integer interpolation from a fixed origin. No accumulated floating point
// drift, including when a new signal interrupts an existing trip.
Travel trip(Point from, Point to, int speed) {
    const int dx = std::abs(from.x - to.x);
    const int dy = std::abs(from.y - to.y);
    const int distance = std::max(dx, dy) + std::min(dx, dy) / 2;
    return {from, to, std::max(1, (distance + speed - 1) / speed), 0};
}

void resume(Registry& registry, Entity guard) {
    auto& unit = registry.get<Unit>(guard);
    unit.mode = Mode::returning;
    unit.remaining = 0;
    registry.get<Travel>(guard) =
        trip(registry.get<Position>(guard).at, routes[unit.id][unit.next], 1);
}

class Movement final : public System {
public:
    void update(World& world, Tick) override {
        world.entities.each<Travel, Position>([&](Entity e, Travel& leg, Position& pos) {
            if (leg.elapsed == leg.duration) return;
            ++leg.elapsed;
            auto lerp = [&](int a, int b) { return a + (b - a) * leg.elapsed / leg.duration; };
            pos.at = {lerp(leg.from.x, leg.to.x), lerp(leg.from.y, leg.to.y)};
            if (leg.elapsed == leg.duration) world.events.post(Arrived{e});
        });
    }
};

class PatrolRoutes final : public System {
public:
    explicit PatrolRoutes(Journal& journal) : journal_(journal) {}

    void start(World& world) override {
        arrived_ = world.events.subscribe<Arrived>([this, &world](const Arrived& event) {
            auto& reg = world.entities;
            const auto e = event.guard;
            auto& unit = reg.get<Unit>(e);
            const auto at = reg.get<Position>(e).at;
            if (unit.mode == Mode::respond) {
                unit.mode = Mode::scan;
                unit.remaining = scan_ticks;
                record(journal_, {tick_, Action::arrived, unit.id, at});
            } else {
                unit.mode = Mode::patrol;
                unit.next = (unit.next + 1) % routes[unit.id].size();
                reg.get<Travel>(e) = trip(at, routes[unit.id][unit.next], 1);
                record(journal_, {tick_, Action::waypoint, unit.id, at});
            }
        });
    }

    void update(World&, Tick tick) override { tick_ = tick.number; }
    void stop(World&) noexcept override { arrived_.reset(); }

private:
    Journal& journal_;
    Connection arrived_;
    std::uint64_t tick_{};
};

class Dispatch final : public System {
public:
    Dispatch(Journal& journal, Entity& beacon) : journal_(journal), beacon_(beacon) {}

    void start(World& world) override {
        signal_ = world.events.subscribe<Signal>([this, &world](Signal request) {
            // All arrivals in this tick must settle before reassigning a guard.
            world.commands.defer([this, request](Registry& reg) { assign(reg, request.at); });
        });
    }

    void update(World& world, Tick tick) override {
        tick_ = tick.number;
        world.entities.each<Unit>([&](Entity e, Unit& unit) {
            if (unit.mode != Mode::scan || --unit.remaining > 0) return;
            const auto at = world.entities.get<Position>(e).at;
            resume(world.entities, e);
            world.commands.destroy(beacon_);
            beacon_ = {};
            record(journal_, {tick_, Action::resumed, unit.id, at});
        });
    }

    void stop(World&) noexcept override { signal_.reset(); }

private:
    void assign(Registry& reg, Point target) {
        Entity nearest;
        int best = std::numeric_limits<int>::max();
        std::size_t id = unit_count;
        reg.each<Unit, Position>([&](Entity e, Unit& unit, const Position& pos) {
            if (unit.mode == Mode::scan || unit.mode == Mode::respond) {
                record(journal_, {tick_, Action::replaced, unit.id, pos.at});
                resume(reg, e);
            }
            const auto dx = pos.at.x - target.x;
            const auto dy = pos.at.y - target.y;
            const int distance = dx * dx + dy * dy;
            if (distance < best || (distance == best && unit.id < id)) {
                best = distance;
                id = unit.id;
                nearest = e;
            }
        });
        if (!reg.alive(nearest)) return;
        reg.destroy(beacon_);
        beacon_ = reg.create();
        reg.emplace<Position>(beacon_, target);
        reg.emplace<Beacon>(beacon_, id);
        reg.get<Unit>(nearest).mode = Mode::respond;
        reg.get<Travel>(nearest) = trip(reg.get<Position>(nearest).at, target, 2);
        record(journal_, {tick_, Action::signal, id, target});
    }

    Journal& journal_;
    Entity& beacon_;
    Connection signal_;
    std::uint64_t tick_{};
};

} // namespace

Sandbox::Sandbox(bool profile) {
    constexpr std::array<std::size_t, unit_count> initial{0, 3, 4, 1};
    auto& reg = scene_.world().entities;
    for (std::size_t i = 0; i < unit_count; ++i) {
        const auto current = initial[i];
        const auto next = (current + 1) % routes[i].size();
        const auto origin = routes[i][current];
        const auto e = reg.create();
        guards_[i] = e;
        reg.emplace<Position>(e, origin);
        reg.emplace<Unit>(e, i, next);
        reg.emplace<Travel>(e, trip(origin, routes[i][next], 1));
    }
    scene_.add<PatrolRoutes>("routes", journal_);
    scene_.add<Movement>("movement");
    scene_.add<Dispatch>("dispatch", journal_, beacon_);
    scene_.after("movement", "dispatch");
    scene_.after("routes", "movement");
    if (profile) scene_.enable_profiling();
    scene_.start();
    record(journal_, {0, Action::startup, 0, {}});
}

void Sandbox::signal(Point point) {
    if (point.x < 0 || point.y < 0 || point.x >= width || point.y >= height) {
        throw std::out_of_range("signal outside patrol area");
    }
    scene_.world().events.post(Signal{point});
}

std::uint64_t Sandbox::checksum() const {
    // Hash explicit values only, never padding, addresses or registry IDs.
    std::uint64_t result = 14695981039346656037ull;
    auto mix = [&](std::uint64_t value) { result = (result ^ value) * 1099511628211ull; };
    mix(stats().ticks);
    for (auto guard : guards_) {
        const auto& unit = entities().get<Unit>(guard);
        const auto at = entities().get<Position>(guard).at;
        const auto& leg = entities().get<Travel>(guard);
        mix(unit.id);
        mix(unit.next);
        mix(static_cast<std::uint64_t>(unit.mode));
        mix(unit.remaining);
        mix(at.x);
        mix(at.y);
        mix(leg.from.x);
        mix(leg.from.y);
        mix(leg.to.x);
        mix(leg.to.y);
        mix(leg.duration);
        mix(leg.elapsed);
    }
    if (const auto* marker = entities().try_get<Beacon>(beacon_)) {
        const auto at = entities().get<Position>(beacon_).at;
        mix(marker->responder);
        mix(at.x);
        mix(at.y);
    }
    return result;
}

} // namespace patrol
