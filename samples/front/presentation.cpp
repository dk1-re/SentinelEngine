#include "presentation.hpp"
#include "sentinel/render/visibility.hpp"
#include <glm/gtc/matrix_transform.hpp>
#include <algorithm>
#include <numbers>

namespace front {
namespace {
using namespace gfx;
using Color=unsigned;
constexpr Color ink=0x101d2c,steel=0x4c6378,light=0x91afc0,
    trim=0x293e54,white=0xdcf4f4,cyan=0x27fee0,orange=0xff9147,red=0xff4332,blue=0x52c1ff;
constexpr float pi=std::numbers::pi_v<float>;
vec3 linear(Color hex) {
    vec3 rgb=vec3(float(hex>>16),float((hex>>8)&255),float(hex&255))/255.f;
    return rgb*rgb;
}
vec3 point(Vec p,float y) {return {p.x,y,p.z};}
Vec radial(float a){return {std::cos(a),std::sin(a)};}
struct Artist {
    Frame& f;
    void shape(Shape kind,vec3 p,vec3 size,Color color,float yaw,float emit,float rough,float metal) {
        auto matrix=glm::translate(mat4(1),p);
        if (yaw!=0) matrix=glm::rotate(matrix,yaw,vec3(0,1,0));
        f.submit(kind,{glm::scale(matrix,size),vec4(linear(color),emit),{0,0,rough,metal}});
    }
    void box(vec3 p,vec3 size,Color color,float turn=0,float emit=0,float rough=.52f,float metal=.35f) {
        shape(Shape::box,p,size,color,turn,emit,rough,metal);
    }
    void disk(Vec p,float y,float diameter,float height,Color color,float glow=0,float rough=.37f,float metallic=.56f) {
        shape(Shape::cylinder,point(p,y),{diameter,height,diameter},color,0,glow,rough,metallic);
    }
    void ring(Vec p,float y,float radius,Color c,int n,float width=.055f,float offset=0,
              float fill=.82f,float glow=.8f) {
        for (int i=0;i<n;++i) {
            auto a=offset+2*pi*float(i)/float(n);
            box(point(p+radial(a)*radius,y),{width,.021f,2*fill*pi*radius/float(n)},c,-a,glow);
        }
    }
    void line(Vec from,Vec to,float y,float width,Color c,float glow=1) {
        const auto d=to-from;
        if (length(d)<.001f) return;
        box(point((from+to)*.5f,y),{length(d),.024f,width},c,-std::atan2(d.z,d.x),glow);
    }
    void obstacle(Box b,Color accent) {
        const auto ctr=b.center(),size=b.hi-b.lo;
        auto yaw=size.x>size.z?0.f:pi*.5f;
        auto w=std::max(size.x,size.z),d=std::min(size.x,size.z);
        auto u=Vec{std::cos(yaw),-std::sin(yaw)},v=Vec{-u.z,u.x};
        box(point(ctr,.55f),{w,1.10f,d},ink,yaw,0,.28f,.61f);
        box(point(ctr,1.04f),{w+.08f,.21f,d+.12f},steel,yaw,0,.38f,.6f);
        box(point(ctr,1.18f),{w-.12f,.09f,d-.12f},trim,yaw);
        for (int i=-4;i<=4;++i) {
            box(point(ctr+u*(w*float(i)*.075f),1.25f),{w*.039f,.049f,d*.59f},ink,yaw);
        }
        for (float s:{-1.f,1.f}) {
            auto pad=ctr+u*s*(w*.5f-.18f);
            box(point(pad,1.20f),{.22f,.16f,d+.04f},accent,yaw);
            for(float t:{-1.f,1.f}) {
                auto edge=pad+v*t*(d*.5f+.024f);
                box(point(edge,.58f),{.19f,1.12f,.12f},steel,yaw);
                box(point(edge,.76f),{.21f,.10f,.147f},accent,yaw,1.9f);
            }
        }
    }
};
}
Stage::Stage(model::Model mesh):model_(std::move(mesh)),rig_(build_rig(model_)) {
    for (auto name:action_names) (void)model_.clip(name);
    if (model_.bones.size()<3 || model_.bones[1].name!="Turret" || model_.bones[2].name!="Cannon")
        throw std::invalid_argument("missing weapon joints");
}
void Stage::start(float seconds,gfx::vec3 eye,float scale) {
    out_.clear();
    offsets_.fill(-1);
    census_={};
    links_.clear();
    out_.seconds=seconds;
    out_.eye=eye;
    out_.sun=glm::normalize(vec3(-.48f,1,.26f));
    out_.sun_camera=glm::ortho(-scale,scale,-scale,scale,1.f,92.f)*
        glm::lookAt(out_.sun*39.f,vec3(0),vec3(0,1,0));
}
void Stage::parts(const Agent& a,float size,float time,bool showcase,unsigned level,int reuse) {
    const float yaw=-std::atan2(a.facing.z,a.facing.x);
    auto transform=glm::translate(mat4(1),point(a.pos,.02f));
    transform=glm::scale(glm::rotate(transform,yaw,vec3(0,1,0)),vec3(size));
    ++census_.visible;
    ++census_.levels[level];
    auto submit=[&](int offset){
        out_.skin.groups[level].push_back({transform,vec4(1),{float(offset),float(offset+4*rig_->joints),-2,0}});
    };
    if (gpu_ && reuse>=0 && offsets_[reuse]>=0) {submit(offsets_[reuse]);return;}
    auto pose=showcase?model_.sample(model_.clip(action_names[std::size_t(a.anim.current)]),time):a.anim.pose(model_);
    if (!showcase && a.muzzle && a.alive()) {
        // Locomotion continues under an independent upper-body recoil track.
        if (length(a.velocity)>.05f && !a.dash)
            pose=model_.sample(model_.clip("walk"),time);
        const auto recoil=model_.sample(model_.clip("fire"),float(9-a.muzzle)*step_time,false);
        pose[1]=recoil[1];
        pose[2]=recoil[2];
    }
    const auto palette=model_.palette(pose);
    const auto normal=glm::mat3(transform)*(1.f/size);
    if (showcase) {
        std::array<vec3,model::max_joints> joints{};
        for (std::size_t i=0;i<model_.bones.size();++i) {
            const auto& bone=model_.bones[i];
            joints[i]=vec3(transform*palette[i]*glm::inverse(bone.inverse)*vec4(0,0,0,1));
            if (bone.parent>=0) links_.push_back({joints[bone.parent],joints[i]});
        }
    }
    std::array<vec4,64> colors{};
    const bool boss=a.role==Role::warden,hero=a.role==Role::pilot;
    for (std::size_t k=0;k<model_.materials.size();++k) {
        auto& mat=model_.materials[k];
        vec3 rgb=mat.color;
        if (hero && a.id==1 && !showcase) {
            if (mat.name=="Hull") rgb=linear(0x808ddd);
            if (mat.name=="Optics" || mat.name=="Team") rgb=linear(0xbc92ff);
        }
        if (!hero) {
            if (mat.name=="Hull") rgb=linear(boss?0xe67023:a.role==Role::flanker?0xa35787:0x984443);
            if (mat.name=="Optics" || mat.name=="Team") rgb=linear(boss?0xffca43:red);
            if (mat.name=="Warning") rgb=linear(white);
        }
        colors[k]=vec4(rgb,a.flash?1.6f:mat.emission);
        if (a.stun) colors[k]=glm::mix(colors[k],vec4(linear(blue),.75f),.6f);
        if (!a.alive()) colors[k]=vec4(rgb*.28f,0);
    }
    if (gpu_) {
        auto& rows=out_.skin.palette;
        const auto offset=int(rows.size());
        out_.skin.geometry=rig_;
        for (unsigned i=0;i<rig_->joints;++i) for (int c=0;c<4;++c) rows.push_back(palette[i][c]);
        rows.insert(rows.end(),colors.begin(),colors.begin()+rig_->materials);
        if (reuse>=0) offsets_[reuse]=offset;
        ++census_.palettes;
        submit(offset);
        return;
    }
    auto first=std::uint32_t(out_.vertices.size());
    for (auto& v:model_.points) {
        const auto skin=model_.skin(v,palette);
        auto& mat=model_.materials[v.material];
        out_.vertices.push_back({vec3(transform*vec4(skin.position,1)),normal*skin.normal,{},
                                 colors[v.material],{mat.roughness,mat.metallic}});
    }
    for (auto index:model_.indices) out_.indices.push_back(first+index);
}
Vec Stage::ground(vec2 px,vec2 size) const {
    auto inverse=glm::inverse(out_.camera);
    auto local=px/size;
    auto a=inverse*vec4(local.x*2-1,1-local.y*2,-1,1);
    auto b=inverse*vec4(local.x*2-1,1-local.y*2,1,1);
    a/=a.w; b/=b.w;
    auto hit=a+(b-a)*((.6f-a.y)/(b.y-a.y));
    return {hit.x,hit.z};
}

void Stage::hangar(float clock,float aspect,Action inspect) {
    const vec3 eye{2.86f,2.38f,3.44f};
    start(clock,eye,4.5f);
    const float angle=clock*.115f;
    auto lens=glm::perspective(.71f*std::max(1.f,1.56f/aspect),aspect,.1f,55.f);
    lens[2][0]=-.36f;
    out_.camera=lens*glm::lookAt(eye,vec3(0,.68f,0),vec3(0,1,0));
    Artist art{out_};
    art.disk({},-.37f,15,.11f,ink);
    art.disk({},-.225f,4.7f,.31f,trim);
    art.disk({},-.092f,4.33f,.12f,ink);
    art.disk({},-.048f,3.84f,.09f,steel,0,.31f,.83f);
    art.disk({},-.025f,3.54f,.045f,trim,0,.4f,.32f);
    art.ring({},.001f,1.69f,cyan,66,.018f,-angle,.9f,3);
    art.ring({},.002f,1.52f,steel,132,.065f,0,.34f,.1f);
    art.ring({},-.033f,2.05f,orange,48,.044f,angle,.73f,1.9f);
    for (int i=0;i<32;++i) {
        float a=float(i)*pi/16;
        auto p=radial(a);
        art.box(point(p*2.57f,-.23f),{.72f,.18f,.42f},i%4?ink:steel,-a);
        art.box(point(p*3.85f,.28f),{.8f,1.14f,.54f},ink,-a);
        art.box(point(p*3.35f,.76f),{.1f,.083f,.42f},i%3?cyan:orange,-a,2.1f);
        if (i%4==0) {
            art.box(point(p*4.2f,1.8f),{.33f,4.1f,.37f},trim,-a);
            art.box(point(p*3.98f,1.8f),{.11f,3.63f,.1f},blue,-a,2.1f);
        }
    }
    Agent machine;
    machine.hp=150;
    machine.anim.current=inspect;
    machine.facing=radial(-.12f+.32f*std::sin(angle*1.6f));
    parts(machine,1.055f,clock,true);
    out_.illuminate({1.9f,2.4f,2.4f},6,{22,29,38});
    out_.illuminate({-1.6f,1.4f,-.85f},4,{3,35,49});
    out_.illuminate({1.2f,1.7f,-1.75f},4,{41,14,2});
    out_.illuminate({-.7f,.6f,1.4f},2,{1,6,7});
}

void Stage::duel(const league::Lab& lab,float aspect) {
    using league::Move;
    const auto& f=lab.frame();
    const auto& s=f.state;
    const auto& before=lab.log[lab.cursor?lab.cursor-1:0].state;
    const auto& terrain=league::board(s.rules.map);
    const float t=lab.progress,time=(float(lab.cursor)+t)*.64f;
    const vec3 eye{0,34,24};
    start(time,eye,20);
    const float taken=std::min(.267f,.427f/aspect);
    const float h=std::max(11.45f,13.95f/(aspect*(1-taken)));
    const float half=h*aspect,shift=half*taken;
    out_.camera=glm::ortho(-half+shift,half+shift,-h,h,1.f,100.f)*
                glm::lookAt(eye,vec3(0,.1f,.46f),vec3(0,1,0));
    Artist art{out_};
    auto point_on_board=[](int id) {
        return Vec{float(league::x(id)-6)*2,float(league::y(id)-4)*2};
    };
    constexpr Color violet=0xba90ff,gold=0xffbd4e;
    auto team=[](int side) {return side?0xba90ffu:cyan;};
    art.box({0,-.98f,0},{65,.28f,45},0x07121e);
    art.box({0,-.45f,0},{27.1f,.54f,19.1f},ink);
    art.box({0,-.245f,0},{26.5f,.23f,18.5f},steel);
    for (int i=0;i<league::cells;++i) {
        const auto p=point_on_board(i);
        const int dist=league::range2(i,s.beacon);
        const bool border=std::abs(p.x)>11;
        const Color tile=dist<=1?0x725038:border?(p.x<0?0x205058:0x493c64):
                         ((i%2)?0x35495d:0x304357);
        art.box(point(p,-.085f),{1.965f,.166f,1.965f},tile,0,0,.65f,.28f);
        for (float side:{-1.f,1.f}) {
            art.box(point(p+Vec{.84f*side,.84f},.003f),{.06f,.01f,.07f},steel);
            if (border) art.box(point(p+Vec{p.x<0?-.82f:.82f,side*.37f},.008f),
                {.056f,.014f,.49f},p.x<0?cyan:violet,0,1.75f);
        }
        if (terrain.wall[i]) art.obstacle(Box::around(p,{.945f,.945f}),0x88bacb);
        if (dist<=1) {
            for (int j=0;j<4;++j) {
                auto dir=radial(pi*.5f*float(j));
                auto tangent=Vec{-dir.z,dir.x};
                auto edge=p+dir*.91f;
                art.line(edge-tangent*.76f,edge+tangent*.76f,.019f,.042f,gold,1.4f);
            }
        }
    }
    for (int j=-6;j<=6;++j) for (float sign:{-1.f,1.f}) {
        const auto p=Vec{float(j)*2,sign*9.22f};
        art.box(point(p,.08f),{1.91f,.43f,.44f},trim);
        art.box(point(p,.309f),{1.49f,.042f,.12f},j==0?gold:j<0?cyan:violet,0,1.68f);
    }
    const auto center=point_on_board(s.beacon);
    art.disk(center,.06f,1.7f,.11f,ink);
    art.disk(center,.14f,1.11f,.12f,gold,1.5f);
    art.ring(center,.19f,.79f,white,20,.065f,-time,.65f,1.6f);
    art.ring(center,.09f,2.56f,gold,52,.041f,time*.35f,.67f,1.5f);
    out_.illuminate(point(center,2),5.5f,{18.f,8.f,.32f});
    for (int i=0;i<2;++i) {
        const auto color=team(i);
        for (std::size_t j=1;j<=lab.cursor;++j) {
            auto p=point_on_board(lab.log[j-1].state.mech[i].at);
            auto q=point_on_board(lab.log[j].state.mech[i].at);
            if (p==q) continue;
            for (int k=0;k<4;++k)
                art.line(p+(q-p)*(.25f*float(k)),p+(q-p)*(.25f*float(k)+.16f),.065f,.058f,color,.75f);
        }
    }
    std::array<Vec,2> positions;
    for (int i=0;i<2;++i) {
        auto p=point_on_board(before.mech[i].at),q=point_on_board(s.mech[i].at);
        const float k=std::min(1.f,t/.47f);
        positions[i]=p+(q-p)*(k*k*(3-2*k));
    }
    for (int i=0;i<2;++i) {
        const auto& m=s.mech[i];const auto color=team(i);
        const auto move=f.turn.actions[i];
        const bool firing=lab.cursor && move==Move::fire && t>=.44f && t<.85f;
        const auto p=positions[i],q=positions[1-i];
        Agent a;
        a.role=Role::pilot;a.id=unsigned(i);
        a.pos=p;a.facing=unit(q-p);a.hp=t<.78f?before.mech[i].hp:m.hp;
        a.velocity=(point_on_board(m.at)-point_on_board(before.mech[i].at))*(t<.47f?3.f:0.f);
        a.muzzle=firing?std::max(1,9-int((t-.44f)*20)):0;
        a.flash=f.turn.damage[i] && t>.5f && t<.67f?1:0;
        a.anim.current=!a.alive()?Action::down:firing?Action::fire:
            length(a.velocity)>0?Action::walk:Action::idle;
        a.anim.elapsed=4+unsigned((!a.alive()?t-.78f:t)*38);
        parts(a,1.18f,time,false);
        art.ring(p,.096f,1.14f,color,32,.052f,time,.81f,1.47f);
        out_.illuminate(point(p,1.57f),4.5f,linear(color)*7.f);
        if (move==Move::guard) {
            for (float h0:{.18f,.75f,1.33f}) art.ring(p,h0,1.46f,color,22,.075f,time*1.8f+h0,.88f,2.5f);
            if (f.turn.reflected[i] && t>.47f && t<.87f) art.line(p,q,1.42f,.097f,color,4);
        }
        if (move==Move::pulse) {
            art.ring(p,.3f,.8f+4.4f*t,color,44,.12f,time,.97f,2.8f);
            art.ring(p,.23f,.62f+4.1f*t,white,44,.048f,time,.75f,2);
        }
        if (firing) {
            const auto end=f.turn.reflected[1-i]?q-a.facing*1.14f:
                           f.turn.damage[1-i]?q:point_on_board(before.mech[1-i].at);
            art.line(p,end,.94f,.145f,color,4.5f);
            art.line(p,end,.99f,.056f,white,4.5f);
            art.disk(end,.97f,.32f,.16f,white,4.f);
        }
        if (f.turn.damage[i] && t>.47f) for (int j=0;j<15;++j) {
            float k=t-.47f;
            auto dir=radial(float(j)*.418879f);
            auto start=p+dir*(.77f+k*float(1+j%3)*1.58f);
            art.line(start,start+dir*.26f,.42f+(1-k)*float(j%4)*.38f,.069f,orange,3.8f);
        }
    }
}

void Stage::arena_view(const Battle& b,float aspect,bool routes,float reserved) {
    draw_arena(b.level(),b.world(),aspect,routes,&b,nullptr);
    if (reserved>0) {
        const float h=std::max(9.95f,14.45f/(aspect*(1-reserved)));
        const float shift=h*aspect*reserved;
        out_.camera=glm::ortho(-h*aspect+shift,h*aspect+shift,-h,h,1.f,100.f)*
                    glm::lookAt(out_.eye,vec3(0,.24f,0),vec3(0,1,0));
    }
}
void Stage::coop(const duo::Map& map,const duo::State& state,float aspect,bool monitor) {
    draw_arena(map.level,map.world,aspect,false,nullptr,&state);
    if (monitor) {
        const float taken=std::min(.23f,.35f/aspect);
        const float h=std::max(9.57f,14.05f/(aspect*(1-taken)));
        const float shift=h*aspect*taken;
        out_.camera=glm::ortho(-h*aspect+shift,h*aspect+shift,-h,h,1.f,100.f)*
                    glm::lookAt(out_.eye,vec3(0,.24f,0),vec3(0,1,0));
    }
}
void Stage::draw_arena(const Level& level,const Space& world,float aspect,bool routes,
                       const Battle* single,const duo::State* team) {
    const float time=float(single?single->tick():team->tick)*step_time;
    const auto objective=level.task;
    const bool shield=single?single->shield():team->shield();
    const Color accent=objective==Objective::defend?blue:objective==Objective::overload?0xff6230:orange;
    const vec3 eye{0,35,19};
    start(time,eye,18);
    const float h=std::max(9.57f,14.55f/aspect);
    out_.camera=glm::ortho(-h*aspect,h*aspect,-h,h,1.f,100.f)*
                glm::lookAt(eye,vec3(0,.24f,0),vec3(0,1,0));
    Artist art{out_};
    art.box({0,-.62f,0},{55,.25f,32},0x09111f);
    art.box({0,-.25f,0},{27,.29f,17},ink);
    for (int i=-6;i<=6;++i) for (int j=-4;j<4;++j) {
        const float x=float(i)*2,z=float(j)*2+1;
        const bool edge=std::abs(i)==6 || std::abs(z)>6;
        const Color panel=edge?0x27394e:((i+j)%2?0x415465:0x3d5060);
        art.box({x,-.074f,z},{1.97f,.14f,1.97f},panel,0,0,.57f,.30f);
        for(float k:{-.84f,.84f}) art.box({x+k,.002f,z+k},{.09f,.01f,.09f},ink);
        if (!edge && i%3==0) {
            art.box({x-.82f,.002f,z+.71f},{.06f,.012f,.23f},steel);
            art.box({x-.74f,.002f,z+.71f},{.035f,.012f,.23f},steel);
        }
    }
    for (float sign:{-1.f,1.f}) {
        for (int j=-6;j<=6;++j) {
            const auto x=2*float(j);
            art.box({x,.16f,sign*8.16f},{1.94f,.51f,.44f},trim);
            art.box({x,.429f,sign*8.16f},{1.57f,.033f,.13f},j%3?steel:accent,0,j%3?0:2.3f);
            art.box({x,.013f,sign*7.41f},{1.74f,.02f,.048f},j%2?accent:light,0,.1f);
        }
        for (int j=-3;j<=3;++j) {
            const auto z=float(j)*2.3f;
            art.box({sign*13.22f,.18f,z},{.55f,.57f,2.22f},trim);
            art.box({sign*13.18f,.49f,z},{.11f,.04f,1.68f},j%2?accent:blue,0,1.8f);
            for (int i=-2;i<=2;++i)
                art.box({sign*12.44f,.005f,z+float(i)*.31f},{.46f,.02f,.098f},steel,.56f);
        }
        for (auto s:{1.f,-1.f}) {
            auto p=Vec{sign*10.9f,s*5.57f};
            art.ring(p,.018f,1.16f,steel,32,.05f,0,.76f,0);
            art.ring(p,.019f,.93f,accent,12,.041f,0,.56f,.35f);
            art.line(p-Vec{.28f,0},p+Vec{.28f,0},.02f,.071f,steel,0);
            art.line(p-Vec{0,.28f},p+Vec{0,.28f},.02f,.071f,steel,0);
        }
    }
    if (objective!=Objective::clear) {
        art.ring({},.008f,2.3f,accent,64,.041f,0,.87f,.45f);
        art.ring({},.011f,2.55f,steel,84,.135f,0,.36f,.05f);
    }
    if (objective==Objective::defend) {
        art.disk({},.08f,1.95f,.15f,ink);
        art.disk({},.24f,1.65f,.2f,trim);
        art.disk({},.68f,.94f,.81f,cyan,1.7f);
        art.ring({},.42f,1.f,blue,12,.084f,time,.64f,1.35f);
        art.disk({},1.04f,1.12f,.15f,steel);
        art.disk({},1.13f,.68f,.06f,cyan,2);
        out_.illuminate({0,1.5f,0},5,{1,14,17});
    }
    for (const auto& obstacle:level.cover) art.obstacle(obstacle,accent);
    const auto draw_agent=[&](const Agent& a) {
        bool hero=a.role==Role::pilot;
        bool boss=a.role==Role::warden;
        if (!a.alive() && a.anim.elapsed>28 && !(hero && team)) return;
        const auto tint=hero?(team && a.id==1?0xbe98ffu:cyan):boss?orange:red;
        const auto scale=hero?1.05f:boss?1.65f:.79f;
        parts(a,scale,time,false);
        if (!a.alive()) return;
        if (hero) {
            art.ring(a.pos,.055f,1.05f,tint,32,.044f,time,.82f,1.3f);
            out_.illuminate(point(a.pos,1.62f),3.8f,{.12f,4.9f,5.7f});
            auto nose=a.pos+a.facing*1.48f;
            for (float s:{-1.f,1.f})
                art.line(nose-a.facing*.28f+Vec{-a.facing.z,a.facing.x}*.18f*s,nose,.08f,.052f,white,2);
        }
        if (boss && shield) {
            for (float y:{.23f,.7f,1.15f}) art.ring(a.pos,y,1.97f,orange,24,.055f,time+y,.74f,2.1f);
        }
        if (a.muzzle) {
            if (team && length(a.target-a.pos)>.01f) {
                art.line(a.pos,a.target,.76f,.095f,tint,3.75f);
                art.line(a.pos,a.target,.79f,.034f,white,3.1f);
                art.disk(a.target,.79f,.25f,.12f,tint,5);
                for(int j=0;j<7;++j) {
                    auto d=radial(float(j)*.8976f+time);
                    const float t=1.f-float(a.muzzle)/9;
                    art.line(a.target+d*(.31f*t),a.target+d*(.79f*t),.8f,.035f,orange,3.4f);
                }
            }
            const auto source=a.pos+a.facing*(scale*1.02f);
            art.disk(source,1.05f*scale,.31f,.19f,tint,4);
            out_.illuminate(point(source,scale*1.38f),3.8f,linear(tint)*(float(a.muzzle)*2.4f));
        }
        if (a.stun) art.ring(a.pos,1.32f,.57f,blue,11,.063f,4*time,.48f,2);
        if (a.windup>0) {
            float dist=boss?14.f:11.f;
            if (auto wall=world.ray(a.pos,a.lock,dist)) dist=wall->distance;
            for (float t=.9f;t<dist;t+=.48f)
                art.line(a.pos+a.lock*t,a.pos+a.lock*(std::min(dist,t+.28f)),.35f,.043f,red,2.6f);
        }
        if (routes && !hero) {
            auto from=a.pos;
            for (auto p:a.route.points) {
                art.line(from,p,.091f,.042f,blue,1.4f);
                from=p;
            }
        }
    };
    if (team) {
        for (const auto& p:team->pilots) {
            const auto tint=p.body.id?0xbe98ffu:cyan;
            draw_agent(p.body);
            if (!p.body.alive()) {
                art.ring(p.body.pos,.07f,duo::repair_radius,tint,48,.055f,time,.8f,1.8f);
            }
            if (p.pulse>pulse_delay-30) {
                auto r=.4f+4.3f*float(pulse_delay-p.pulse)/29;
                art.ring(p.center,.18f,r,tint,64,.092f,time,.95f,2.5f);
                art.ring(p.center,.22f,r*.89f,blue,36,.062f,-time*2,.72f,1.7f);
                out_.illuminate(point(p.center,1),6,linear(tint)*18.f);
            }
        }
        for (const auto& a:team->guards) draw_agent(a);
        out_.illuminate({-10,2,-5.5f},6,linear(cyan)*9.f);
        out_.illuminate({10,2,-5.5f},6,linear(0xb779ff)*11.f);
        return;
    }
    const auto& b=*single;
    draw_agent(b.hero());
    for (auto& a:b.agents()) draw_agent(a);
    if (b.pulse()>pulse_delay-30) {
        const auto r=.43f+4.27f*float(pulse_delay-b.pulse())/29;
        art.ring(b.pulse_center(),.13f,r,cyan,64,.093f,time,.95f,2.4f);
        art.ring(b.pulse_center(),.19f,r*.89f,blue,36,.061f,-time*2,.71f,1.9f);
        out_.illuminate(point(b.pulse_center(),1),6,{1,24,33});
    }
    for (auto& s:b.shots()) {
        Color tint=s.friendly?cyan:red;
        auto start=s.pos-unit(s.velocity)*(s.friendly?.66f:.42f);
        art.line(start,s.pos,.61f,.125f,tint,4.3f);
        art.disk(s.pos,.62f,.21f,.21f,s.friendly?white:orange,3.7f);
        if (out_.lights.size()<13) out_.illuminate(point(s.pos,.83f),2.75f,linear(tint)*10.f);
    }
    for (auto& s:b.sparks()) {
        float ratio=float(s.life)/float(s.total);
        auto color=s.friendly?cyan:orange;
        auto dir=glm::normalize(s.velocity);
        auto up=std::abs(dir.y)>.97f?vec3(1,0,0):vec3(0,1,0);
        auto right=glm::normalize(glm::cross(dir,up));
        mat4 m(vec4(dir*(.06f+.158f*ratio),0),vec4(glm::cross(right,dir)*.046f,0),
               vec4(right*.045f,0),vec4(s.pos,1));
        out_.submit(Shape::box,{m,vec4(linear(color),ratio*4.4f),{0,0,.32f,.23f}});
    }
    for (float x:{-11.f,11.f})
        out_.illuminate({x,1.9f,-6.7f},5,linear(accent)*12.f);
}

void Stage::formation(const Field& battle,float aspect,int height,const Options& opt) {
    const auto& stats=battle.counters();
    const auto half=battle.half_size();
    const float t=float(stats.step)/60.f;
    const vec3 center=point(opt.focus,0);
    const vec3 eye=center+vec3(0,106,66);
    const auto h=std::max(half.z*1.23f,half.x/(aspect*.74f)*1.16f)/opt.zoom;
    start(t,eye,h*aspect);
    // The rightmost quarter of the framebuffer belongs to the profiler.
    const float w=h*aspect;
    const auto look=glm::lookAt(eye,center,vec3(0,1,0));
    out_.camera=glm::ortho(-.75f*w,1.25f*w,-h,h,1.f,300.f)*look;
    const gfx::Frustum frustum(glm::ortho(-.75f*w,.75f*w,-h,h,1.f,300.f)*look);
    const auto span=h*std::max(aspect*.80f,1.1f)+3;
    out_.sun_camera=glm::ortho(-span,span,-span,span,1.f,360.f)*
                    glm::lookAt(center+out_.sun*166.f,center,vec3(0,1,0));
    Artist art{out_};
    art.box({0,-.53f,0},{400,.3f,400},0x081320);
    art.box({0,-.20f,0},{2*half.x+.5f,.28f,2*half.z+.5f},ink);
    const auto nx=int(std::ceil(half.x/3)),nz=int(std::ceil(half.z/3));
    const float dx=half.x/float(nx),dz=half.z/float(nz);
    for(int i=-nx;i<nx;++i) for (int j=-nz;j<nz;++j) {
        const float x=(float(i)+.5f)*dx,z=(float(j)+.5f)*dz;
        Color tile=i<0?((i+j)%2?0x244053:0x253c50):((i+j)%2?0x403644:0x403848);
        art.box({x,-.035f,z},{dx-.036f,.07f,dz-.036f},tile,0,0,.61f,.23f);
    }
    for(float sign:{-1.f,1.f}){
        Color color=sign<0?cyan:red;
        for (int j=-nz;j<nz;++j) {
            auto z=dz*(float(j)+.5f);
            art.box({sign*half.x,.24f,z},{.34f,.6f,dz-.05f},trim);
            art.box({sign*half.x,.56f,z},{.19f,.09f,dz*.65f},color,0,2.1f);
            art.box({0,.016f,z},{.076f,.021f,dz*.71f},light,0,.46f);
        }
        for (int i=-nx;i<nx;++i){
            auto x=dx*(float(i)+.5f);
            art.box({x,.056f,sign*half.z},{dx*.96f,.14f,.17f},x<0?cyan:red,0,.9f);
        }
        art.ring({sign*half.x*.72f,0},.026f,half.z*.29f,color,48,.083f,0,.79f,1.4f);
        out_.illuminate({sign*5,3.2f,0},8,linear(color)*12.f);
    }
    art.ring({},.025f,half.z*.52f,light,84,.034f,0,.7f,.6f);
    art.ring({},.028f,half.z*.23f,light,60,.048f,0,.85f,1.3f);
    detail_.resize(battle.units().size(),3);
    const float pixels=1.36f*float(height)/(2*h);
    for (unsigned i=0;i<battle.units().size();++i) {
        const auto& unit=battle.units()[i];
        if (unit.respawn) continue;
        // Bound includes the swept feet, gun and projected shadow on the deck.
        if (opt.cull && !frustum.intersects(point(unit.at,.55f),2.15f)) {++census_.rejected;continue;}
        const float projected=glm::length(eye-point(unit.at,.5f));
        const float priority=pixels*(glm::length(eye-center)/projected);
        detail_[i]=gfx::detail_for(priority,detail_[i]);
        const unsigned level=gpu_ && opt.lod?detail_[i]:0;
        const unsigned phase=(stats.step+i*7)%40/2;
        Agent pilot;
        pilot.pos=unit.at;
        pilot.facing=unit.axis;
        pilot.hp=unit.hp;
        pilot.flash=unit.flash;
        pilot.role=unit.side?Role::hunter:Role::pilot;
        pilot.anim.current=Action::walk;
        pilot.anim.elapsed=phase*2+40;
        const auto key=int(phase+20*(unit.side+(unit.flash?2u:0u)));
        parts(pilot,.77f,t,false,level,key);
    }
    battle.beams().each([&](const Pulse& beam) {
        const auto f=float(beam.life)/7.f;
        const auto color=beam.side?red:cyan;
        const auto delta=beam.end-beam.start;
        art.line(beam.start+delta*((1.f-f)*.76f),beam.end,.88f,.047f+.044f*f,color,2.3f+2*f);
        art.disk(beam.end,.96f,beam.lethal?.66f:.26f,.17f,beam.lethal?orange:white,4*f);
        if (out_.lights.size()<14 && frustum.intersects(point(beam.end,.9f),1.2f))
            out_.illuminate(point(beam.end,1.7f),3.4f,linear(color)*(f*16));
    });
}

} // namespace front
