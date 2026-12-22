#pragma once
#include <glm/glm.hpp>
#include <array>
#include <cmath>
#include <stdexcept>

namespace sentinel::gfx {
// Clip planes for OpenGL's -w <= x,y,z <= w convention.
class Frustum {
public:
    explicit Frustum(const glm::mat4& vp) {
        const auto row=glm::transpose(vp);
        for (int i=0;i<6;++i) {
            const auto eq=row[3]+row[i/2]*(i%2?-1.f:1.f);
            const float size=glm::length(glm::vec3(eq));
            if (!std::isfinite(size) || !(size>0) || !std::isfinite(eq.w))
                throw std::invalid_argument("invalid frustum");
            planes_[i]=eq/size;
        }
    }
    bool intersects(glm::vec3 center,float radius) const {
        if (!std::isfinite(radius) || radius<0) throw std::invalid_argument("invalid sphere radius");
        for (const auto& plane:planes_)
            if (glm::dot(plane,glm::vec4(center,1)) < -radius) return false;
        return true;
    }
private:
    std::array<glm::vec4,6> planes_;
};
// Diameter in viewport pixels. Separate entry/exit thresholds prevent a
// stationary object oscillating between meshes during slow camera motion.
inline unsigned detail_for(float diameter,unsigned previous=3) {
    if (diameter>=(previous==0?65.f:76.f)) return 0;
    if (diameter>=(previous==2?30.f:25.f)) return 1;
    return 2;
}
} // namespace sentinel::gfx
