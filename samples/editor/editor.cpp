#include "editor.hpp"
#include <imgui_internal.h>

#include <Windows.h>
#include <commdlg.h>
#include <GLFW/glfw3native.h>
#include <algorithm>
#include <cstdio>

namespace studio {
namespace {
using namespace hue;
constexpr int fixed=ImGuiWindowFlags_NoDecoration|ImGuiWindowFlags_NoMove|ImGuiWindowFlags_NoDocking|
                    ImGuiWindowFlags_NoSavedSettings|ImGuiWindowFlags_NoBringToFrontOnFocus;
constexpr std::array<std::uint8_t,1> white_atlas{255};
constexpr float top=59,bottom=29;
void titlebar(const char* id,V p,V size) {
    ui::SetNextWindowPos(p);
    ui::SetNextWindowSize(size);
    ui::PushStyleVar(ImGuiStyleVar_WindowMinSize,V(1,1));
    ui::PushStyleVar(ImGuiStyleVar_WindowPadding,V(0,0));
    ui::PushStyleVar(ImGuiStyleVar_WindowBorderSize,0);
    ui::PushStyleColor(ImGuiCol_WindowBg,bg);
    ui::Begin(id,nullptr,fixed);
    ui::PopStyleColor();
    ui::PopStyleVar(3);
}
void logo(ImDrawList* dl,V p) {
    const std::array<V,6> points{V(0,7),V(14,0),V(28,7),V(1,7),V(27,21),V(14,28)};
    dl->AddLine(p+points[0],p+points[1],mint,5);
    dl->AddLine(p+points[1],p+points[2],mint,5);
    dl->AddLine(p+points[3],p+points[4],mint,5);
    dl->AddLine(p+points[4],p+points[5],mint,5);
    dl->AddLine(p+points[5],p+V(0,21),mint,5);
}

bool control(const char* title,int icon,bool on=false) {
    ui::PushID(icon);
    const float w=icon==0?83.0f:39.0f;
    const auto p=ui::GetCursorScreenPos();
    const bool hit=ui::InvisibleButton("control",{w,33});
    const bool hover=ui::IsItemHovered();
    const bool disabled=(ui::GetItemFlags()&ImGuiItemFlags_Disabled)!=0;
    const Color fg=disabled?line:(on?bg:(icon==3?red:white));
    auto* dl=ui::GetWindowDrawList();
    dl->AddRectFilled(p,p+V(w,33),on?(hover?white:mint):(hover?line:bar),5);
    const auto c=p+V(icon==0?19.0f:19.5f,16.5f);
    if (icon==0) {
        dl->AddTriangleFilled(c+V(-4,-7),c+V(7,0),c+V(-4,7),fg);
        dl->AddText(p+V(34,7),fg,title);
    } else if (icon==1) {
        for (float x : {-4.0f,4.0f}) dl->AddLine(c+V(x,-7),c+V(x,7),fg,4);
    } else if (icon==2) {
        dl->AddTriangleFilled(c+V(-6,-6),c+V(3,0),c+V(-6,6),fg);
        dl->AddLine(c+V(6,-7),c+V(6,7),fg,2.8f);
    } else dl->AddRectFilled(c-V(6,6),c+V(6,6),fg,1);
    if (hover) ui::SetTooltip("%s",title);
    ui::PopID();
    return hit;
}
} // namespace

Editor::Editor(GLFWwindow* win,const fs::path& assets,bool interactive)
    : win_(win),root_(assets),source_(assets),session_(Document{source_.game().map()}),
      radio_(interactive),renderer_(1,white_atlas) {
    log("中继站 07 已载入  /  双击层级对象聚焦，F4 进入 AI 演练");
}
void Editor::record(const char* key) { remember(marks_,key); }
void Editor::log(std::string message,Color tint) {
    if (tint==red) ++errors_;
    if (!messages_.empty() && messages_.back().message==message) return;
    if (messages_.size()>=100) messages_.pop_front();
    messages_.push_back({std::move(message),tint});
}
void Editor::choose(Selection s) { selection_=s; node_=0; placement_=-1; }
void Editor::start_gesture() {
    if (ui::IsItemActivated() || !property_gesture_) property_gesture_=gesture();
}
void Editor::change(const char* name,const std::function<void(Document&)>& edit,std::uint64_t token) {
    if (attempt([&]{session_.change(name,edit,token);})) log(name);
}
void Editor::history(bool forward) {
    if (forward?!session_.can_redo():!session_.can_undo()) return;
    const auto caption=forward?session_.redo_label():session_.undo_label();
    if (forward) session_.redo(); else session_.undo();
    drag_.reset();
    link_=drag_node_=node_=0;
    if (!exists(session_.document().map,selection_)) choose({});
    log((forward?"重做  /  ":"撤销  /  ")+caption);
}
void Editor::remove() {
    if (!editing()) return;
    if (node_>1) {
        change("删除节点",[&](Document& d){d.graph.erase(node_);});
        node_=0;
    } else if (!node_ && (selection_.kind==Object::guard || selection_.kind==Object::block)) {
        change("删除对象",[&](Document& d){erase_object(d.map,selection_);});
        choose({});
    }
}
void Editor::add(int prototype,Vec point) {
    Selection added;
    if (attempt([&]{
        session_.change("创建对象",[&](Document& d) {
            added=prototype==0?insert_guard(d.map,point):insert_block(d.map,point,Kind(prototype-1));
        });
    })) {
        choose(added);
        log("已创建  /  "+name_of(session_.document().map,added));
    }
}
void Editor::finish() {
    radio_.reset();
    session_.stop();
    log("模拟已停止，已还原编辑场景");
}
void Editor::play(bool exercise) {
    if (attempt([&]{session_.play(exercise);})) {
        radio_.reset();
        if (exercise) show_tab(3);
        placement_=-1;
        node_=drag_node_=link_=0;
        drag_.reset();
        if (!session_.document().map.flights.empty() && selection_.kind!=Object::guard) choose({Object::guard,0});
        log(exercise?"AI 演练中  /  半速播放，移动即可接管":"模拟运行中  /  WASD 移动，E 激活，Q 投饵，Shift 冲刺");
    }
}
void Editor::partner(bool demo) {
    bool launch=editing();
    if (launch) play(false);
    auto* game=session_.simulation();
    if (!game) return;
    show_tab(7);
    choose({});
    if (launch && demo) radio_.talk.order(*game,Goal::all);
    log("青羽通讯  /  选择任务或输入中文，对话建议需确认。空格暂停，N 单步。");
}

void Editor::example_frame() {
    play(true);
    if (editing()) return;
    for (int i=0;i<128;++i) session_.step();
    if (session_.document().map.flights.size()>=3) choose({Object::guard,2});
    log("演练已暂停在第 128 步  /  N 单步，空格继续，Esc 返回编辑");
}
bool Editor::discard_script() {
    return !scripts_ || !scripts_->modified() || MessageBoxW(glfwGetWin32Window(win_),
        L"工作台中有尚未写入关卡的修改。确定放弃这些修改吗？",L"Sentinel Studio",MB_YESNO|MB_DEFBUTTON2|MB_ICONWARNING)==IDYES;
}
bool Editor::discard() {
    if (!discard_script()) return false;
    return !session_.dirty() || MessageBoxW(glfwGetWin32Window(win_),
        L"当前场景有尚未保存的修改。确定放弃这些修改吗？",L"Sentinel Studio",MB_YESNO|MB_DEFBUTTON2|MB_ICONWARNING)==IDYES;
}
void Editor::open(const fs::path& path) {
    session_.open(path);
    choose(session_.document().map.flights.empty()?Selection{Object::player,0}:Selection{Object::guard,0});
    zoom_=graph_zoom_=1;
    graph_pan_=pan_={};
    log("已打开  /  "+utf8(path.filename()));
}
void Editor::file(bool save,bool as) {
    if (!editing()) return;
    fs::path path=session_.path();
    if (!save || as || path.empty()) {
        std::array<wchar_t,32768> name{};
        if (save) wcscpy_s(name.data(),name.size(),L"relay07.json");
        const auto folder=(path.empty()?root_:path.parent_path()).wstring();
        OPENFILENAMEW dialog{};
        dialog.lStructSize=sizeof(dialog);
        dialog.hwndOwner=glfwGetWin32Window(win_);
        dialog.lpstrInitialDir=folder.c_str();
        dialog.lpstrFile=name.data();
        dialog.nMaxFile=DWORD(name.size());
        dialog.lpstrFilter=L"Sentinel 场景 (*.json)\0*.json\0\0";
        dialog.lpstrDefExt=L"json";
        dialog.Flags=OFN_PATHMUSTEXIST|OFN_NOCHANGEDIR|(save?OFN_OVERWRITEPROMPT:OFN_FILEMUSTEXIST);
        if (!(save?GetSaveFileNameW(&dialog):GetOpenFileNameW(&dialog))) return;
        path=name.data();
    }
    if (save) {
        if (attempt([&]{session_.save(path);})) log("已保存  /  "+utf8(path.filename()));
    } else if (discard()) attempt([&]{open(path);});
}

void Editor::scripts() {
    if (!scripts_ && editing()) attempt([&]{scripts_=std::make_unique<ScriptLab>(session_.document(),root_);});
}
void Editor::laboratory() {
    if (!lab_) attempt([&]{lab_=std::make_unique<TrafficLab>(session_.document().map);});
}

void Editor::keys() {
    auto& io=ui::GetIO();
    if (io.WantTextInput || ui::IsPopupOpen(nullptr,ImGuiPopupFlags_AnyPopupId)) return;
    const auto key=[](ImGuiKey k){return ui::IsKeyPressed(k,false);};
    if (io.KeyCtrl) {
        if (key(ImGuiKey_Z)) history(io.KeyShift);
        if (key(ImGuiKey_Y)) history(true);
        if (key(ImGuiKey_S)) file(true,io.KeyShift);
        if (key(ImGuiKey_O)) file(false);
        if (key(ImGuiKey_1)) show_tab(3);
        if (key(ImGuiKey_2)) show_tab(4);
        if (key(ImGuiKey_3)) show_tab(5);
        if (key(ImGuiKey_4)) show_tab(6);
        if (key(ImGuiKey_5)) show_tab(7);
        return;
    }
    if (key(ImGuiKey_Escape)) {
        if (!editing()) finish();
        else { placement_=-1; node_=drag_node_=link_=0; drag_.reset(); }
    }
    if (editing()) {
        if (key(ImGuiKey_Delete)) remove();
        if (key(ImGuiKey_W)) tool_=0;
        if (key(ImGuiKey_E)) tool_=1;
        if (key(ImGuiKey_R)) tool_=2;
        if (key(ImGuiKey_F4)) play(true);
        if (key(ImGuiKey_F7)) scripts();
        if (key(ImGuiKey_F8)) example_frame();
    }
    if (key(ImGuiKey_F9)) partner();
    if (key(ImGuiKey_F10)) laboratory();
    if (key(ImGuiKey_F5)) { if (editing()) play(false); else finish(); }
    if (key(ImGuiKey_Space)) session_.pause();
    if (key(ImGuiKey_N)) attempt([&]{session_.step();});
}

void Editor::dock() {
    const auto view_size=ui::GetIO().DisplaySize;
    const auto sz=V(view_size.x,view_size.y-top-bottom);
    titlebar("##workspace",{0,top},sz);
    const auto id=ui::GetID("sentinel.dock");
    if (reset_dock_) {
        reset_dock_=false;
        ui::DockBuilderRemoveNode(id);
        ui::DockBuilderAddNode(id,ImGuiDockNodeFlags_DockSpace);
        ui::DockBuilderSetNodeSize(id,sz);
        auto center=id;
        const float left_w=std::clamp(sz.x*0.152f,202.0f,280.0f);
        const float right_w=std::clamp(sz.x*0.192f,277.0f,355.0f);
        const auto left=ui::DockBuilderSplitNode(center,ImGuiDir_Left,left_w/sz.x,nullptr,&center);
        const auto right=ui::DockBuilderSplitNode(center,ImGuiDir_Right,right_w/(sz.x-left_w),nullptr,&center);
        const auto bottom_dock=ui::DockBuilderSplitNode(center,ImGuiDir_Down,0.365f,nullptr,&center);
        ui::DockBuilderDockWindow(panel_names[0],left);
        ui::DockBuilderDockWindow(panel_names[1],center);
        ui::DockBuilderDockWindow(panel_names[2],right);
        for (int i=3;i<8;++i) ui::DockBuilderDockWindow(panel_names[i],bottom_dock);
        ui::DockBuilderFinish(id);
    }
    ui::DockSpace(id,{0,0},ImGuiDockNodeFlags_NoWindowMenuButton);
    ui::End();
}

void Editor::toolbar() {
    const auto w=ui::GetIO().DisplaySize.x;
    titlebar("##toolbar",{},V(w,top));
    auto* dl=ui::GetWindowDrawList();
    logo(dl,{19,15});
    dl->AddText(ui::GetFont(),20,{61,17},white,"SENTINEL");
    dl->AddText({170,20},muted,"STUDIO");
    dl->AddLine({244,14},{244,44},line);
    ui::SetCursorPos({261,15});
    if (ui::Button("场景")) ui::OpenPopup("scene");
    if (ui::BeginPopup("scene")) {
        if (ui::MenuItem("打开场景","Ctrl+O",false,editing())) file(false);
        if (ui::MenuItem("保存","Ctrl+S",false,editing())) file(true);
        if (ui::MenuItem("另存为","Ctrl+Shift+S",false,editing())) file(true,true);
        if (ui::MenuItem("还原示例关卡",nullptr,false,editing()) && discard()) {
            session_.reset(Document{source_.game().map()});
            choose({Object::guard,0});
            log("已还原默认关卡");
        }
        ui::Separator();
        for (int i=3;i<8;++i) {
            const auto hotkey="Ctrl+"+std::to_string(i-2);
            if (ui::MenuItem(panel_names[i],hotkey.c_str())) show_tab(i);
        }
        ui::Separator();
        if (ui::MenuItem("重置窗口布局")) reset_dock_=true;
        if (ui::MenuItem("群体导航实验室","F10")) laboratory();
        if (ui::MenuItem("Lua 玩法工作台","F7",false,editing())) scripts();
        if (ui::MenuItem("移除关卡脚本",nullptr,false,editing() && session_.document().script.has_value()))
            change("移除 Lua 脚本",[](Document& doc){doc.script.reset();});
        ui::EndPopup();
    }
    ui::SameLine();
    ui::BeginDisabled(!session_.can_undo());
    if (ui::Button("撤销")) history(false);
    record("undo");
    ui::EndDisabled();
    ui::SameLine();
    ui::BeginDisabled(!session_.can_redo());
    if (ui::Button("重做")) history(true);
    ui::EndDisabled();

    ui::SetCursorPos({std::max(449.0f,w*0.5f-156),13});
    ui::BeginDisabled(!editing());
    if (control("运行",0,true)) play(false);
    record("play");
    ui::EndDisabled();
    ui::SameLine();
    ui::BeginDisabled(editing());
    if (control("暂停或继续  Space",1,session_.mode()==Mode::paused)) session_.pause();
    record("pause");
    ui::EndDisabled();
    ui::SameLine();
    if (control("单步  N",2)) attempt([&]{session_.step();});
    record("step");
    ui::SameLine();
    ui::BeginDisabled(editing());
    if (control("停止  Esc",3)) finish();
    record("stop");
    ui::EndDisabled();
    ui::SameLine(0,15);
    ui::SetCursorPosY(15);
    ui::BeginDisabled(!editing());
    if (chip("AI 演练  F4")) play(true);
    record("drill");
    ui::SameLine();
    ui::SetCursorPosY(15);
    if (chip("样例帧  F8")) example_frame();
    record("sample");
    if (ui::IsItemHovered()) ui::SetTooltip("从头模拟 128 步，暂停并选中 3 号守卫");
    ui::EndDisabled();

    ui::SameLine();
    ui::SetCursorPosY(15);
    if (chip("青羽  F9",session_.game().partner().active)) partner();
    record("partner");
    if (ui::IsItemHovered()) ui::SetTooltip("打开青羽通讯。在编辑模式下会运行全站维修演示。");
    if (w>1175) {
        ui::SameLine();
        ui::SetCursorPosY(15);
        if (chip("群体导航  F10",true)) laboratory();
        record("laboratory");
    }
    if (w>1350) {
        ui::SameLine();
        ui::SetCursorPosY(15);
        ui::BeginDisabled(!editing());
        if (chip("Lua  F7",session_.document().script.has_value())) scripts();
        record("scripts");
        ui::EndDisabled();
    }

    auto name=session_.path().empty()?std::string("中继站 07"):utf8(session_.path().filename());
    if (session_.dirty()) name+="  *";
    const auto n=ui::CalcTextSize(name.c_str());
    const float left=ui::GetItemRectMax().x+12;
    dl->PushClipRect({left,0},{w-105,top},true);
    dl->AddText({std::max(left,w-109-n.x),20},session_.dirty()?gold:muted,name.c_str());
    dl->PopClipRect();
    ui::SetCursorPos({w-91,15});
    ui::BeginDisabled(!editing());
    if (chip("保存",true,72)) file(true);
    ui::EndDisabled();
    ui::End();
}

void Editor::status() {
    const auto sz=ui::GetIO().DisplaySize;
    titlebar("##footer",{0,sz.y-bottom},{sz.x,bottom});
    auto* d=ui::GetWindowDrawList();
    const float y=sz.y-bottom+5;
    const auto& m=messages_.back();
    d->AddCircleFilled({17,y+9},4,m.color);
    d->PushClipRect({28,y-1},{sz.x-456,sz.y},true);
    d->AddText({30,y},m.color==red?red:muted,m.message.c_str());
    d->PopClipRect();
    char summary[220]{};
    std::snprintf(summary,sizeof(summary),"%.0f FPS      %.2f ms CPU      %u 实例      %u Draws      GL 3.3",
                  double(ui::GetIO().Framerate),double(cpu_ms_),counters_.instances,counters_.calls);
    d->AddText({sz.x-ui::CalcTextSize(summary).x-17,y},muted,summary);
    ui::End();
}

void Editor::frame(std::chrono::nanoseconds dt) {
    using Clock=std::chrono::steady_clock;
    const auto start=Clock::now();
    marks_.clear();
    if (scripts_) {
        dock();
        if (!scripts_->frame(*this,dt)) scripts_.reset();
        return;
    }
    if (lab_) {
        dock();
        if (!lab_->frame(*this,dt)) lab_.reset();
        return;
    }
    keys();
    Input input;
    if (!ui::GetIO().WantTextInput && !ui::GetIO().KeyCtrl) {
        const auto down=[](ImGuiKey a,ImGuiKey b){return float(ui::IsKeyDown(a)||ui::IsKeyDown(b));};
        input.movement={down(ImGuiKey_D,ImGuiKey_RightArrow)-down(ImGuiKey_A,ImGuiKey_LeftArrow),
                        down(ImGuiKey_S,ImGuiKey_DownArrow)-down(ImGuiKey_W,ImGuiKey_UpArrow)};
        input.lure=ui::IsKeyPressed(ImGuiKey_Q,false);
        input.dash=ui::IsKeyPressed(ImGuiKey_LeftShift,false);
        input.interact=ui::IsKeyPressed(ImGuiKey_E,false);
    }
    const auto t=Clock::now();
    session_.advance(session_.game().drill()?dt/2:dt,input);
    if (auto* game=session_.simulation()) radio_.talk.update(*game);
    sim_ms_=std::chrono::duration<float,std::milli>(Clock::now()-t).count();
    dock();
    toolbar();
    if (focus_) {
        ui::SetWindowFocus(panel_names.at(std::size_t(focus_)));
        focus_=0;
    }
    hierarchy();
    view();
    graph();
    inspector();
    assets();
    profiler();
    console();
    if (ui::Begin(panel_names[7])) {
        if (auto* game=session_.simulation()) {
            radio_.draw(*game);
            marks_["message"]={radio_.entry_point[0],radio_.entry_point[1]};
            if (radio_.talk.pending()) marks_["confirm"]={radio_.confirm_point[0],radio_.confirm_point[1]};
        }
        else {
            section("青羽  /  中继站维修无人机");
            label("输入中文或使用快捷指令，观察供电、路径和电量如何影响任务顺序。");
            if (chip("启动通讯  F5",true)) play(false);
            ui::SameLine();
            if (chip("全站维修演示  F9")) partner();
        }
    }
    ui::End();
    status();
    cpu_ms_=std::chrono::duration<float,std::milli>(Clock::now()-start).count();
    samples_[sample_]=cpu_ms_;
    sample_=(sample_+1)%int(samples_.size());
}
} // namespace studio
