#include "editor.hpp"
#include <glm/gtc/matrix_transform.hpp>
#include <algorithm>
#include <cmath>
#include <numbers>

namespace studio {
using namespace hue;
namespace {
struct Projection {
    gfx::Frame& frame;
    V origin,size;
    gfx::mat4 inverse;
    V screen(Vec p,float height=0.1f) const {
        const auto a=frame.project({p.x,height,p.z},{size.x,size.y});
        return origin+V(a.x,a.y);
    }
    gfx::vec3 world(V pixel,float depth) const {
        const auto pos=(pixel-origin)/size;
        const auto p=inverse*gfx::vec4(2*pos.x-1,1-2*pos.y,depth,1);
        return gfx::vec3(p)/p.w;
    }
    Vec floor(V pixel) const {
        const auto a=world(pixel,-1),dir=world(pixel,1)-a;
        const auto p=a-dir*(a.y/dir.y);
        return {p.x,p.z};
    }
    Selection pick(const Game& game,V pixel) const {
        const auto eye=world(pixel,-1),dir=world(pixel,1)-eye;
        float best=1;
        Selection hit{};
        const auto box=[&](Selection s,Box b,float height) {
            const auto a=(gfx::vec3(b.lo.x,0,b.lo.z)-eye)/dir;
            const auto z=(gfx::vec3(b.hi.x,height,b.hi.z)-eye)/dir;
            const auto lo=glm::min(a,z),hi=glm::max(a,z);
            const float near_t=std::max({0.0f,lo.x,lo.y,lo.z});
            if (near_t<=std::min({hi.x,hi.y,hi.z}) && near_t<best) {
                hit=s;
                best=near_t;
            }
        };
        const auto& m=game.map();
        for (std::size_t i=0;i<m.blocks.size();++i) box({Object::block,i},m.blocks[i].base,m.blocks[i].height+0.2f);
        for (std::size_t i=0;i<3;++i) box({Object::relay,i},Box::around(m.relays[i],{0.8f,0.8f}),1.6f);
        box({Object::player,0},Box::around(game.pilot().at,{0.53f,0.53f}),1.5f);
        game.entities().each<Drone>([&](sentinel::Entity,const Drone& d) {
            box({Object::guard,d.id-1},Box::around(d.at,{0.65f,0.65f}),1.65f);
        });
        return hit;
    }
};
void dotted(ImDrawList* dl,V a,V b,Color tint,float width=2.2f) {
    const auto v=b-a;
    const auto length=std::hypot(v.x,v.y);
    if (length<0.1f) return;
    for (float t=0;t<length;t+=12)
        dl->AddLine(a+v*(t/length),a+v*(std::min(t+7.5f,length)/length),tint,width);
}
void badge(ImDrawList* list,V center,const std::string& text,Color tint,bool selected=false) {
    const auto size=ui::CalcTextSize(text.c_str());
    const auto margin=size*0.5f+V(7,3);
    list->AddRectFilled(center-margin,center+margin,selected?tint:IM_COL32(10,19,29,232),4);
    list->AddText(center-size*0.5f,selected?bg:tint,text.c_str());
}
Vec snapped(Vec p,bool enabled) {
    if (!enabled) return p;
    return {std::round(p.x*2)*0.5f,std::round(p.z*2)*0.5f};
}
} // namespace

void Surface::resize(int w,int h) {
    if (w==width && h==height) return;
    if (!framebuffer) {
        glGenFramebuffers(1,&framebuffer);
        glGenTextures(1,&texture);
    }
    width=w;
    height=h;
    glBindTexture(GL_TEXTURE_2D,texture);
    glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,w,h,0,GL_RGBA,GL_UNSIGNED_BYTE,nullptr);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
    glBindFramebuffer(GL_FRAMEBUFFER,framebuffer);
    glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,texture,0);
    if (glCheckFramebufferStatus(GL_FRAMEBUFFER)!=GL_FRAMEBUFFER_COMPLETE)
        throw std::runtime_error("editor framebuffer incomplete");
    glBindFramebuffer(GL_FRAMEBUFFER,0);
}
Surface::~Surface() {
    if (framebuffer) glDeleteFramebuffers(1,&framebuffer);
    if (texture) glDeleteTextures(1,&texture);
}

void Editor::view() {
    ui::PushStyleVar(ImGuiStyleVar_WindowPadding,V(0,0));
    const bool visible=ui::Begin(panel_names[1],nullptr,ImGuiWindowFlags_NoScrollbar|ImGuiWindowFlags_NoScrollWithMouse);
    ui::PopStyleVar();
    if (!visible) { ui::End(); return; }
    ui::SetCursorPosX(10);
    ui::SetCursorPosY(ui::GetCursorPosY()+7);
    const auto avail=ui::GetContentRegionAvail();
    if (editing()) {
        for (int i=0;i<3;++i) {
            if (i) ui::SameLine();
            if (chip(tools[i],tool_==i)) { tool_=i; placement_=-1; }
            if (ui::IsItemHovered()) ui::SetTooltip("%s",i==0?"拖动对象移动  W":(i==1?"横向拖动设备或守卫旋转  E":"拖动设备调整尺寸  R"));
        }
        ui::SameLine();
        ui::Checkbox("吸附",&snap_);
    } else {
        ui::AlignTextToFramePadding();
        label(session_.mode()==Mode::paused?"已暂停":(session_.game().drill()?"AI 演练":"运行中"),mint);
        ui::SameLine();
        ui::Text(" /   TICK  %llu",static_cast<unsigned long long>(session_.game().stats().ticks));
        ui::SameLine();
        ui::Text(" /   供电  %d / 3",session_.game().progress().count());
    }
    if (avail.x>630) {
        ui::SameLine(avail.x-342);
        ui::Checkbox("路线",&show_paths_);
        ui::SameLine();
        ui::Checkbox("碰撞",&colliders_);
        ui::SameLine();
        ui::Checkbox("标记",&show_names_);
        ui::SameLine();
        if (chip("复位")) { zoom_=1; pan_={}; }
        ui::SameLine();
        if (chip(shading_==gfx::View::lit?"光照":(shading_==gfx::View::normals?"法线":"阴影")))
            shading_=gfx::View((int(shading_)+1)%3);
    }
    const auto room=ui::GetContentRegionAvail();
    if (room.x<16 || room.y<16) {ui::End(); return;}
    const auto& io=ui::GetIO();
    const auto mouse=io.MousePos;
    const auto p=ui::GetCursorScreenPos();
    ui::InvisibleButton("##floor",room);
    const bool hover=ui::IsItemHovered();
    const bool click=ui::IsItemClicked();
    const bool shift=io.KeyShift || snap_;
    if (hover) {
        const auto old=zoom_;
        zoom_=std::clamp(zoom_*std::pow(1.12f,io.MouseWheel),0.55f,3.5f);
        const auto local=mouse-p-room*0.5f;
        pan_=local-(local-pan_)*(zoom_/old);
        if (ui::IsMouseDown(2)) pan_+=io.MouseDelta;
    }
    auto& game=session_.game();
    if (staged_!=session_.revision()) {
        stage_=std::make_unique<Stage>(game.map());
        staged_=session_.revision();
    }
    surface_.resize(std::max(1,int(room.x*io.DisplayFramebufferScale.x)),std::max(1,int(room.y*io.DisplayFramebufferScale.y)));
    auto& frame=stage_->compose(game,room.x/room.y,false);
    const float lens=zoom_*1.045f;
    frame.camera=glm::translate(gfx::mat4(1),{2*pan_.x/room.x,-2*pan_.y/room.y,0})*
                 glm::scale(gfx::mat4(1),{lens,lens,1})*frame.camera;
    const Projection pr{frame,p,room,glm::inverse(frame.camera)};
    marks_["openFloor"]=pr.screen({-12.4f,2.25f},0);
    counters_=renderer_.draw(frame,source_.pipeline(),{},surface_.width,surface_.height,shading_,surface_.framebuffer);
    glBindFramebuffer(GL_FRAMEBUFFER,0);
    auto* dl=ui::GetWindowDrawList();
    dl->PushClipRect(p,p+room,true);
    dl->AddImage(ImTextureID(surface_.texture),p,p+room,{0,1},{1,0});
    const auto& map=game.map();
    const auto outline=[&](Box b,float y,Color color,float line_width) {
        dl->AddQuad(pr.screen(b.lo,y),pr.screen({b.hi.x,b.lo.z},y),pr.screen(b.hi,y),
                    pr.screen({b.lo.x,b.hi.z},y),color,line_width);
    };
    if (colliders_) for (const auto& col:game.space().colliders()) {
        if (col.radius<=0) outline(col.bounds,0.08f,col.sensor?gold:mint,1.3f);
        else {
            const auto c=col.bounds.center();
            for (int i=0;i<32;++i) dl->AddLine(pr.screen(c+direction(i*0.19635f)*col.radius),
                pr.screen(c+direction((i+1)*0.19635f)*col.radius),col.sensor?gold:mint,1.5f);
        }
    }
    if (show_names_) {
        if (game.partner().active) badge(dl,pr.screen(game.partner().at,2.6f)-V(0,15),"青羽",mint,true);
        for (unsigned i=0;i<3;++i) badge(dl,pr.screen(map.relays[i],1.6f)-V(0,9),
            std::string(1,char('A'+i)),game.progress().powered[i]?mint:gold);
    }
    constexpr std::array colors{red,blue,gold,violet,mint,blue,gold,violet};
    game.entities().each<Drone>([&](sentinel::Entity,const Drone& d) {
        const auto active=selection_==Selection{Object::guard,d.id-1};
        const auto color=active?mint:colors.at(d.id-1);
        const auto center=pr.screen(d.at,1.2f);
        marks_["drone"+std::to_string(d.id)]=center;
        if (show_paths_) {
            auto a=pr.screen(d.at);
            if (editing()) {
                dotted(dl,a,pr.screen(d.flight.to),color);
                dl->AddCircle(pr.screen(d.flight.to),5,color,14,2);
            } else if (d.path && d.path.revision==game.grid().revision()) {
                for (auto i=d.waypoint;i<d.path.points.size();++i) {
                    const auto end=pr.screen(d.path.points[i]);
                    dl->AddLine(a,end,IM_COL32(8,16,25,150),4.5f);
                    dotted(dl,a,end,color,active?2.9f:2.2f);
                    dl->AddCircleFilled(end,4,color);
                    a=end;
                }
            }
        }
        if (show_names_) badge(dl,center-V(0,30),"0"+std::to_string(d.id),color,active);
        if (active) dl->AddCircle(center,21,mint,30,1.8f);
    });
    bool endpoint=false;
    if (exists(map,selection_)) {
        Vec pos=position(map,selection_);
        if (selection_.kind==Object::block) {
            const auto& b=map.blocks[selection_.index];
            outline(b.base,b.height+0.18f,mint,2.4f);
            outline(b.base,0.03f,mint,1.4f);
        }
        if (const auto* guard=find_guard(game,selection_)) {
            pos=guard->at;
            if (editing() && show_paths_ && length(guard->flight.to-pos)>0.1f) {
                const auto dest=pr.screen(guard->flight.to);
                const auto diff=dest-mouse;
                endpoint=std::hypot(diff.x,diff.y)<10;
                dl->AddCircleFilled(dest,7,endpoint?white:mint);
                dl->AddCircle(dest,10,mint,20,1.5f);
                if (endpoint) ui::SetTooltip("拖动巡逻终点");
            }
        }
        if (selection_.kind==Object::player) pos=game.pilot().at;
        const auto origin=pr.screen(pos);
        if (editing()) {
            if (tool_==1) dl->AddCircle(origin,33,gold,48,2);
            else {
                const auto axis=[&](V target,Color tint) {
                    dl->AddLine(origin,target,tint,2.5f);
                    dl->AddRectFilled(target-V(3,3),target+V(3,3),tint);
                };
                axis(origin+V(41,3),red);
                axis(origin+V(3,-36),blue);
            }
            dl->AddCircleFilled(origin,4,white);
        }
    }
    if (placement_>=0 && hover) {
        const auto at=snapped(pr.floor(mouse),shift);
        outline(Box::around(at,{0.75f,0.75f}),0.02f,mint,2);
        badge(dl,mouse-V(0,25),"单击放置   /   Esc 取消",mint);
    }
    if (!editing()) {
        if (game.progress().won) badge(dl,p+room*0.5f,"撤离成功    /    Esc 退出",mint);
        else if (game.pilot().grace>0) badge(dl,p+V(room.x/2,25),"被捕  /  返回起点",red);
        else if (game.progress().nearby>=0) badge(dl,p+V(room.x/2,25),"按 E 激活中继器",gold);
    }
    dl->PopClipRect();
    const auto ground=pr.floor(mouse);
    if (click) {
        if (editing() && placement_>=0) add(placement_,snapped(ground,shift));
        else {
            const auto hit=endpoint?selection_:pr.pick(game,mouse);
            choose(hit);
            if (editing() && exists(map,hit)) {
                Manipulation edit{hit,ground,position(map,hit)};
                edit.gesture=gesture();
                if (hit.kind==Object::guard) {
                    const auto& f=map.flights.at(hit.index);
                    edit.endpoint=endpoint;
                    edit.heading=f.heading;
                    edit.end=f.to;
                } else if (hit.kind==Object::block) {
                    const auto& b=map.blocks.at(hit.index);
                    edit.bound=b.base.hi-b.base.lo;
                    edit.turns=int(b.turns);
                }
                drag_=edit;
            }
        }
    } else if (drag_ && editing() && ui::IsMouseDragging(0) && (io.MouseDelta.x!=0 || io.MouseDelta.y!=0)) {
        const auto a=*drag_;
        const auto delta=ground-a.start;
        const auto target=a.target;
        if (a.endpoint) {
            change("移动巡逻终点",[&](Document& doc){doc.map.flights.at(target.index).to=snapped(a.end+delta,shift);},a.gesture);
        } else if (tool_==0) {
            change("移动对象",[&](Document& doc){move_to(doc.map,target,snapped(a.position+delta,shift));},a.gesture);
        } else if (tool_==1 && target.kind==Object::guard) {
            change("旋转守卫",[&](Document& d){d.map.flights.at(target.index).heading=
                std::remainder(a.heading+delta.x,2*std::numbers::pi_v<float>);},a.gesture);
        } else if (tool_==1 && target.kind==Object::block) {
            const auto turns=int(std::round(delta.x/1.5f))+a.turns-int(map.blocks[target.index].turns);
            if (turns%4) change("旋转设备",[&](Document& d){rotate_block(d.map.blocks.at(target.index),turns);},a.gesture);
        } else if (tool_==2 && target.kind==Object::block) {
            const auto extent=snapped(a.bound+delta,shift);
            change("缩放设备",[&](Document& d){resize_block(d.map.blocks.at(target.index),extent);},a.gesture);
        }
    }
    if (!ui::IsMouseDown(0)) drag_.reset();
    if (editing() && ui::BeginDragDropTarget()) {
        if (const auto* payload=ui::AcceptDragDropPayload("STUDIO_PREFAB"))
            add(*static_cast<const int*>(payload->Data),snapped(ground,shift));
        ui::EndDragDropTarget();
    }
    ui::End();
}
} // namespace studio
