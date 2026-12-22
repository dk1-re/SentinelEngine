#include "editor.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <numbers>

namespace studio {
namespace {
using namespace hue;
constexpr std::array archetypes{"守卫","冷却机组","信号塔","集装箱","货箱","隔断"};
constexpr float degrees=180.0f/std::numbers::pi_v<float>;
void field(const char* text,const std::string& value,Color tint=white) {
    label(text);
    ui::SameLine(std::max(ui::GetCursorPosX(),ui::GetWindowWidth()-ui::CalcTextSize(value.c_str()).x-17));
    label(value.c_str(),tint);
}
std::string decimal(double n,const char* fmt="%.2f") {
    char buf[96]{};
    std::snprintf(buf,sizeof(buf),fmt,n);
    return buf;
}
std::string coord(Vec p) { return decimal(p.x)+",   "+decimal(p.z); }
Color row_color(Object type) {
    switch (type) {
    case Object::player: return mint;
    case Object::guard: return blue;
    case Object::relay: return gold;
    default: return muted;
    }
}
} // namespace
void Editor::draw_rows(const Map& m,Object type,std::size_t count,const char* group) {
    const auto filter=std::string_view(filter_.data());
    ui::PushID(int(type));
    ui::PushStyleColor(ImGuiCol_Text,muted);
    ui::PushStyleColor(ImGuiCol_Header,bar);
    const auto title=std::string(group)+"     "+std::to_string(count);
    const bool expanded=ui::CollapsingHeader(title.c_str(),ImGuiTreeNodeFlags_DefaultOpen);
    ui::PopStyleColor(2);
    if (expanded || !filter.empty()) {
        for (std::size_t i=0;i<count;++i) {
            const Selection s{type,i};
            const auto name=name_of(m,s);
            if (name.find(filter)==std::string::npos) continue;
            const auto p=ui::GetCursorScreenPos();
            const auto width=ui::GetContentRegionAvail().x;
            ui::PushID(int(i));
            const bool chosen=selection_==s;
            if (ui::Selectable("##row",chosen,ImGuiSelectableFlags_AllowDoubleClick,{0,25})) {
                choose(s);
                if (ui::IsMouseDoubleClicked(0)) {
                    zoom_=1.7f;
                    const auto point=position(m,s);
                    const float k=std::min(float(surface_.width)/35.2f,float(surface_.height)/22.5f)*zoom_;
                    pan_={-point.x*k,-point.z*k*0.8f};
                }
            }
            if (type==Object::guard) remember(marks_,"guard"+std::to_string(i+1));
            auto* dl=ui::GetWindowDrawList();
            glyph(dl,p+V(16,12),type,chosen?mint:row_color(type));
            dl->AddText(p+V(37,3),chosen?mint:white,name.c_str());
            if (!editing() && type==Object::guard) {
                const auto* d=find_guard(session_.game(),s);
                if (d) {
                    const auto* behavior=action_names.at(std::size_t(d->intent.action));
                    dl->AddText(p+V(width-ui::CalcTextSize(behavior).x-6,3),d->sees?red:muted,behavior);
                }
            }
            ui::PopID();
        }
    }
    ui::PopID();
}

void Editor::hierarchy() {
    if (!ui::Begin(panel_names[0])) {ui::End();return;}
    const auto& m=session_.document().map;
    ui::AlignTextToFramePadding();
    ui::TextUnformatted("中继站 07");
    ui::SameLine(ui::GetWindowWidth()-89);
    ui::BeginDisabled(!editing());
    if (chip("+ 创建",placement_!=-1,72)) ui::OpenPopup("new");
    if (ui::BeginPopup("new")) {
        for (int i=0;i<int(archetypes.size());++i) if (ui::MenuItem(archetypes[i])) {
            placement_=i;
            log("单击视口中的空地放置对象，Esc 取消");
        }
        ui::EndPopup();
    }
    ui::EndDisabled();
    ui::SetNextItemWidth(-1);
    ui::InputTextWithHint("##search","搜索名称或编号",filter_.data(),filter_.size());
    ui::Spacing();
    draw_rows(m,Object::player,1,"玩家");
    if (!editing() && session_.game().partner().active &&
        std::string_view("维修机  青羽").find(filter_.data())!=std::string_view::npos) {
        ui::PushStyleColor(ImGuiCol_Text,mint);
        if (ui::Selectable("       青羽    /    维修机",selection_.kind==Object::none,0,{0,26})) {
            choose({});
            show_tab(7);
        }
        ui::PopStyleColor();
    }
    draw_rows(m,Object::guard,m.flights.size(),"无人机小队");
    draw_rows(m,Object::relay,3,"任务目标");
    draw_rows(m,Object::block,m.blocks.size(),"场景设备");
    ui::End();
}

bool Editor::drag(const char* text,float& value,float lo,float hi,float speed,const char* fmt) {
    ui::PushID(text);
    ui::AlignTextToFramePadding();
    label(text);
    ui::SameLine(114);
    ui::SetNextItemWidth(-1);
    const auto changed=ui::DragFloat("##field",&value,speed,lo,hi,fmt,ImGuiSliderFlags_AlwaysClamp);
    start_gesture();
    remember(marks_,std::string("property/")+text);
    ui::PopID();
    return changed;
}

void Editor::inspector() {
    if (!ui::Begin(panel_names[2])) {ui::End();return;}
    if (node_>0) { node_properties();ui::End();return; }
    const auto sel=selection_;
    const auto& model=session_.document().map;
    if (sel.kind==Object::none && !editing() && session_.game().partner().active) {
        const auto& bot=session_.game().partner();
        const auto& talk=radio_.talk;
        label("青羽    /    维修无人机",mint);
        field("ECS  /  Partner",std::string(phases.at(unsigned(bot.phase))),gold);
        section("执行状态");
        field("当前目标",std::string(goals.at(unsigned(bot.goal))),mint);
        field("世界坐标",coord(bot.at));
        field("剩余电量",std::to_string(bot.energy)+" / 2");
        field("已完成维修",std::to_string(bot.repairs));
        field("基地补能",std::to_string(bot.charges));
        section("GOAP  任务规划");
        field("搜索状态",std::to_string(bot.plan.expanded));
        field("预计总步数",std::to_string(bot.plan.cost));
        field("规划次数",std::to_string(bot.plans));
        section("A*  当前航线");
        field("扩展节点",std::to_string(bot.route.expanded));
        field("路径点",std::to_string(std::min(bot.next,bot.route.points.size()))+" / "+
              std::to_string(bot.route.points.size()),mint);
        field("导航版本",std::to_string(session_.game().grid().revision()));
        section("通讯与记忆");
        field("解析方式",talk.model()?"Qwen2.5  0.5B":"离线指令",mint);
        field("本地记录",std::to_string(talk.memory().notes().size())+" / 24");
        if (chip("查看通讯  Ctrl+5")) show_tab(7);
        ui::End();return;
    }
    if (!exists(model,sel)) {
        ui::TextWrapped("选择场景对象或行为节点查看属性。");
        ui::End();return;
    }
    const auto title=name_of(model,sel);
    const auto p=ui::GetCursorScreenPos();
    glyph(ui::GetWindowDrawList(),p+V(13,12),sel.kind,mint);
    ui::SetCursorPosX(ui::GetCursorPosX()+36);
    ui::TextUnformatted(title.c_str());
    ui::Spacing();
    if (sel.kind==Object::guard) {
        auto f=session_.game().map().flights.at(sel.index);
        const auto drone=*find_guard(session_.game(),sel);
        field("ECS  /  Drone","ID  "+std::to_string(drone.id),muted);
        section("变换与巡逻");
        const auto change_flight=[&]{
            change("修改巡逻航线",[&](Document& d){d.map.flights.at(sel.index)=f;},property_gesture_);
        };
        if (editing()) {
            if (drag("起点 X",f.from.x,-14.5f,14.5f)) change_flight();
            if (drag("起点 Z",f.from.z,-8.5f,8.5f)) change_flight();
            float angle=f.heading*degrees;
            if (drag("朝向",angle,-360,360,0.5f,"%.1f deg")) { f.heading=angle/degrees; change_flight(); }
            if (drag("终点 X",f.to.x,-14.5f,14.5f)) change_flight();
            if (drag("终点 Z",f.to.z,-8.5f,8.5f)) change_flight();
            if (drag("周期",f.period,2,240,0.1f,"%.1f s")) change_flight();
        } else {
            field("当前位置",coord(drone.at));
            field("当前朝向",decimal(drone.angle*degrees,"%.1f deg"));
            field("动作",action_names.at(std::size_t(drone.intent.action)),mint);
        }
        section("AI 感知");
        auto& t=f.tuning;
        auto& sensor=t.sensor;
        const auto tune=[&]{
            if (editing()) change("调整守卫参数",[&](Document& d){d.map.flights.at(sel.index).tuning=t;},property_gesture_);
            else attempt([&]{session_.tune(drone.id,t);});
        };
        if (drag("速度倍率",t.speed,0.1f,3,0.01f,"%.2f x")) tune();
        if (drag("视觉距离",sensor.range,1,15,0.025f,"%.2f m")) tune();
        float angle=2*sensor.half_angle*degrees;
        if (drag("视野夹角",angle,12,177,0.25f,"%.1f deg")) {sensor.half_angle=angle/(2*degrees);tune();}
        float threshold=float(sensor.confirmation);
        if (drag("确认步数",threshold,1,180,0.25f,"%.0f")) {sensor.confirmation=unsigned(std::round(threshold));tune();}
        if (drag("隔墙听觉",sensor.wall_gain,0,1,0.005f)) tune();
        if (editing()) {
            section("碰撞与导航");
            field("圆盘半径","0.30 m");
            field("导航网格","60 x 36");
            field("可用格点",std::to_string(session_.game().grid().walkable()));
        } else {
            label("运行时调整将在停止后还原",gold);
            section("个体记忆");
            field("视线",drone.sees?"已看见玩家":"未看见玩家",drone.sees?red:muted);
            field("目击证据",std::to_string(drone.memory.evidence)+"  /  "+std::to_string(sensor.confirmation));
            ui::PushStyleColor(ImGuiCol_PlotHistogram,red);
            ui::ProgressBar(float(drone.memory.evidence)/sensor.confirmation,{-1,5},"");
            ui::PopStyleColor();
            section("共享情报");
            const auto& intel=session_.game().squad().contact();
            if (intel) {
                field("报告来源","守卫 0"+std::to_string(intel->reporter),gold);
                field("感知方式",intel->observation.source==ai::Source::visual?"目击":"声音");
                field("最后位置",coord(intel->observation.at));
            } else label("小队暂无报告");
            section("A* 路径规划");
            field("展开节点",std::to_string(drone.path.expanded));
            field("路径点",std::to_string(drone.path.raw_points)+"   /   "+std::to_string(drone.path.points.size()),mint);
            field("重规划次数",std::to_string(drone.plans?drone.plans-1:0));
        }
    } else {
        section("变换");
        const auto& game=session_.game();
        auto pos=sel.kind==Object::player?game.pilot().at:position(model,sel);
        ui::BeginDisabled(!editing());
        auto move=[&]{ change("移动对象",[&](Document& doc){move_to(doc.map,sel,pos);},property_gesture_); };
        if (drag("位置 X",pos.x,-15,15)) move();
        if (drag("位置 Z",pos.z,-9,9)) move();
        if (sel.kind==Object::block) {
            auto b=session_.document().map.blocks.at(sel.index);
            auto size=b.base.hi-b.base.lo;
            auto update=[&](std::uint64_t gesture_id){
                change("更新设备组件",[&](Document& d){d.map.blocks.at(sel.index)=b;},gesture_id);
            };
            if (drag("宽度 X",size.x,0.5f,30)) {resize_block(b,size);update(property_gesture_);}
            if (drag("深度 Z",size.z,0.5f,18)) {resize_block(b,size);update(property_gesture_);}
            if (drag("高度 Y",b.height,0.25f,4)) update(property_gesture_);
            field("旋转",std::to_string(90*b.turns)+" deg");
            if (chip("左转 90")) { rotate_block(b,-1);update(0); }
            ui::SameLine();
            if (chip("右转 90")) { rotate_block(b,1);update(0); }
            section("渲染组件");
            int index=int(b.kind);
            ui::SetNextItemWidth(-1);
            if (ui::Combo("##kind",&index,block_names.data(),int(block_names.size()))) {b.kind=Kind(index);update(0);}
            section("碰撞组件");
            field("形状","AABB");
            field("图层","World  /  01");
            ui::TextWrapped("旋转按 90 度吸附，碰撞体尺寸和场景模型同步调整。");
        } else if (sel.kind==Object::player) {
            section("玩家控制器");
            field("半径","0.34 m");
            field("移动速度","4.80 m/s");
            field("冲刺速度","18.0 m/s");
        } else {
            section("交互触发器");
            field("半径","1.32 m");
            field("供电状态",session_.game().progress().powered[sel.index]?"已激活":"未激活");
        }
        ui::EndDisabled();
    }
    if (editing() && (sel.kind==Object::block || sel.kind==Object::guard)) {
        ui::Spacing();
        ui::Separator();
        ui::Spacing();
        ui::PushStyleColor(ImGuiCol_Text,red);
        if (chip("删除对象    Del",false,-1)) remove();
        ui::PopStyleColor();
    }
    ui::End();
}

void Editor::assets() {
    if (!ui::Begin(panel_names[4])) {ui::End();return;}
    label("预制对象    /    拖到视口，或选择后单击地面放置");
    ui::BeginDisabled(!editing());
    const int columns=std::max(1,int((ui::GetContentRegionAvail().x+8)/108));
    for (int i=0;i<int(archetypes.size());++i) {
        if (i%columns) ui::SameLine();
        ui::PushID(i);
        const V p=ui::GetCursorScreenPos();
        if (ui::Button("##object",{100,70})) placement_=i;
        remember(marks_,"asset"+std::to_string(i));
        auto* dl=ui::GetWindowDrawList();
        glyph(dl,p+V(50,21),i==0?Object::guard:Object::block,i==0?blue:gold);
        const auto* name=archetypes.at(i);
        dl->AddText(p+V((100-ui::CalcTextSize(name).x)/2,40),white,name);
        if (ui::BeginDragDropSource()) {
            ui::SetDragDropPayload("STUDIO_PREFAB",&i,sizeof(i));
            ui::TextUnformatted(name);
            ui::EndDragDropSource();
        }
        ui::PopID();
    }
    ui::EndDisabled();
    section("assets  /  relay07");
    std::error_code error;
    for (const auto& entry : fs::directory_iterator(root_,error)) {
        if (!entry.is_regular_file(error)) continue;
        const auto name=utf8(entry.path().filename());
        ui::BulletText("%s",name.c_str());
        ui::SameLine(250);
        ui::TextDisabled("%llu bytes",static_cast<unsigned long long>(entry.file_size(error)));
        if (entry.path().extension()==".json" && editing()) {
            ui::SameLine();
            ui::PushID(name.c_str());
            if (chip("打开") && discard()) attempt([&]{open(entry.path());});
            ui::PopID();
        }
    }
    ui::End();
}
void Editor::profiler() {
    if (!ui::Begin(panel_names[5])) {ui::End();return;}
    const auto& g=session_.game();
    ui::Text("FPS  %.1f     CPU  %.2f ms     模拟  %.3f ms     AI 规划  %zu     A* 展开  %zu",
             double(ui::GetIO().Framerate),double(cpu_ms_),double(sim_ms_),g.telemetry().plans,g.telemetry().expansions);
    ui::PlotLines("##cpu",samples_.data(),int(samples_.size()),sample_,"CPU   /   ms",0,20,{-1,59});
    record("plot");
    if (editing()) label("按 F5 运行场景后可以采集系统耗时",gold);
    if (g.profile().size()) {
        auto q=g.profile().summary(g.profile().width());
        ui::Text("最近 %zu 步    P50 %.2f us    P95 %.2f us    记录缓冲 %.1f KiB",
            g.profile().size(),q.median,q.p95,double(g.profile().bytes())/1024);
    }
    if (ui::BeginTable("##timing",5,ImGuiTableFlags_RowBg|ImGuiTableFlags_SizingStretchSame)) {
        for (auto* name:{"系统","调用次数","平均 (us)","近期 P95 (us)","峰值 (us)"}) ui::TableSetupColumn(name);
        ui::TableHeadersRow();
        std::size_t column=0;
        for (const auto& t:g.timings()) {
            ui::TableNextColumn(); ui::TextUnformatted(t.name.c_str());
            ui::TableNextColumn(); ui::Text("%llu",static_cast<unsigned long long>(t.calls));
            ui::TableNextColumn(); ui::Text("%.2f",t.calls?double(t.total.count())/1000/double(t.calls):0.0);
            ui::TableNextColumn(); ui::Text("%.2f",g.profile().summary(column++).p95);
            ui::TableNextColumn(); ui::Text("%.2f",double(t.peak.count())/1000);
        }
        ui::EndTable();
    }
    ui::End();
}
void Editor::console() {
    if (ui::Begin(panel_names[6])) {
        if (chip("清空记录")) {messages_.clear();log("控制台已清空");}
        ui::SameLine();
        ui::TextDisabled("  %zu 条记录",messages_.size());
        for (auto it=messages_.rbegin();it!=messages_.rend();++it) label(it->message.c_str(),it->color);
    }
    ui::End();
}
} // namespace studio
