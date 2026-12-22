#include "sentinel/runtime/scene.hpp"

#include <queue>

namespace sentinel {

void Scene::require(State expected) const {
    if (state_ != expected) throw std::logic_error("invalid scene lifecycle transition");
}

void Scene::after(std::string system, std::string prerequisite) {
    require(State::building);
    const auto edge = std::make_pair(std::move(system), std::move(prerequisite));
    if (std::find(dependencies_.begin(), dependencies_.end(), edge) == dependencies_.end()) {
        dependencies_.push_back(edge);
    }
}

void Scene::enable_profiling() {
    require(State::building);
    profiling_ = true;
}

void Scene::compile_schedule() {
    const auto n = systems_.size();
    std::unordered_map<std::string, std::size_t> indices;
    std::vector<std::vector<std::size_t>> successors(n);
    std::vector<std::size_t> waiting(n, 0);
    for (std::size_t i = 0; i < n; ++i) indices.emplace(systems_[i].name, i);
    auto lookup = [&](const std::string& name) {
        const auto it = indices.find(name);
        if (it == indices.end()) throw std::invalid_argument("unknown system: " + name);
        return it->second;
    };
    for (const auto& [dependent, prerequisite] : dependencies_) {
        const auto from = lookup(prerequisite);
        const auto to = lookup(dependent);
        successors[from].push_back(to);
        ++waiting[to];
    }
    // Kahn's algorithm with a min-heap to make every tie deterministic.
    std::priority_queue<std::size_t, std::vector<std::size_t>, std::greater<>> ready;
    for (std::size_t i = 0; i < n; ++i) if (!waiting[i]) ready.push(i);
    order_.reserve(n);
    while (!ready.empty()) {
        const auto i = ready.top();
        ready.pop();
        order_.push_back(i);
        for (auto next : successors[i]) if (--waiting[next] == 0) ready.push(next);
    }
    if (order_.size() != n) {
        std::string blocked;
        for (std::size_t i = 0; i < n; ++i) {
            if (waiting[i] != 0) blocked += " " + systems_[i].name;
        }
        throw std::invalid_argument("dependency cycle blocks:" + blocked);
    }
    if (profiling_) {
        timings_.reserve(n + 2);
        for (auto i : order_) timings_.push_back({systems_[i].name});
        timings_.push_back({"events.dispatch"});
        timings_.push_back({"commands.flush"});
        profile_.prepare(timings_.size());
    }
}

void Scene::start() {
    require(State::building);
    state_ = State::starting;
    try {
        compile_schedule();
        for (auto i : order_) {
            systems_[i].instance->start(world_);
            ++started_;
        }
        state_ = State::running;
    } catch (...) {
        shutdown();
        throw;
    }
}

void Scene::step() {
    require(State::running);
    state_ = State::updating;
    try {
        const Tick tick{stats_.ticks + 1, clock_.hz()};
        for (std::size_t i = 0; i < order_.size(); ++i) {
            measure(i, [&] { systems_[order_[i]].instance->update(world_, tick); });
        }
        measure(order_.size(), [&] { stats_.events += world_.events.dispatch(); });
        measure(order_.size() + 1, [&] { stats_.commands += world_.commands.flush(world_.entities); });
        if (profiling_) profile_.commit();
        ++stats_.ticks;
        state_ = State::running;
    } catch (...) {
        // A partial tick is not safe to retry. Unwind subscribers and discard
        // any queued work that might close over systems being stopped.
        shutdown();
        throw;
    }
}

FramePlan Scene::advance(std::chrono::nanoseconds elapsed) {
    require(State::running);
    const auto plan = clock_.consume(elapsed);
    stats_.dropped += plan.dropped;
    for (std::uint32_t i = 0; i < plan.steps; ++i) step();
    return plan;
}

void Scene::stop() {
    if (state_ == State::stopped) return;
    require(State::running);
    shutdown();
}

void Scene::shutdown() noexcept {
    if (state_ == State::stopped) return;
    state_ = State::stopping;
    while (started_ > 0) systems_[order_[--started_]].instance->stop(world_);
    world_.events.clear();
    world_.commands.clear();
    state_ = State::stopped;
}

} // namespace sentinel
