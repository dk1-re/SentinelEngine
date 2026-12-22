#pragma once

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>
#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace sentinel::model {
constexpr std::size_t max_joints=64;
struct Material {
    std::string name;
    glm::vec3 color{};
    float roughness{},metallic{},emission{};
};
struct Joint {
    std::string name;
    int parent=-1;
    glm::vec3 offset{};
    glm::mat4 inverse{1};
};
struct Point {
    glm::vec3 position{},normal{};
    std::array<std::uint16_t,4> joints{};
    std::array<float,4> weights{};
    std::size_t material{};
};
struct Track {
    std::size_t bone{};
    std::vector<float> seconds;
    std::vector<glm::quat> values;
    glm::quat sample(float t) const;
};
struct Clip { std::string name; float length{}; std::vector<Track> tracks; };
using Pose=std::array<glm::quat,max_joints>;
using Palette=std::array<glm::mat4,max_joints>;
struct Skin { glm::vec3 position,normal; };
struct Model {
    std::vector<Joint> bones;
    std::vector<Material> materials;
    std::vector<Point> points;
    std::vector<std::uint32_t> indices;
    std::vector<Clip> clips;
    std::size_t clip(std::string_view name) const;
    Pose sample(std::size_t clip_id,float seconds,bool loop=true) const;
    Palette palette(const Pose& local) const;
    static Skin skin(const Point& point,const Palette& matrices);
};
// One embedded GLB, one ordered skin, linear quaternion tracks. Reject
// unsupported encodings rather than silently drawing an unbound character.
Model load_glb(std::string_view bytes);
Pose blend(const Pose& from,const Pose& to,float alpha,std::size_t joints);
} // namespace sentinel::model
