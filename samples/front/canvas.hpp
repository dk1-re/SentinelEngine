#pragma once
#include <imgui.h>
#include <algorithm>
#include <array>
#include <cstdint>
#include <string>

namespace front::overlay {
namespace ui=ImGui;
using Point=ImVec2;
using Color=ImU32;
constexpr Color carbon=IM_COL32(10,19,30,248),panel=IM_COL32(15,29,44,243),soft=IM_COL32(157,185,204,255),
    chalk=IM_COL32(236,246,255,255),line=IM_COL32(56,78,97,240),mint=IM_COL32(68,247,222,255),
    amber=IM_COL32(255,178,71,255),burn=IM_COL32(255,96,72,255),ice=IM_COL32(107,195,255,255);
struct Canvas {
    ImFont* font;
    ImDrawList* list=ui::GetForegroundDrawList();
    Point size=ui::GetIO().DisplaySize;
    float scale=std::min(size.x/1600.f,size.y/1000.f);
    float w=size.x/scale,h=size.y/scale;
    void rect(float x,float y,float width,float height,Color c,float round=0) {
        list->AddRectFilled(Point(x,y)*scale,Point(x+width,y+height)*scale,c,round*scale);
    }
    void rule(float x,float y,float x2,float y2,Color color,float width=1) {
        list->AddLine(Point(x,y)*scale,Point(x2,y2)*scale,color,width*scale);
    }
    void text(float x,float y,float px,Color c,const std::string& label,float anchor=0,bool big=false) {
        auto* use=big?font:ui::GetFont();
        auto advance=use->CalcTextSizeA(px*scale,1e6f,0,label.c_str()).x;
        list->AddText(use,px*scale,{x*scale-advance*anchor,y*scale},c,label.c_str());
    }
    bool hot(float x,float y,float width,float height) const {
        return ui::IsMouseHoveringRect(Point(x,y)*scale,Point(x+width,y+height)*scale,false);
    }
    bool button(float x,float y,float width,float height,const std::string& name,const char* keyname,bool major) {
        bool hover=hot(x,y,width,height);
        rect(x,y,width,height,major?(hover?chalk:mint):(hover?line:IM_COL32(37,54,73,252)),6);
        const auto foreground=major?carbon:chalk;
        text(x+23,y+height*.5f-15,24,foreground,name);
        text(x+width-26,y+height*.5f-12,18,major?carbon:soft,keyname,1);
        if (hover) ui::SetMouseCursor(ImGuiMouseCursor_Hand);
        return hover && ui::IsMouseClicked(0);
    }
    void logo(float x,float y) {
        for(float d:{0.f,13.f}) {
            rule(x,y+d+9,x+17,y+d,mint,5);
            rule(x+17,y+d,x+34,y+d+9,mint,5);
        }
        rule(x,y+22,x+17,y+31,mint,5);
        rule(x+17,y+31,x+34,y+22,mint,5);
    }
    void bar(float x,float y,float width,float value,Color c,float depth=7) {
        rect(x,y,width,depth,line,2);
        rect(x,y,width*std::clamp(value,0.f,1.f),depth,c,2);
    }
};
} // namespace front::overlay
