#include "editor.hpp"

#include <algorithm>

namespace studio {
using namespace hue;
void theme() {
    auto& s=ui::GetStyle();
    s.WindowPadding={13,11};
    s.FramePadding={8,5};
    s.ItemSpacing={8,7};
    s.ItemInnerSpacing={6,5};
    s.ScrollbarSize=10;
    s.IndentSpacing=15;
    s.DockingSeparatorSize=3;
    s.WindowBorderSize=1;
    s.ChildBorderSize=1;
    s.WindowRounding=4;
    s.ChildRounding=5;
    s.FrameRounding=4;
    s.GrabRounding=4;
    s.TabRounding=4;
    s.PopupRounding=5;
    s.ScrollbarRounding=5;
    s.WindowMenuButtonPosition=ImGuiDir_None;
    s.WindowMinSize={160,90};
    auto& c=s.Colors;
    c[ImGuiCol_Text]=rgba(white);
    c[ImGuiCol_TextDisabled]=rgba(muted);
    c[ImGuiCol_WindowBg]=rgba(panel);
    c[ImGuiCol_ChildBg]=rgba(bg);
    c[ImGuiCol_PopupBg]=rgba(bar);
    c[ImGuiCol_TitleBg]=c[ImGuiCol_TitleBgActive]=rgba(bar);
    c[ImGuiCol_MenuBarBg]=rgba(bar);
    c[ImGuiCol_Border]=rgba(line);
    c[ImGuiCol_Separator]=rgba(line);
    c[ImGuiCol_SeparatorHovered]=c[ImGuiCol_SeparatorActive]=rgba(mint);
    c[ImGuiCol_ResizeGrip]={0,0,0,0};
    c[ImGuiCol_Tab]=c[ImGuiCol_TabDimmed]=rgba(bg);
    c[ImGuiCol_TabSelected]=c[ImGuiCol_TabDimmedSelected]=rgba(panel);
    c[ImGuiCol_TabSelectedOverline]=c[ImGuiCol_TabDimmedSelectedOverline]=rgba(mint);
    c[ImGuiCol_TabHovered]=rgba(fill_on);
    c[ImGuiCol_DockingEmptyBg]=rgba(bg);
    c[ImGuiCol_DockingPreview]=ImVec4(0.15f,0.75f,0.63f,0.6f);
    c[ImGuiCol_Header]=rgba(fill_on);
    c[ImGuiCol_HeaderHovered]=rgba(IM_COL32(44,62,78,255));
    c[ImGuiCol_HeaderActive]=rgba(fill_on);
    c[ImGuiCol_Button]=rgba(IM_COL32(40,53,70,255));
    c[ImGuiCol_ButtonHovered]=rgba(IM_COL32(52,78,95,255));
    c[ImGuiCol_ButtonActive]=rgba(fill_on);
    c[ImGuiCol_FrameBg]=rgba(bg);
    c[ImGuiCol_FrameBgHovered]=rgba(IM_COL32(34,50,66,255));
    c[ImGuiCol_FrameBgActive]=rgba(fill_on);
    c[ImGuiCol_CheckMark]=c[ImGuiCol_SliderGrab]=c[ImGuiCol_SliderGrabActive]=rgba(mint);
    c[ImGuiCol_PlotLines]=c[ImGuiCol_PlotHistogram]=rgba(mint);
    c[ImGuiCol_PlotLinesHovered]=rgba(gold);
    c[ImGuiCol_ScrollbarBg]=rgba(panel);
    c[ImGuiCol_ScrollbarGrab]=rgba(line);
}

std::string name_of(const Map& m,Selection s) {
    if (!exists(m,s)) return "未选中对象";
    switch (s.kind) {
    case Object::player: return "玩家起点";
    case Object::relay: return std::string("中继器  ")+char('A'+s.index);
    case Object::guard: return "守卫   0"+std::to_string(s.index+1);
    case Object::block: return std::string(block_names.at(std::size_t(m.blocks[s.index].kind)))+
                                   (s.index<9?"   0":"   ")+std::to_string(s.index+1);
    default: return "";
    }
}
const Drone* find_guard(const Game& game,Selection selected) {
    const Drone* result=nullptr;
    game.entities().each<Drone>([&](sentinel::Entity,const Drone& d) {
        if (selected.kind==Object::guard && selected.index+1==d.id) result=&d;
    });
    return result;
}

void section(const char* text) {
    ui::Spacing();
    ui::Separator();
    ui::Spacing();
    auto* dl=ui::GetWindowDrawList();
    const auto p=ui::GetCursorScreenPos();
    dl->AddRectFilled(p+V(0,2),p+V(3,16),mint,1);
    ui::SetCursorPosX(ui::GetCursorPosX()+11);
    ui::TextUnformatted(text);
    ui::Spacing();
}
void glyph(ImDrawList* list,V p,Object kind,Color color) {
    if (kind==Object::guard) {
        list->AddCircle(p,5,color,16,1.7f);
        list->AddCircleFilled(p,1.7f,color);
        list->AddLine(p-V(9,4),p-V(9,-4),color,2);
        list->AddLine(p+V(9,-4),p+V(9,4),color,2);
    } else if (kind==Object::relay) {
        list->AddQuad(p-V(0,8),p+V(7,0),p+V(0,8),p-V(7,0),color,1.6f);
        list->AddCircleFilled(p,2,color);
    } else if (kind==Object::player) {
        list->AddCircle(p-V(0,4),3,color,12,1.7f);
        list->AddBezierCubic(p+V(-6,7),p+V(-6,-2),p+V(6,-2),p+V(6,7),color,1.7f);
    } else {
        list->AddQuad(p-V(7,4),p-V(0,8),p+V(7,-4),p,color,1.4f);
        list->AddQuad(p-V(7,4),p+V(-7,4),p+V(0,8),p,color,1.4f);
        list->AddQuad(p+V(7,-4),p+V(7,4),p+V(0,8),p,color,1.4f);
    }
}
bool chip(const char* title,bool active,float width) {
    if (active) {
        ui::PushStyleColor(ImGuiCol_Text,mint);
        ui::PushStyleColor(ImGuiCol_Button,fill_on);
    }
    const bool result=ui::Button(title,{width,0});
    if (active) ui::PopStyleColor(2);
    return result;
}
void remember(std::unordered_map<std::string,V>& marks,const std::string& key) {
    marks[key]=(ui::GetItemRectMin()+ui::GetItemRectMax())*0.5f;
}
} // namespace studio
