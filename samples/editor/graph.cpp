#include "editor.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace studio {
namespace {
using namespace hue;
const char* caption(const Node& n) {
    if (n.type==Type::selector) return "优先选择器";
    if (n.type==Type::condition) return check_names.at(n.operation);
    return task_names.at(n.operation);
}
Color tone(Type type) { return type==Type::selector?violet:(type==Type::condition?blue:gold); }
const char* type_title(Type type) {
    return type==Type::selector?"SELECTOR":(type==Type::condition?"条件":"动作");
}
void wire(ImDrawList* dl,V from,V to,Color tint,float thickness) {
    const float reach=std::clamp(std::abs(from.y-to.y)*0.65f,18.0f,200.0f);
    dl->AddBezierCubic(from,from+V(0,reach),to-V(0,reach),to,tint,thickness);
}
} // namespace

void Editor::node_properties() {
    const auto data=session_.document().graph;
    const auto n=data.get(node_);
    label(type_title(n.type),tone(n.type));
    ui::Text("%s   /   #%d",caption(n),n.id);
    section("节点配置");
    ui::BeginDisabled(!editing());
    if (n.type!=Type::selector) {
        int op=n.operation;
        ui::SetNextItemWidth(-1);
        const bool changed=n.type==Type::condition?
            ui::Combo("##check",&op,check_names.data(),int(check_names.size())):
            ui::Combo("##task",&op,task_names.data(),int(task_names.size()));
        if (changed) change("更改节点行为",[&](Document& doc){doc.graph.get(n.id).operation=op;});
        if (n.type==Type::condition) {
            if (n.operation==int(Check::evidence)) {
                int threshold=n.threshold;
                ui::SetNextItemWidth(-1);
                const bool adjusted=ui::SliderInt("##threshold",&threshold,1,180,"目击证据 >= %d");
                start_gesture();
                if (adjusted) change("修改证据阈值",[&](Document& d){d.graph.get(n.id).threshold=threshold;},property_gesture_);
            }
            bool enabled=n.linked;
            if (ui::Checkbox("连接到根节点",&enabled))
                change("切换条件分支",[&](Document& d){d.graph.get(n.id).linked=enabled;});
            ui::Text("优先级   %d",data.branch(n.id)+1);
            if (chip("上移")) change("提高优先级",[&](Document& d){d.graph.prioritize(n.id,-1);d.graph.arrange();});
            ui::SameLine();
            if (chip("下移")) change("降低优先级",[&](Document& d){d.graph.prioritize(n.id,1);d.graph.arrange();});
            ui::Spacing();
            ui::Text("连接动作   %s",n.next?caption(data.get(n.next)):"未连接");
        }
        section("结构");
        if (chip("断开输入")) change("断开连线",[&](Document& d){d.graph.detach(n.id);});
        ui::SameLine();
        if (chip("删除节点")) remove();
    } else {
        ui::TextWrapped("按编号从小到大检查分支。第一个返回运行中或成功的分支将获得控制权。");
        if (chip("恢复默认行为树")) {
            change("恢复默认行为树",[](Document& d){d.graph=Graph::defaults();});
            node_=0;
            graph_pan_={};
            graph_zoom_=1;
        }
    }
    ui::EndDisabled();
    section("连线操作");
    ui::TextWrapped("拖动节点下方的输出圆点，连接到下一级的输入圆点。右键输入圆点可以断开连接。");
    ui::Spacing();
    ui::TextWrapped("通过上移和下移调整优先级。末尾保留无条件巡逻或原地扫描分支。");
    if (chip("返回实体属性")) node_=0;
}

void Editor::graph() {
    const bool visible=ui::Begin(panel_names[3],nullptr,ImGuiWindowFlags_NoScrollbar|ImGuiWindowFlags_NoScrollWithMouse);
    if (!visible) { ui::End(); return; }
    const auto data=session_.document().graph;
    const auto& game=session_.game();
    const auto* drone=find_guard(game,selection_);
    const auto& program=game.behavior().program();
    const auto state=[&](const Node& n) {
        if (editing() || !drone) return ai::Status::idle;
        if (n.type==Type::selector) return drone->execution.status(0);
        const auto branch=data.branch(n.id);
        if (branch<0) return ai::Status::idle;
        const auto index=program.at(0).children.at(branch);
        return drone->execution.status(n.type==Type::condition?index:program.at(index).children.at(1));
    };
    ui::BeginDisabled(!editing());
    for (int i=0;i<2;++i) {
        if (i) ui::SameLine();
        if (chip(i?"+ 动作":"+ 条件")) {
            change("添加节点",[&](Document& d) {
                node_=d.graph.add(i?Type::action:Type::condition,{45.0f+25.0f*i,i?135.0f:42.0f});
            });
            graph_pan_={};
            graph_zoom_=1;
        }
    }
    ui::SameLine();
    if (chip("整理")) {
        change("排列行为树",[](Document& d){d.graph.arrange();});
        graph_pan_={};
        graph_zoom_=1;
    }
    ui::EndDisabled();
    ui::SameLine();
    if (chip("适配")) { graph_pan_={}; graph_zoom_=1; }
    ui::SameLine(0,20);
    try {
        const auto branches=data.rules();
        if (editing()) label("可运行",mint);
        else if (drone) {
            ui::TextColored(rgba(mint),"守卫 0%u    /    %s",drone->id,action_names.at(std::size_t(drone->intent.action)));
        } else label("请选择守卫");
        if (ui::GetContentRegionAvail().x>680) {
            ui::SameLine();
            ui::TextDisabled("   %d 分支   /   %d 节点",int(branches.size()),int(data.nodes.size()));
        }
    } catch (const std::exception& ex) { label(ex.what(),red); }

    const auto canvas=ui::GetCursorScreenPos();
    const auto room=ui::GetContentRegionAvail();
    if (room.x<40 || room.y<30) {ui::End();return;}
    ui::InvisibleButton("##tree",room);
    const auto hover=ui::IsItemHovered();
    const auto click=ui::IsItemClicked();
    auto* dl=ui::GetWindowDrawList();
    const auto& io=ui::GetIO();
    const auto mouse=io.MousePos;
    float right=1,lower=1;
    for (const auto& n:data.nodes) {
        right=std::max(right,n.at.x+156);
        lower=std::max(lower,n.at.z+51);
    }
    // Keep the transform fixed while dragging. Bounds may change every frame.
    static V extent{892,219};
    if (!drag_node_ && graph_zoom_==1 && graph_pan_.x==0 && graph_pan_.y==0)
        extent={std::max(892.0f,right),std::max(219.0f,lower)};
    const float fit=std::clamp(std::min((room.x-26)/extent.x,(room.y-12)/extent.y),0.52f,1.30f);
    if (hover) {
        if (ui::IsMouseDown(2)) graph_pan_+=io.MouseDelta;
        const auto before=graph_zoom_;
        graph_zoom_=std::clamp(graph_zoom_*std::pow(1.12f,io.MouseWheel),0.55f,2.5f);
        const auto local=mouse-canvas-room*0.5f;
        graph_pan_=local-(local-graph_pan_)*(graph_zoom_/before);
    }
    const float scale=fit*graph_zoom_;
    const auto base=canvas+(room-extent*scale)*0.5f+graph_pan_;
    const auto box=V(156,51)*scale;
    const auto location=[&](const Node& n){return base+V(n.at.x,n.at.z)*scale;};
    const auto in=[&](const Node& n){return location(n)+V(box.x/2,0);};
    const auto out=[&](const Node& n){return in(n)+V(0,box.y);};
    dl->PushClipRect(canvas,canvas+room,true);
    dl->AddRectFilled(canvas,canvas+room,bg,4);
    const float spacing=std::clamp(20*scale,12.0f,42.0f);
    for (float y=std::fmod(base.y-canvas.y,spacing);y<room.y;y+=spacing)
        for (float x=std::fmod(base.x-canvas.x,spacing);x<room.x;x+=spacing)
            dl->AddCircleFilled(canvas+V(x,y),1.05f,IM_COL32(44,57,74,255),6);
    const auto& root=data.get(1);
    for (const auto& n:data.nodes) if (n.type==Type::condition) {
        const bool active=state(n)==ai::Status::running;
        const auto tint=active?mint:IM_COL32(93,116,142,255);
        if (n.linked) wire(dl,out(root),in(n),tint,active?3.4f:1.9f);
        if (n.next) wire(dl,out(n),in(data.get(n.next)),tint,active?3.4f:1.9f);
    }
    if (link_) wire(dl,out(data.get(link_)),mouse,mint,3);
    int picked=0,output=0,input=0;
    const auto over=[&](V p){return std::hypot(mouse.x-p.x,mouse.y-p.y)<10;};
    for (const auto& n:data.nodes) {
        const auto a=location(n),b=a+box;
        const bool body=mouse.x>=a.x && mouse.x<=b.x && mouse.y>=a.y && mouse.y<=b.y;
        if (body) picked=n.id;
        const auto result=state(n);
        const bool active=result==ai::Status::running;
        const auto tint=active?mint:tone(n.type);
        const auto key=std::to_string(n.id);
        marks_["node"+key]=(a+b)*0.5f;
        const auto fill=active?fill_on:(n.type==Type::action?IM_COL32(42,39,39,255):bar);
        dl->AddRectFilled(a,b,fill,6);
        dl->AddRect(a,b,n.id==node_?white:(active?tint:(body?muted:line)),6,0,n.id==node_||active?2.0f:1.0f);
        dl->AddRectFilled(a+V(1,5),V(a.x+4,b.y-5),tint,2);
        const float font=std::clamp(scale*16,10.0f,19.0f);
        const auto desc=std::string(type_title(n.type))+
            (n.type==Type::condition?(n.linked?"   0"+std::to_string(data.branch(n.id)+1):"   OFF"):"");
        dl->AddText(ui::GetFont(),font*0.79f,a+V(12,5)*scale,tint,desc.c_str());
        dl->AddText(ui::GetFont(),font,a+V(12,24)*scale,white,caption(n));
        if (active || result==ai::Status::failure) {
            dl->AddCircleFilled({b.x-13*scale,a.y+13*scale},3.6f,active?mint:muted);
        }
        const auto port=[&](V p,bool source) {
            dl->AddCircleFilled(p,5.7f,bg);
            dl->AddCircle(p,4.5f,over(p)?white:tint,16,2);
            marks_[(source?"out":"in")+key]=p;
            if (over(p)) (source?output:input)=n.id;
        };
        if (n.type!=Type::selector) port(in(n),false);
        if (n.type!=Type::action) port(out(n),true);
    }
    dl->PopClipRect();
    if (click && !input) {
        node_=picked;
        if (editing() && output) {
            node_=output;
            link_=output;
        } else if (editing() && picked) {
            drag_node_=picked;
            graph_gesture_=gesture();
            node_offset_=mouse-location(data.get(picked));
        }
    }
    if (hover && editing() && input && ui::IsMouseClicked(1))
        change("断开连线",[&](Document& d){d.graph.detach(input);});
    if (drag_node_ && ui::IsMouseDragging(0) && (io.MouseDelta.x!=0 || io.MouseDelta.y!=0)) {
        const auto pt=(mouse-node_offset_-base)/scale;
        change("移动节点",[&](Document& doc){doc.graph.get(drag_node_).at={pt.x,pt.y};},graph_gesture_);
    }
    if (!ui::IsMouseDown(0)) {
        if (link_ && input && hover) change("连接节点",[&](Document& d){d.graph.connect(link_,input);});
        link_=drag_node_=0;
    }
    ui::End();
}
} // namespace studio
