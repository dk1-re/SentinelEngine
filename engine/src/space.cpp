#include "sentinel/physics/space.hpp"

#include <algorithm>
#include <array>
#include <iterator>
#include <stdexcept>
#include <unordered_set>

namespace sentinel::physics {
namespace {
constexpr float epsilon = 0.00001f;
constexpr float skin = 0.0001f;

bool valid(Vec v) { return std::isfinite(v.x) && std::isfinite(v.z); }
bool valid(Box b) {
    return valid(b.lo) && valid(b.hi) && b.lo.x <= b.hi.x && b.lo.z <= b.hi.z;
}
void check_disk(Vec p, float radius) {
    if (!valid(p) || !std::isfinite(radius) || radius < 0) throw std::invalid_argument("invalid disk");
}
void order(std::vector<Id>& ids) {
    std::sort(ids.begin(), ids.end());
    ids.erase(std::unique(ids.begin(), ids.end()), ids.end());
}

// Select the deepest initial overlap, then the earliest time of impact.
// Stable IDs break ties independently of tree subdivision and insertion order.
void consider(std::optional<Hit>& best, Hit hit) {
    if (!best || hit.penetration > best->penetration ||
        (hit.penetration == best->penetration &&
         (hit.distance < best->distance || (hit.distance == best->distance && hit.id < best->id)))) {
        best = hit;
    }
}

void cast(const Collider& s, Vec p, float r, Vec dir, float range, std::optional<Hit>& best) {
    const Box b = s.bounds;
    const bool disk = s.radius > 0;
    const Vec nearest = disk ? b.center() : b.closest(p);
    const float radius = r + s.radius;
    const Vec offset = p - nearest;
    const float gap = length(offset);
    if (gap < radius || (!disk && gap == 0)) {
        Vec normal;
        float depth = radius - gap;
        if (gap > 0) normal = unit(offset);
        else if (disk) normal = {1, 0};
        else {
            const std::array<float, 4> distances{p.x - b.lo.x, b.hi.x - p.x, p.z - b.lo.z, b.hi.z - p.z};
            constexpr std::array<Vec, 4> normals{{{-1, 0}, {1, 0}, {0, -1}, {0, 1}}};
            const auto it = std::min_element(distances.begin(), distances.end());
            depth = r + *it;
            normal = normals[static_cast<std::size_t>(it - distances.begin())];
        }
        if (depth > 0 || dot(dir, normal) < 0 || range == 0) {
            consider(best, {s.id, p, normal, 0, depth});
        }
        return;
    }
    if (range == 0) return;

    // Analytic ray-vs-disk intersection. The boundary of an expanded box
    // consists of four straight segments plus four quarter circles.
    auto arc = [&](Vec c, int sx, int sz) {
        const Vec rel = p - c;
        const double toward = -(double(rel.x) * dir.x + double(rel.z) * dir.z);
        if (toward <= 0) return;
        const double cross = double(rel.x) * dir.z - double(rel.z) * dir.x;
        const double disc = double(radius) * radius - cross * cross;
        if (disc < 0) return;
        const float t = static_cast<float>(toward - std::sqrt(disc));
        if (t < -epsilon || t > range) return;
        const Vec center = p + dir * std::max(t, 0.0f);
        const auto n = center - c;
        if (n.x * sx < -epsilon || n.z * sz < -epsilon) return;
        consider(best, {s.id, center, unit(n), std::max(t, 0.0f), 0});
    };
    if (disk) {
        arc(nearest, 0, 0);
        return;
    }
    auto face = [&](float origin, float along, float side, float transverse,
                    float low, float high, float edge, Vec normal) {
        if (along == 0 || dot(dir, normal) >= 0) return;
        const float t = (edge - origin) / along;
        if (t < -epsilon || t > range) return;
        const float other = side + transverse * t;
        if (other < low - epsilon || other > high + epsilon) return;
        consider(best, {s.id, p + dir * std::max(t, 0.0f), normal, std::max(t, 0.0f), 0});
    };
    face(p.x, dir.x, p.z, dir.z, b.lo.z, b.hi.z, b.lo.x - r, {-1, 0});
    face(p.x, dir.x, p.z, dir.z, b.lo.z, b.hi.z, b.hi.x + r, {1, 0});
    face(p.z, dir.z, p.x, dir.x, b.lo.x, b.hi.x, b.lo.z - r, {0, -1});
    face(p.z, dir.z, p.x, dir.x, b.lo.x, b.hi.x, b.hi.z + r, {0, 1});
    if (r > 0) {
        arc(b.lo, -1, -1);
        arc(b.hi, 1, 1);
        arc({b.lo.x, b.hi.z}, -1, 1);
        arc({b.hi.x, b.lo.z}, 1, -1);
    }
}
} // namespace

bool Box::contains(Box b) const {
    return lo.x <= b.lo.x && lo.z <= b.lo.z && hi.x >= b.hi.x && hi.z >= b.hi.z;
}

bool Box::touches(Box b) const {
    return hi.x >= b.lo.x && lo.x <= b.hi.x && hi.z >= b.lo.z && lo.z <= b.hi.z;
}

Vec Box::closest(Vec p) const {
    return {std::clamp(p.x, lo.x, hi.x), std::clamp(p.z, lo.z, hi.z)};
}

Collider Collider::circle(Id id, Vec p, float r, Mask layer, bool sensor) {
    check_disk(p, r);
    if (!r) throw std::invalid_argument("circle needs a radius");
    return {id, Box::around(p, {r, r}), layer, sensor, r};
}

Space::Space(Box world, unsigned max_depth, unsigned capacity)
    : world_(world), depth_(max_depth), capacity_(capacity) {
    if (!valid(world) || world.lo.x >= world.hi.x || world.lo.z >= world.hi.z ||
        !capacity || max_depth > 16) throw std::invalid_argument("invalid quadtree");
    nodes_.push_back({world, {}, 0});
}

void Space::rebuild(std::span<const Collider> colliders) {
    Space next(world_, depth_, capacity_);
    std::unordered_set<Id> ids;
    for (const auto& s : colliders) {
        if (!s.id || !ids.insert(s.id).second || !valid(s.bounds) || !world_.contains(s.bounds) ||
            !std::isfinite(s.radius) || s.radius < 0 ||
            (s.radius && (std::abs(s.bounds.hi.x - s.bounds.lo.x - 2 * s.radius) > 0.0001f ||
                          std::abs(s.bounds.hi.z - s.bounds.lo.z - 2 * s.radius) > 0.0001f))) {
            throw std::invalid_argument("duplicate, malformed or out-of-bounds collider");
        }
        next.shapes_.push_back(s);
        next.insert(0, next.shapes_.size() - 1, 0);
    }
    *this = std::move(next);
}

void Space::insert(std::size_t index, std::size_t shape, unsigned depth) {
    const auto first = nodes_[index].children;
    if (first) {
        for (std::size_t i = first; i < first + 4; ++i) {
            if (nodes_[i].bounds.contains(shapes_[shape].bounds)) {
                insert(i, shape, depth + 1);
                return;
            }
        }
    }
    nodes_[index].items.push_back(shape);
    if (!first && depth < depth_ && nodes_[index].items.size() > capacity_) split(index, depth);
}

void Space::split(std::size_t index, unsigned depth) {
    const auto bounds = nodes_[index].bounds;
    const auto c = bounds.center();
    nodes_[index].children = nodes_.size();
    const auto old = std::move(nodes_[index].items);
    nodes_[index].items.clear();
    for (int i = 0; i < 4; ++i) {
        const Box child{{(i & 1) ? c.x : bounds.lo.x, (i & 2) ? c.z : bounds.lo.z},
                        {(i & 1) ? bounds.hi.x : c.x, (i & 2) ? bounds.hi.z : c.z}};
        nodes_.push_back({child, {}, 0});
    }
    for (auto item : old) insert(index, item, depth);
}

std::vector<Id> Space::query(Box region, Filter filter) const {
    if (!valid(region)) throw std::invalid_argument("invalid query bounds");
    std::vector<Id> ids;
    auto add = [&](const Collider& s) { ids.push_back(s.id); };
    visit(0, region, filter, add);
    order(ids);
    return ids;
}

std::vector<Id> Space::overlaps(Vec p, float r, Filter filter) const {
    check_disk(p, r);
    std::vector<Id> ids;
    auto test = [&](const Collider& s) {
        const auto nearest = s.radius > 0 ? s.bounds.center() : s.bounds.closest(p);
        const auto d = p - nearest;
        if (dot(d, d) <= (r + s.radius) * (r + s.radius)) ids.push_back(s.id);
    };
    visit(0, Box::around(p, {r, r}), filter, test);
    order(ids);
    return ids;
}

std::optional<Hit> Space::sweep(Vec p, float radius, Vec delta, Filter filter) const {
    check_disk(p, radius);
    const float range = length(delta);
    const auto end = p + delta;
    if (!valid(end) || !std::isfinite(range)) throw std::invalid_argument("invalid displacement");
    const auto dir = unit(delta);
    const Box region{{std::min(p.x, end.x) - radius, std::min(p.z, end.z) - radius},
                     {std::max(p.x, end.x) + radius, std::max(p.z, end.z) + radius}};
    std::optional<Hit> best;
    auto test = [&](const Collider& s) { cast(s, p, radius, dir, range, best); };
    visit(0, region, filter, test);
    return best;
}

std::optional<Hit> Space::ray(Vec origin, Vec direction, float distance, Filter filter) const {
    if (!valid(direction) || !std::isfinite(distance) || distance < 0 ||
        (distance > 0 && length(direction) == 0)) throw std::invalid_argument("invalid ray");
    return sweep(origin, 0, unit(direction) * distance, filter);
}

Motion Space::slide(Vec p, float radius, Vec delta, Filter filter, unsigned limit) const {
    if (!limit || radius <= 0) throw std::invalid_argument("invalid movement configuration");
    Motion result{p, {}, false};
    for (unsigned i = 0; i < limit; ++i) {
        auto hit = sweep(result.position, radius, delta, filter);
        if (!hit) {
            result.position = result.position + delta;
            return result;
        }
        result.contacts.push_back(*hit);
        result.position = hit->center + hit->normal * (hit->penetration + skin);
        delta = delta - unit(delta) * hit->distance;
        const float into = dot(delta, hit->normal);
        if (into < 0) delta = delta - hit->normal * into;
        if (length(delta) < epsilon && hit->penetration == 0) return result;
    }
    result.exhausted = true;
    return result;
}

std::vector<Box> Space::partitions() const {
    std::vector<Box> boxes;
    for (const auto& node : nodes_) boxes.push_back(node.bounds);
    return boxes;
}

SensorChanges TriggerTracker::update(std::vector<Id> now) {
    order(now);
    SensorChanges changes;
    const auto& old = previous_;
    std::set_difference(now.begin(), now.end(), old.begin(), old.end(), std::back_inserter(changes.entered));
    std::set_intersection(now.begin(), now.end(), old.begin(), old.end(), std::back_inserter(changes.stayed));
    std::set_difference(old.begin(), old.end(), now.begin(), now.end(), std::back_inserter(changes.exited));
    previous_ = std::move(now);
    return changes;
}

} // namespace sentinel::physics
