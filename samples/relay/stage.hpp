#pragma once
#include "game.hpp"
#include "sentinel/render/gl.hpp"

namespace relay {
class Traffic;
inline constexpr float inspector_width=400.0f;
// Static geometry is built once per successfully published map.
class Stage {
public:
    explicit Stage(const Map& map);
    sentinel::gfx::Frame& compose(const Game& game, float aspect, bool inspector,float reserved=0);
    sentinel::gfx::Frame& transport(const Map& map,const Traffic& run,float aspect,
        float zoom,sentinel::gfx::vec2 shift,std::size_t& visible);
private:
    sentinel::gfx::Frame fixed_, frame_;
};
} // namespace relay
