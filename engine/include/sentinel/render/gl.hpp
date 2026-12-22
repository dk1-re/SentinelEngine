#pragma once

#include "sentinel/assets/store.hpp"

#include <glm/glm.hpp>

#include <array>
#include <memory>
#include <span>
#include <string_view>

namespace sentinel::gfx {
using glm::vec2;
using glm::vec3;
using glm::vec4;
using glm::mat4;

enum class Shape : std::size_t { box, cylinder, sphere, count };
struct Instance {
    mat4 model;
    vec4 tint;       // linear RGB and emission
    vec4 surface;    // tiling, floor, roughness (0 legacy, -1 vertex), metallic
};
struct StreamVertex {
    vec3 position, normal;
    vec2 texcoord{};
    vec4 paint{1};
    vec2 brdf{};
};
struct BoundVertex {
    vec3 position,normal;
    float material;
    vec2 brdf;
    vec4 joints,weights;
};
struct BoundMesh {
    std::vector<BoundVertex> points;
    std::vector<std::uint32_t> indices;
};
struct Rig {
    std::array<BoundMesh,3> levels;
    unsigned joints{}, materials{};
};
struct SkinBatch {
    std::shared_ptr<const Rig> geometry;
    std::vector<vec4> palette;
    std::array<std::vector<Instance>,3> groups;
};
struct Light { vec4 position_radius; vec4 color; };
struct Cone {
    static constexpr int samples = 128;
    vec4 origin_axis; // XZ, cos(angle), sin(angle)
    vec4 limits;      // half angle, distance, alarm, unused
    std::array<float, samples> ranges;
};

struct Frame {
    mat4 camera{1};
    mat4 sun_camera{1};
    vec3 sun{};
    vec3 eye{};
    float seconds{};
    std::array<std::vector<Instance>, static_cast<std::size_t>(Shape::count)> groups;
    std::vector<Light> lights;
    std::vector<Cone> cones;
    std::vector<StreamVertex> vertices;
    SkinBatch skin;
    std::vector<std::uint32_t> indices;
    void clear();
    void submit(Shape shape, const Instance& instance);
    void illuminate(vec3 point, float radius, vec3 color);
    [[nodiscard]] vec2 project(vec3 point, vec2 screen) const;
};

struct UiVertex { vec2 p, uv; vec4 color; };
struct Overlay {
    vec2 size{1600, 1000};
    std::vector<UiVertex> vertices;
    void triangle(vec2 a, vec2 b, vec2 c, vec4 tint);
    void line(vec2 a, vec2 b, float thickness, vec4 tint);
    void quad(vec2 pos, vec2 extent, vec4 tint, vec2 uv0 = {}, vec2 uv1 = {});
};

struct Sources {
    std::string_view vertex, fragment, post;
    const assets::Image& paint;
};

// All GPU objects are move-inhibited and scoped to the owning current context.
// A fully constructed candidate can replace the previous pipeline atomically.
class Pipeline {
public:
    explicit Pipeline(const Sources& sources);
    ~Pipeline();
    Pipeline(const Pipeline&) = delete;
    Pipeline& operator=(const Pipeline&) = delete;
private:
    friend class Renderer;
    struct Data;
    std::unique_ptr<Data> data_;
};

struct DrawStats {
    unsigned calls{}, instances{}, indexed_triangles{};
    int width{}, height{}, msaa{};
    std::size_t dynamic_bytes{},static_bytes{};
    unsigned skinned{};
};
struct GpuTimes {
    std::uint64_t frame{};
    std::array<double,3> milliseconds{};
    double total() const {return milliseconds[0]+milliseconds[1]+milliseconds[2];}
};

enum class View { lit, normals, shadows, material };

class Renderer {
public:
    Renderer(int atlas_size, std::span<const std::uint8_t> atlas);
    ~Renderer();
    Renderer(const Renderer&) = delete;
    Renderer& operator=(const Renderer&) = delete;
    DrawStats draw(const Frame& scene, const Pipeline& program, const Overlay& overlay,
                   int width, int height, View view = View::lit, unsigned framebuffer = 0);
    [[nodiscard]] std::vector<std::uint8_t> read_rgba() const;
    [[nodiscard]] float nearest_shadow_depth() const;
    void profile(bool enabled);
    // Returns all completed frames, in submission order. Only an explicit
    // offline drain waits. A saturated live ring skips instrumentation.
    std::vector<GpuTimes> timings(bool drain=false);
    std::uint64_t submitted() const;
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace sentinel::gfx
