#pragma once
#include "battle.hpp"
#include "field.hpp"
#include "duo/raid.hpp"
#include "league/lab.hpp"
#include "sentinel/render/gl.hpp"

namespace front {
namespace gfx=sentinel::gfx;
std::shared_ptr<const gfx::Rig> build_rig(const model::Model&);
struct Options {
    float zoom=1.45f;
    Vec focus{};
    bool lod=true,cull=true;
};
struct Census {
    unsigned rejected{},visible{},palettes{};
    std::array<unsigned,3> levels{};
};
class Stage {
public:
    explicit Stage(model::Model model);
    void hangar(float clock,float aspect,Action inspect=Action::idle);
    void arena_view(const Battle& battle,float aspect,bool routes,float reserved=0);
    void coop(const duo::Map& map,const duo::State& state,float aspect,bool monitor);
    void duel(const league::Lab& lab,float aspect);
    void formation(const Field& field,float aspect,int height,const Options& options);
    void gpu(bool on) {gpu_=on;}
    bool gpu() const {return gpu_;}
    const auto& census() const {return census_;}
    Vec ground(gfx::vec2 screen,gfx::vec2 size) const;
    const gfx::Frame& frame() const {return out_;}
    std::size_t joints() const {return model_.bones.size();}
    std::size_t triangles() const {return model_.indices.size()/3;}
    const auto& links() const {return links_;}
private:
    void draw_arena(const Level& level,const Space& world,float aspect,bool routes,
                    const Battle* single,const duo::State* team);
    void start(float seconds,gfx::vec3 eye,float scale);
    void parts(const Agent& agent,float size,float time,bool hangar,unsigned level=0,int reuse=-1);
    model::Model model_;
    std::shared_ptr<const gfx::Rig> rig_;
    bool gpu_=true;
    std::array<int,128> offsets_{};
    std::vector<unsigned> detail_;
    Census census_{};
    std::vector<std::pair<gfx::vec3,gfx::vec3>> links_;
    gfx::Frame out_;
};
} // namespace front
