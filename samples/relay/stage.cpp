#include "stage.hpp"
#include "traffic.hpp"
#include <glm/gtc/matrix_transform.hpp>
#include <numbers>

namespace relay {
namespace {
using namespace sentinel::gfx;
using Color = std::uint32_t;
constexpr float pi = std::numbers::pi_v<float>;
constexpr Color navy=0x162234, dark=0x0b1423, trim=0x31475c, steel=0x728ba2,
    silver=0xc6d8e0, orange=0xea782c, gold=0xffb43a, cyan=0x33fbd2,
    red=0xff4437, blue=0x4ecbff, white=0xf3f6fa;

vec3 linear(Color color) {
    const vec3 c{float((color>>16)&255),float((color>>8)&255),float(color&255)};
    return (c/255.0f)*(c/255.0f);
}
vec3 xyz(Vec p, float h) { return {p.x,h,p.z}; }

struct Draw {
    Frame& out;
    mat4 parent{1};
    void shape(Shape id, vec3 p, vec3 size, Color color, float emission = 0, float yaw = 0,
               float texture = 0, bool floor = false, float roll = 0) {
        auto model = glm::translate(mat4(1),p);
        if (yaw != 0) model = glm::rotate(model,yaw,vec3{0,1,0});
        if (roll != 0) model = glm::rotate(model,roll,vec3{0,0,1});
        model = glm::scale(model,size);
        out.submit(id,{parent*model,vec4(linear(color),emission),vec4(texture,floor?1.0f:0.0f,0,0)});
    }
    void box(vec3 p, vec3 size, Color color, float light = 0, float yaw = 0) {
        shape(Shape::box,p,size,color,light,yaw);
    }
    void disk(vec3 center, float diameter, float height, Color tint, float light = 0) {
        shape(Shape::cylinder,center,{diameter,height,diameter},tint,light);
    }
    void ball(vec3 center, vec3 size, Color tint, float light = 0) {
        shape(Shape::sphere,center,size,tint,light);
    }
    void mark(Vec p, float w, float d, Color tint, float tilt = 0, float y = 0.015f, float glow = 0) {
        box(xyz(p,y),{w,0.012f,d},tint,glow,tilt);
    }
    void ring(Vec p, float y, float radius, Color tint, float glow, float turn, int segments = 28) {
        for (int i=0; i<segments; ++i) {
            const float angle = turn + (2*pi*float(i))/float(segments);
            box(xyz(p + direction(angle)*radius,y),
                {0.052f,0.035f,1.58f*pi*radius/float(segments)},tint,glow,-angle);
        }
    }
    void stripe(Vec p, int count, Color tint) {
        for (int i=0; i<count; ++i) {
            mark({p.x+float(i)*0.27f,p.z},0.13f,0.34f,tint,0.55f);
        }
    }

    void platform() {
        // Layered foundation, dark joint strips, alternating textured panels.
        box({0,-0.7f,0},{30.15f,1.1f,18.15f},navy);
        box({0,-0.25f,0},{30.3f,0.25f,18.3f},trim);
        box({0,-0.135f,0},{30,0.16f,18},dark);
        for (int i=0; i<15; ++i) {
            for (int j=0; j<9; ++j) {
                const float x = float(i*2-14), z = float(j*2-8);
                constexpr Color panels[]{0x405469,0x43586c,0x45596e,0x43596c};
                const Color tile = j == 4 ? 0x34475b : panels[(i*7+j*13+i*j)%4];
                shape(Shape::box,{x,-0.055f,z},{1.986f,0.11f,1.986f},tile,0,0,2,true);
                if ((i+2*j)%3 == 1) {
                    mark({x-0.77f,z-0.81f},0.22f,0.055f,navy);
                    mark({x+0.77f,z+0.81f},0.22f,0.055f,navy);
                }
            }
        }
        for (float sign : {-1.0f,1.0f}) {
            mark({0,sign*1.12f},29.6f,0.035f,steel);
            for (int i=-7; i<=7; ++i) {
                const float x = float(i*2);
                mark({x,sign*1.22f},0.42f,0.058f,0x90a9b8);
                const float z = sign*9.0f;
                box({x,0.09f,z},{1.96f,0.21f,0.27f},trim);
                box({x,-0.55f,z*1.012f},{1.92f,0.45f,0.15f},0x24384d);
                box({x+0.92f,-0.44f,z*1.015f},{0.11f,1.03f,0.18f},navy);
                if (i%3==0) {
                    box({x,0.205f,z},{1.05f,0.044f,0.09f},blue,2.0f);
                    box({x,-0.53f,z*1.021f},{0.94f,0.055f,0.07f},blue,1.4f);
                }
            }
            for (int i=-4; i<=4; ++i) {
                const float z = float(i*2);
                box({sign*15.0f,0.13f,z},{0.27f,0.27f,1.97f},trim);
                box({sign*15.0f,0.30f,z-0.86f},{0.29f,0.55f,0.24f},navy);
                box({sign*15.0f,0.60f,z-0.86f},{0.18f,0.055f,0.12f},blue,1.6f);
            }
            for (float x : {-13.25f,-6.0f,1.3f,9.0f,13.4f}) {
                const float z = sign*8.85f;
                box({x,0.3f,z},{0.62f,0.5f,0.42f},dark);
                box({x,0.59f,z},{0.4f,0.18f,0.24f},0xffc97b,2.2f);
            }
            for (float x : {-9.0f,-1.5f,6.0f}) {
                mark({x,sign*0.11f},0.34f,0.072f,0x72879a,sign*0.66f);
                mark({x+0.32f,sign*0.11f},0.34f,0.072f,0x72879a,sign*0.66f);
            }
        }
        for (int i=-3;i<=3;++i) {
            for (float z : {-8.42f,8.42f}) stripe({float(i*4)-0.6f,z},5,0x94a9b0);
        }
        // A suspended island over cooling lines and service conduits.
        box({0,-2.11f,0},{36.7f,0.37f,21.1f},0x0c1a2c);
        for (float z : {-9.32f,9.32f}) {
            box({0,-1.39f,z},{30.3f,0.25f,0.21f},trim);
            box({0,-1.26f,z},{30.3f,0.08f,0.075f},0x237998,0.4f);
        }
        for (int i=-3;i<=3;++i) {
            for (float z : {-10.0f,10.0f}) {
                const float x=float(i)*4.25f;
                box({x,-1.74f,z},{3.9f,0.25f,1.4f},0x142438);
                box({x,-1.50f,z},{3.8f,0.1f,0.09f},0x214367);
                box({x,-1.40f,z},{0.36f,0.06f,0.09f},0x39749a,0.55f);
            }
        }
        for (float x : {-16.25f,16.25f}) {
            for (int i=0;i<4;++i) {
                const float a=x+0.33f*float(i);
                box({a,-1.35f,0},{0.21f,0.2f,17.92f},0x1d3146);
                for (float z : {-7.0f,-1.8f,4.6f}) box({a,-1.22f,z},{0.285f,0.12f,0.4f},0x314156);
            }
        }
    }

    void equipment(Block obj,bool moving=false,float t=0) {
        const auto p=xyz(obj.base.center(),0);
        if (obj.turns) {
            parent=glm::translate(mat4(1),p)*glm::rotate(mat4(1),-float(obj.turns)*pi*0.5f,vec3(0,1,0))*
                   glm::translate(mat4(1),-p);
            if (obj.turns%2) {
                const auto size=obj.base.hi-obj.base.lo;
                obj.base=Box::around(obj.base.center(),Vec{size.z,size.x}*0.5f);
            }
        }
        if (moving) fans(obj,t);
        else block(obj);
        parent=mat4(1);
    }

    void block(const Block& obj) {
        const auto [x,z] = obj.base.center();
        const auto [w,d] = obj.base.hi - obj.base.lo;
        const float h = obj.height;
        const bool crate = obj.kind == Kind::crate;
        const bool tower = obj.kind == Kind::tower;
        const bool cargo = obj.kind == Kind::cargo;
        const Color panel = crate ? 0xc86a2e : (tower ? 0x284967 : (cargo ? 0x246781 : 0x38546c));
        box({x,0.08f,z},{w+0.16f,0.16f,d+0.16f},navy);
        shape(Shape::box,{x,h*0.5f,z},{w-0.05f,h,d-0.05f},panel,0,0,2);
        box({x,h,z},{w+0.03f,0.1f,d+0.03f},trim);
        box({x,h+0.06f,z},{w-0.12f,0.095f,d-0.12f},crate?orange:(cargo?0x40829a:0x577085));
        for (const float s : {-1.0f,1.0f}) {
            const float front = z+s*d*0.5f;
            box({x,h*0.78f,front},{w,0.075f,0.07f},navy);
            for (const float t : {-1.0f,1.0f}) {
                const float sx = x + t*(w*0.5f-0.085f);
                box({sx,0.5f*h,front-s*0.06f},{0.15f,h+0.25f,0.17f},crate?trim:navy);
                box({sx,h+0.145f,front-s*0.06f},{0.14f,0.07f,0.16f},steel);
            }
            if (obj.kind != Kind::divider) {
                const int ribs = std::max(2,int(w*2.3f));
                for (int i=1; i<ribs; ++i) {
                    const float xx = x+w*(float(i)/float(ribs)-0.5f);
                    box({xx,0.46f*h,front},{0.072f,h*0.57f,0.08f},cargo?0x5593a0:trim);
                }
                box({x-w*0.23f,h*0.81f,front+s*0.05f},{w*0.28f,0.065f,0.025f},crate?gold:blue,1.35f);
            }
        }
        if (crate) {
            box({x,h+0.13f,z},{w*0.82f,0.04f,d*0.82f},0x95491f);
            for (float s : {-1.0f,1.0f}) box({x,h+0.166f,z},{w,0.04f,0.1f},0xf79840,0,s*0.7854f);
            box({x+0.35f,h+0.19f,z+0.35f},{0.3f,0.03f,0.17f},silver);
        } else if (cargo) {
            for (int i=-5;i<=5;++i) {
                box({x+w*float(i)*0.078f,h+0.126f,z},{0.12f,0.085f,d*0.76f},0x25536c);
            }
            box({x-w*0.3f,h+0.195f,z+d*0.23f},{0.63f,0.04f,0.27f},silver);
        } else if (obj.kind == Kind::divider) {
            box({x,h+0.13f,z},{w*0.83f,0.08f,0.12f},gold,0.7f);
        } else {
            const float diameter=std::min(w,d)*0.69f;
            const int count = tower ? 1 : 2;
            for (int j=0;j<count;++j) {
                const float offset = tower ? -0.12f : float(j)*0.46f-0.23f;
                const Vec c{x+(w>d?w*offset:0),z+(d>=w?d*offset:0)};
                disk(xyz(c,h+0.15f),diameter,0.095f,navy);
                disk(xyz(c,h+0.21f),diameter*0.88f,0.085f,dark);
                disk(xyz(c,h+0.255f),diameter*0.73f,0.025f,0x24384b);
                disk(xyz(c,h+0.30f),diameter*0.24f,0.12f,steel);
                disk(xyz(c,h+0.37f),diameter*0.10f,0.035f,blue,1.0f);
            }
            if (tower) {
                for (int j=-2;j<=2;++j) box({x+w*0.16f*float(j),h+0.2f,z+d*0.33f},
                                            {w*0.105f,0.16f,d*0.16f},trim);
                box({x,h+0.21f,z+d*0.455f},{w*0.77f,0.13f,0.055f},blue,1.8f);
                const Vec mast{x-w*0.4f,z-d*0.4f};
                disk(xyz(mast,h+0.6f),0.085f,1,steel);
                ball(xyz(mast,h+1.15f),vec3(0.14f),red,3);
            }
        }
    }

    void fans(const Block& obj, float time) {
        const bool tower = obj.kind == Kind::tower;
        if (!tower && obj.kind != Kind::plant) return;
        const auto [x,z] = obj.base.center();
        const auto [w,d] = obj.base.hi - obj.base.lo;
        const float diameter = std::min(w,d)*0.69f;
        for (int j=0; j<(tower?1:2); ++j) {
            const float offset = tower ? -0.12f : float(j)*0.46f-0.23f;
            const Vec c{x+(w>d?w*offset:0),z+(d>=w?d*offset:0)};
            for (int k=0; k<9; ++k) {
                const float angle = float(k)*2*pi/9 + time*(j==0?1.3f:-1.6f);
                const auto at = c + direction(angle)*(diameter*0.24f);
                box(xyz(at,obj.height+0.285f),{diameter*0.29f,0.035f,diameter*0.093f},0x536b7e,0,-angle+0.31f);
            }
        }
    }
};
} // namespace

Stage::Stage(const Map& map) {
    Draw draw{fixed_};
    draw.platform();
    for (const auto& block : map.blocks) draw.equipment(block);
    draw.stripe({-10.2f,-2.0f},8,0xd69842);
    draw.stripe({-5.15f,1.97f},7,0xd69842);
    draw.stripe({6.55f,3.85f},9,0xd69842);
    draw.stripe({1.87f,-1.95f},10,0xd69842);
    for (float z : {-1.42f,1.42f}) {
        draw.mark({13.11f,z},2.8f,0.075f,gold);
        draw.box({11.25f,0.98f,z},{0.5f,1.95f,0.46f},navy);
        draw.box({11.25f,1.87f,z},{0.51f,0.12f,0.48f},steel);
    }
    for (float z : {-0.53f,0.53f}) draw.mark({13.25f,z},1.38f,0.19f,0xb8d7d8,z*1.52f);
    draw.ring(map.spawn,0.036f,0.96f,cyan,0.32f,0,24);
}

sentinel::gfx::Frame& Stage::compose(const Game& game, float aspect, bool inspector,float reserved) {
    frame_ = fixed_;
    auto& f = frame_;
    Draw draw{f};
    const float t = game.time();
    f.seconds = t;
    const float h = std::max(11.25f,17.6f/aspect);
    const float w = h*aspect;
    f.eye = {2.65f,37,27};
    f.camera = glm::ortho(-w,w,-h,h,1.0f,100.0f) *
        glm::lookAt(f.eye+vec3(0,0.28f,0),vec3(0,0.28f,0),vec3(0,1,0));
    if (inspector || reserved>0) {
        const float panel=reserved>0?reserved:inspector_width/std::max(1600.0f,1000.0f*aspect);
        const float zoom=std::min(0.765f,1.0f-panel);
        f.camera=glm::translate(mat4(1),{-panel,0.02f,0})*
                 glm::scale(mat4(1),{zoom,zoom,1})*f.camera;
    }
    f.sun = glm::normalize(vec3(-11,19,-9));
    f.sun_camera = glm::ortho(-19.0f,19.0f,-18.5f,18.5f,1.0f,85.0f) *
        glm::lookAt(f.sun*38.0f,vec3(0),vec3(0,1,0));
    const auto& map = game.map();
    for (const auto& block : map.blocks) draw.equipment(block,true,t);

    for (std::size_t i=0; i<map.relays.size(); ++i) {
        const auto at = map.relays[i];
        const bool live = game.progress().powered[i];
        const Color color = live ? cyan : gold;
        const float wave = 0.5f+0.5f*std::sin(3*t+float(i));
        draw.ring(at,0.037f,1.33f,color,1.1f,t*0.35f,32);
        draw.disk(xyz(at,0.055f),1.71f,0.1f,trim);
        draw.disk(xyz(at,0.135f),1.41f,0.105f,navy);
        draw.disk(xyz(at,0.20f),1.05f,0.09f,color,1.1f+wave);
        draw.disk(xyz(at,0.41f),0.98f,0.34f,dark);
        draw.disk(xyz(at,0.65f),0.80f,0.18f,steel);
        draw.disk(xyz(at,1.00f),0.6f,0.64f,color,1.6f+wave);
        for (float s : {-1.0f,1.0f}) {
            draw.box(xyz(at,0.88f)+vec3(0.36f*s,0,0),{0.19f,1.09f,0.34f},trim);
            draw.box(xyz(at,1.46f)+vec3(0.36f*s,0,0),{0.19f,0.09f,0.34f},color,1.6f);
        }
        draw.disk(xyz(at,1.37f),0.78f,0.13f,navy);
        draw.disk(xyz(at,1.46f),0.51f,0.07f,color,1.9f);
        f.illuminate(xyz(at,1.45f),4.2f,linear(color)*(5+wave*2));
    }

    const bool open = game.progress().open();
    const auto tint = open ? cyan : red;
    if (!open) {
        draw.box(xyz(gate.center(),0.65f),{0.38f,1.3f,2.8f},trim);
        for (int i=0;i<3;++i) {
            draw.box(xyz(gate.center(),0.3f+float(i)*0.42f),{0.415f,0.09f,2.8f},red,1.2f);
        }
        draw.box(xyz(gate.center(),1.36f),{0.42f,0.14f,2.78f},red,1.55f);
    }
    for (float z : {-1.42f,1.42f}) draw.box({11.25f,2.04f,z},{0.38f,0.15f,0.36f},tint,2.1f);
    draw.ring(exit_pad,0.05f,1.22f,tint,0.9f,t*0.25f);
    f.illuminate(xyz(exit_pad,1),3.1f,linear(tint)*4.2f);

    // The silhouette is built from local-space pieces attached to a yawing frame.
    const auto& pilot = game.pilot();
    const auto body = pilot.at;
    const auto heading = std::atan2(pilot.facing.z,pilot.facing.x);
    const auto local = [&](float forward,float y,float side) {
        return xyz(body+pilot.facing*forward+Vec{-pilot.facing.z,pilot.facing.x}*side,y);
    };
    for (float s : {-1.0f,1.0f}) {
        const float stride = std::sin(pilot.stride)*s;
        draw.box(local(stride*0.14f,0.16f+std::max(0.0f,stride*0.10f),s*0.14f),
                 {0.34f,0.29f,0.205f},navy,0,-heading);
        draw.ball(local(-stride*0.08f,0.66f,s*0.315f),{0.25f,0.37f,0.25f},silver);
    }
    draw.box(local(0,0.56f,0),{0.45f,0.57f,0.52f},white,0,-heading);
    draw.box(local(-0.26f,0.5f,0),{0.23f,0.45f,0.44f},trim,0,-heading);
    draw.box(local(-0.39f,0.56f,0),{0.08f,0.09f,0.30f},cyan,2,-heading);
    draw.ball(local(0.04f,1.0f,0),{0.82f,0.74f,0.82f},white);
    draw.box(local(0.31f,1.06f,0),{0.31f,0.37f,0.66f},dark,0,-heading);
    draw.box(local(0.43f,1.225f,0),{0.12f,0.065f,0.48f},cyan,2.7f,-heading);
    draw.box(local(-0.02f,1.366f,0),{0.29f,0.046f,0.13f},trim,0,-heading);
    for (float s : {-1.0f,1.0f}) {
        draw.ball(local(-0.04f,1.05f,0.39f*s),{0.25f,0.32f,0.14f},trim);
        draw.ball(local(-0.04f,1.07f,0.45f*s),{0.12f,0.13f,0.085f},cyan,2.0f);
    }
    draw.ring(body,0.065f,0.63f,cyan,2,t,20);
    if (game.pulse()) {
        const auto& pulse=*game.pulse();
        draw.ring(pulse.at,0.07f,0.4f+pulse.age*3.2f,gold,1.5f,t,36);
        draw.ring(pulse.at,0.08f,0.36f+pulse.age*1.9f,gold,1.0f,t,36);
        draw.disk(xyz(pulse.at,0.16f),0.32f,0.19f,gold,2.1f);
    }
    f.illuminate(xyz(body,1.05f),3.2f,{0.18f,5.2f,4.5f});
    if (pilot.burst > 0) {
        for (int i=1;i<=5;++i) draw.disk(local(-float(i)*0.31f,0.13f,0),0.55f-0.08f*float(i),0.05f,cyan,1.6f);
    }

    const auto& bot=game.partner();
    if (bot.active) {
        constexpr Color jade=0x54ffd0;
        Vec from=bot.at;
        if (bot.phase==Phase::travel) {
            for (auto i=bot.next;i<bot.route.points.size();++i) {
                auto to=bot.route.points[i];
                const auto delta=to-from;
                for (float d=0.12f;d<length(delta);d+=0.38f)
                    draw.disk(xyz(from+unit(delta)*d,0.085f),0.09f,0.028f,jade,1.8f);
                from=to;
            }
        }
        const float height=1.66f+0.08f*std::sin(4.6f*t);
        const auto center=xyz(bot.at,height);
        draw.ball(center,{0.88f,0.56f,0.66f},white);
        draw.ball(center+vec3(0,0,0.20f),{0.75f,0.43f,0.42f},navy);
        draw.box(center+vec3(0,0,0.40f),{0.42f,0.10f,0.06f},jade,2.0f);
        for (float side:{-1.0f,1.0f}) {
            auto rotor=center+vec3(side*0.53f,0.07f,0);
            draw.disk(rotor,0.48f,0.14f,navy);
            draw.disk(rotor+vec3(0,0.075f,0),0.40f,0.04f,jade,1.6f);
            draw.box(rotor+vec3(0,0.11f,0),{0.60f,0.04f,0.085f},steel,0,side*t*23);
        }
        draw.ring(bot.at,0.075f,0.55f,jade,1.6f,-2*t,16);
        if (bot.phase==Phase::work) {
            draw.disk(xyz(bot.at,height/2),0.06f,height,jade,1.9f);
            draw.ring(bot.at,height*float(bot.elapsed)/float(bot.duration()),0.36f,jade,1.8f,5*t);
        }
    }
    game.entities().each<Drone>([&](sentinel::Entity, const Drone& drone) {
        const auto facing = direction(drone.angle);
        const float y = 1.19f+0.085f*std::sin(4*t+drone.at.x);
        const auto origin = xyz(drone.at,y);
        draw.ball(origin,{0.85f,0.61f,0.85f},navy);
        draw.disk(origin+vec3(0,0.23f,0),0.61f,0.22f,orange);
        draw.disk(origin+vec3(0,0.345f,0),0.31f,0.09f,red,2.5f);
        draw.box(origin+xyz(facing*0.38f,0),{0.17f,0.19f,0.55f},red,2.6f,-drone.angle);
        for (float s : {-1.0f,1.0f}) {
            const auto position = origin+xyz(Vec{-facing.z,facing.x}*(s*0.54f),0);
            draw.disk(position,0.53f,0.16f,dark);
            draw.disk(position+vec3(0,0.1f,0),0.41f,0.055f,steel);
            draw.box(position+vec3(0,0.15f,0),{0.38f,0.045f,0.08f},trim,0,s*17*t);
            draw.disk(position-vec3(0,0.12f,0),0.24f,0.085f,red,1.4f);
        }
        f.illuminate(origin,2.55f,{4.8f,0.16f,0.1f});
        Cone cone{};
        cone.origin_axis = {drone.at.x,drone.at.z,facing.x,facing.z};
        const auto& sensor=drone.flight.tuning.sensor;
        cone.limits = {sensor.half_angle,sensor.range,drone.sees?1.0f:0.0f,0};
        for (int i=0;i<Cone::samples;++i) {
            const auto u = float(i)/float(Cone::samples-1);
            const auto v = direction(drone.angle+(2*u-1)*sensor.half_angle);
            const auto hit = game.space().ray(drone.at,v,sensor.range);
            cone.ranges[i] = hit ? hit->distance : sensor.range;
        }
        f.cones.push_back(cone);
    });
    for (float x : {-10.0f,-1.0f,9.0f}) {
        f.illuminate({x,1.25f,8.9f},3.9f,{0.23f,2.1f,3.6f});
        f.illuminate({x,1.25f,-8.9f},3.9f,{0.35f,2.3f,3.5f});
    }
    return f;
}
sentinel::gfx::Frame& Stage::transport(const Map& map,const Traffic& run,float aspect,
        float zoom,vec2 shift,std::size_t& visible) {
    frame_=fixed_;
    auto& f=frame_;
    Draw draw{f};
    const float t=float(run.crowd().tick())/60;
    f.seconds=t;
    const float h=std::max(9.65f,16.25f/aspect)/zoom;
    const float w=h*aspect;
    f.eye={2.0f,44,21};
    f.camera=glm::translate(mat4(1),{shift.x,shift.y,0})*
        glm::ortho(-w,w,-h,h,1.f,100.f)*glm::lookAt(f.eye,vec3(0),vec3(0,1,0));
    f.sun=glm::normalize(vec3(-11,19,-9));
    f.sun_camera=glm::ortho(-19.f,19.f,-18.5f,18.5f,1.f,85.f)*
        glm::lookAt(f.sun*38.f,vec3(0),vec3(0,1,0));
    for (const auto& b:map.blocks) draw.equipment(b,true,t);
    for (auto post:map.relays) {
        draw.disk(xyz(post,0.32f),0.96f,0.64f,navy);
        draw.disk(xyz(post,0.63f),0.80f,0.12f,steel);
        draw.disk(xyz(post,0.77f),0.41f,0.26f,silver,0.25f);
    }
    constexpr std::array<Color,4> colors{0x31edca,0xffba43,0x62b1ff,0xc58aff};
    for (unsigned i=0;i<colors.size();++i) {
        Vec p=run.pad(i);
        draw.disk(xyz(p,0.02f),1.86f,0.035f,navy);
        draw.ring(p,0.07f,0.94f,colors[i],1.45f,t*0.55f,32);
        draw.ring(p,0.08f,0.72f,colors[i],1.35f,-t*0.6f,20);
        draw.mark(p,0.87f,0.11f,colors[i],0,0.05f,1.2f);
        draw.mark(p,0.11f,0.87f,colors[i],0,0.05f,1.2f);
        f.illuminate(xyz(p,0.9f),3.3f,linear(colors[i])*4.2f);
    }
    if (run.zone()) {
        draw.ring(*run.zone(),0.10f,Traffic::zone_radius,red,1.5f,0.36f*t,52);
        f.illuminate(xyz(*run.zone(),0.7f),2.8f,{3.7f,0.15f,0.09f});
    }
    visible=0;
    // Cull on the CPU before building matrices. The camera is orthographic.
    // The guard band bounds the projected radius at every zoom level.
    for (const auto& a:run.crowd().agents()) {
        const vec3 center=xyz(a.at,0.19f);
        const auto clip=f.camera*vec4(center,1);
        if (std::abs(clip.x)>1+0.25f/w || std::abs(clip.y)>1+0.25f/h) continue;
        ++visible;
        const auto color=colors.at(a.group);
        const auto yaw=-std::atan2(a.velocity.z,a.velocity.x);
        draw.box(center,{0.245f,0.13f,0.175f},navy,0,yaw);
        draw.box(center+vec3(0,0.075f,0),{0.186f,0.06f,0.155f},color,1.08f,yaw);
        if (zoom>=1.55f) {
            const auto nose=xyz(unit(a.velocity)*0.102f,0.082f);
            draw.box(center+nose,{0.04f,0.06f,0.132f},white,0.9f,yaw);
            draw.box(center-nose,{0.06f,0.045f,0.21f},steel,0,yaw);
        }
    }
    return f;
}
} // namespace relay
