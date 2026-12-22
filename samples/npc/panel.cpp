#include "panel.hpp"
#include <imgui.h>
#include <cstdio>

namespace relay::npc {
namespace {
namespace ui=ImGui;
using V=ImVec2;
using Color=ImU32;
constexpr Color mint=IM_COL32(78,232,194,255), gold=IM_COL32(255,198,99,255),
    ice=IM_COL32(133,196,255,255), white=IM_COL32(231,240,250,255), muted=IM_COL32(146,166,190,255),
    border=IM_COL32(52,70,92,255), dark=IM_COL32(15,22,33,255);
void label(Color color,const char* text) { ui::TextColored(ui::ColorConvertU32ToFloat4(color),"%s",text); }
bool key(const char* title,bool primary=false,float width=0) {
    ui::PushStyleColor(ImGuiCol_Button,primary?mint:IM_COL32(37,50,69,255));
    ui::PushStyleColor(ImGuiCol_ButtonHovered,primary?IM_COL32(130,255,222,255):IM_COL32(52,75,97,255));
    ui::PushStyleColor(ImGuiCol_Text,primary?dark:white);
    bool pressed=ui::Button(title,{width,28});
    ui::PopStyleColor(3);
    return pressed;
}
void avatar() {
    auto* dl=ui::GetWindowDrawList();
    const V c=ui::GetCursorScreenPos()+V(17,14);
    dl->AddRectFilled(c-V(11,9),c+V(11,9),mint,7);
    for (float s:{1.f,-1.f}) dl->AddCircleFilled(c+V(s*14,0),3,mint,10);
    dl->AddRectFilled(c-V(8,4),c+V(8,4),dark,3);
    for (float s:{1.f,-1.f}) dl->AddCircleFilled(c+V(s*4,0),1.7f,mint,10);
    ui::Dummy({34,28});
}
}

Panel::Panel(bool interactive):talk(interactive?ai::application_dir()/"userdata"/"qingyu.json":fs::path{},
                                    ai::local_model()) {}
void Panel::reset() {
    input_.fill(0);
    erase_=false;
    talk.reset();
}
void Panel::ledger(const Game& game) {
    const auto& mem=talk.memory();
    const auto name="记忆 "+std::to_string(mem.notes().size())+"###notes";
    if (key(name.c_str())) { erase_=false; ui::OpenPopup("notes_list"); }
    ui::SetNextWindowSize({360,0});
    ui::SetNextWindowSizeConstraints({320,80},{420,370});
    if (ui::BeginPopup("notes_list")) {
        label(mint,"青羽  /  长期记忆");
        ui::TextDisabled("%s",mem.persistent()?"本机  ·  userdata/qingyu.json":"临时演示  ·  本次不会写入磁盘");
        if (!mem.healthy()) label(gold,"存储不可用，原文件已保留。");
        ui::Separator();
        if (mem.notes().empty()) ui::TextWrapped("输入「记住 叫我北辰」保存称呼。");
        for (auto it=mem.notes().rbegin();it!=mem.notes().rend();++it) {
            label(it->tag=="mission"?muted:ice,it->tag=="mission"?"行动":it->tag=="name"?"称呼":"备忘");
            ui::SameLine();
            ui::TextWrapped("%s",it->text.c_str());
        }
        ui::Separator();
        if (!erase_) { if (key("清空本机记忆")) erase_=true; }
        else {
            if (key("确认清空")) { talk.clear(game); ui::CloseCurrentPopup(); }
            ui::SameLine();
            if (key("保留")) erase_=false;
        }
        ui::EndPopup();
    }
}

void Panel::plan(const Partner& bot) {
    const float width=ui::GetContentRegionAvail().x;
    const V p=ui::GetCursorScreenPos();
    auto* dl=ui::GetWindowDrawList();
    dl->AddText(p+V(2,3),white,"任务规划");
    dl->AddText(p+V(width-112,3),muted,"电量");
    for (int i=0;i<2;++i) {
        const auto pos=p+V(width-70+i*34.f,6);
        dl->AddRectFilled(pos,pos+V(29,11),i<bot.energy?mint:border,2);
    }
    char buf[120]{};
    const auto& actions=bot.plan.actions;
    const auto y=p.y+31;
    if (actions.empty()) {
        dl->AddRectFilled({p.x,y},{p.x+width,y+68},dark,5);
        dl->AddText({p.x+14,y+12},bot.phase==Phase::blocked?gold:mint,
            bot.phase==Phase::blocked?"目标不可达":bot.phase==Phase::done?"已满足目标":"等待指令");
        dl->AddText({p.x+14,y+38},muted,"每站耗电 1 格，基地可补能");
        ui::Dummy({width,105});
        return;
    }
    const float row=std::clamp((ui::GetContentRegionAvail().y-69)/float(actions.size()),27.f,42.f);
    for (std::size_t i=0;i<actions.size();++i) {
        const bool finished=i<bot.current;
        const bool active=i==bot.current;
        const auto top=y+float(i)*row;
        const auto mid=top+row*0.5f;
        const auto tint=finished?mint:active?gold:muted;
        if (active) dl->AddRectFilled({p.x,top+1},{p.x+width,top+row-1},IM_COL32(65,55,43,255),4);
        if (i+1<actions.size()) dl->AddLine({p.x+16,mid},{p.x+16,mid+row},finished?mint:border,2);
        dl->AddCircleFilled({p.x+16,mid},6,tint,16);
        if (!finished) dl->AddCircleFilled({p.x+16,mid},3,dark,16);
        dl->AddText({p.x+35,mid-9},tint,jobs.at(actions[i]).data());
        const char* state=finished?"已完成":active?phases.at(unsigned(bot.phase)).data():"等待";
        dl->AddText({p.x+width-13-ui::CalcTextSize(state).x,mid-9},tint,state);
        if (active && bot.phase==Phase::work)
            dl->AddRectFilled({p.x,top+row-3},{p.x+width*float(bot.elapsed)/float(bot.duration()),top+row-1},gold);
    }
    std::snprintf(buf,sizeof buf,"GOAP   %zu 状态   /   预计 %.1f 秒",bot.plan.expanded,double(bot.plan.cost)/60);
    auto end=31+row*float(actions.size());
    dl->AddText(p+V(2,end+9),muted,buf);
    ui::Dummy({width,end+31});
}

void Panel::radio(Game& game) {
    const auto width=ui::GetContentRegionAvail().x;
    avatar();
    ui::SameLine();
    ui::AlignTextToFramePadding();
    label(mint,"青羽");
    ui::SameLine();
    const char* mode=talk.model()?"Qwen 0.5B":"离线指令";
    ui::BeginDisabled(!talk.available());
    if (key(mode)) talk.model(!talk.model());
    ui::EndDisabled();
    if (ui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
        ui::SetTooltip("%s",talk.available()?"切换本机推理和离线指令":"未检测到本地模型包或 CPU 不支持 AVX2");
    if (talk.latency() && width>330) {
        ui::SameLine();
        ui::TextDisabled("%lld ms",talk.latency());
    }
    ui::SameLine(width-74);
    ledger(game);
    const bool offer=talk.pending().has_value();
    const auto room=std::max(50.f,ui::GetContentRegionAvail().y-(offer?112.f:77.f));
    ui::PushStyleColor(ImGuiCol_ChildBg,dark);
    ui::BeginChild("feed",{0,room},ImGuiChildFlags_AlwaysUseWindowPadding);
    constexpr std::array labels{"玩家","系统","模型","指令"};
    constexpr std::array colors{ice,muted,mint,gold};
    for (const auto& line:talk.history()) {
        label(colors.at(unsigned(line.source)),labels.at(unsigned(line.source)));
        ui::SameLine(54);
        ui::TextWrapped("%s",line.text.c_str());
    }
    if (talk.busy()) label(mint,"青羽正在思考…");
    if (!talk.memory().healthy()) label(gold,"记忆文件异常，已暂停写入。");
    if (seen_!=talk.revision()) {
        if (ui::GetCursorPosY()>room) ui::SetScrollHereY(1);
        seen_=talk.revision();
    }
    ui::EndChild();
    ui::PopStyleColor();
    if (offer) {
        auto title="确认执行  /  "+std::string(goals.at(static_cast<unsigned>(*talk.pending())));
        if (key(title.c_str(),true)) talk.confirm(game);
        auto point=(ui::GetItemRectMin()+ui::GetItemRectMax())*0.5f;
        confirm_point={point.x,point.y};
        ui::SameLine();
        if (key("取消")) talk.cancel();
    }
    constexpr std::array shortcuts{"全站","A","B","C","返航","停止"};
    constexpr std::array targets{Goal::all,Goal::a,Goal::b,Goal::c,Goal::dock,Goal::hold};
    const float unit=(width-5*ui::GetStyle().ItemSpacing.x)/9;
    for (int i=0;i<6;++i) {
        if (i) ui::SameLine();
        if (key(i==0 && width>=475?"恢复全站":shortcuts[i],i==0,unit*(i==0 || i>=4?2.f:1.f)))
            talk.order(game,targets[i]);
    }
    ui::SetNextItemWidth(width-70);
    ui::BeginDisabled(talk.busy());
    const bool enter=ui::InputTextWithHint("##message","试试「修复 B」或「记住 叫我北辰」",
        input_.data(),input_.size(),ImGuiInputTextFlags_EnterReturnsTrue);
    auto point=(ui::GetItemRectMin()+ui::GetItemRectMax())*0.5f;
    entry_point={point.x,point.y};
    ui::EndDisabled();
    ui::SameLine();
    if (talk.busy()) { if (key("取消",false,60)) talk.cancel(); }
    else if (key("发送",false,60) || enter) {
        talk.ask(game,input_.data());
        input_.fill(0);
    }
}
void Panel::draw(Game& game,bool vertical) {
    ui::PushStyleVar(ImGuiStyleVar_ItemSpacing,{7,7});
    ui::PushStyleVar(ImGuiStyleVar_FramePadding,{7,5});
    ui::PushStyleVar(ImGuiStyleVar_FrameRounding,4);
    const auto room=ui::GetContentRegionAvail();
    const bool stack=vertical || room.x<640;
    if (stack) {
        if (room.y<480 && !vertical) {
            if (ui::CollapsingHeader("任务规划")) plan(game.partner());
            radio(game);
        } else {
            const float h=std::max(213.f,room.y-std::clamp(room.y*0.39f,182.f,257.f));
            ui::BeginChild("radio",{0,h});
            radio(game);
            ui::EndChild();
            ui::Separator();
            plan(game.partner());
        }
    } else {
        const float w=std::clamp(room.x*0.34f,252.f,440.f);
        ui::BeginChild("radio",{room.x-w-25,0});
        radio(game);
        ui::EndChild();
        ui::SameLine(0,22);
        ui::BeginChild("plan",{0,0});
        plan(game.partner());
        ui::EndChild();
    }
    ui::PopStyleVar(3);
}
} // namespace relay::npc
