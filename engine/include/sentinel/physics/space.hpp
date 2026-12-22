#pragma once

#include <cmath>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace sentinel::physics {

// World coordinates are metres on the X/Z ground plane. All public ray
// distances are in metres, independent of the input direction's magnitude.
struct Vec {
    float x{}, z{};
    constexpr Vec operator+(Vec v) const { return {x + v.x, z + v.z}; }
    constexpr Vec operator-(Vec v) const { return {x - v.x, z - v.z}; }
    constexpr Vec operator*(float s) const { return {x * s, z * s}; }
    constexpr bool operator==(const Vec&) const = default;
};
constexpr float dot(Vec a, Vec b) { return a.x * b.x + a.z * b.z; }
inline float length(Vec v) { return std::hypot(v.x, v.z); }
inline Vec unit(Vec v) {
    const float len = length(v);
    return len > 0 ? Vec{v.x / len, v.z / len} : Vec{};
}

struct Box {
    Vec lo, hi;
    bool operator==(const Box&) const = default;
    static constexpr Box around(Vec center, Vec half) { return {center - half, center + half}; }
    constexpr Vec center() const { return (lo + hi) * 0.5f; }
    bool contains(Box b) const;
    bool touches(Box b) const;
    Vec closest(Vec p) const;
};

using Id = std::uint32_t;
using Mask = std::uint32_t;
constexpr Mask all = ~Mask{0};

struct Collider {
    Id id{};
    Box bounds{};
    Mask layer{1};
    bool sensor{};
    float radius{}; // zero for an axis-aligned box

    static Collider circle(Id id, Vec center, float radius, Mask layer = 1, bool sensor = false);
};

struct Filter {
    Mask layers{all};
    bool sensors{};
    Id ignore{};
};

struct Hit {
    Id id{};
    Vec center{}; // position of the moving centre at time of impact
    Vec normal{}; // outward, unit length
    float distance{};
    float penetration{};
};

struct Motion {
    Vec position;
    std::vector<Hit> contacts;
    bool exhausted{};
};

struct SensorChanges {
    std::vector<Id> entered, stayed, exited;
};

class TriggerTracker {
public:
    SensorChanges update(std::vector<Id> overlapping);
    void reset() { previous_.clear(); }
private:
    std::vector<Id> previous_;
};

// Immutable during a tick. Build a fresh index to batch level changes. Each
// collider lives in one node, with straddling boxes retained by their parent.
class Space {
public:
    explicit Space(Box world, unsigned max_depth = 6, unsigned capacity = 4);
    void rebuild(std::span<const Collider> colliders);

    [[nodiscard]] std::vector<Id> query(Box area, Filter filter = {}) const;
    [[nodiscard]] std::vector<Id> overlaps(Vec center, float radius, Filter filter = {}) const;
    [[nodiscard]] std::optional<Hit> ray(Vec origin, Vec direction, float distance, Filter filter = {}) const;
    [[nodiscard]] std::optional<Hit> sweep(Vec origin, float radius, Vec displacement, Filter filter = {}) const;
    [[nodiscard]] Motion slide(Vec origin, float radius, Vec displacement, Filter filter = {},
                               unsigned max_contacts = 6) const;
    [[nodiscard]] std::vector<Box> partitions() const;
    [[nodiscard]] std::span<const Collider> colliders() const { return shapes_; }

private:
    struct Node {
        Box bounds;
        std::vector<std::size_t> items;
        std::size_t children{}; // index of four consecutive child nodes, 0 for a leaf
    };
    void insert(std::size_t node, std::size_t shape, unsigned depth);
    void split(std::size_t node, unsigned depth);
    template<class Visitor>
    void visit(std::size_t index, Box region, Filter filter, Visitor& fn) const {
        const auto& node = nodes_[index];
        if (!node.bounds.touches(region)) return;
        for (auto i : node.items) {
            const auto& s = shapes_[i];
            if ((s.layer & filter.layers) && s.id != filter.ignore && (!s.sensor || filter.sensors)
                && s.bounds.touches(region)) fn(s);
        }
        if (node.children) {
            for (std::size_t i = 0; i < 4; ++i) visit(node.children + i, region, filter, fn);
        }
    }

    Box world_;
    unsigned depth_, capacity_;
    std::vector<Node> nodes_;
    std::vector<Collider> shapes_;
};

} // namespace sentinel::physics
