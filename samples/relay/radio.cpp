#include "radio.hpp"
#include <Windows.h>
#include <imgui.h>
#include <imgui_impl_glfw.h>
#include <imgui_impl_opengl3.h>

namespace relay {
namespace ui=ImGui;
Radio::Radio(GLFWwindow* window,bool interactive):panel(interactive) {
    IMGUI_CHECKVERSION();
    ui::CreateContext();
    auto& io=ui::GetIO();
    io.IniFilename=nullptr;
    io.LogFilename=nullptr;
    io.ConfigInputTrickleEventQueue=false;
    std::array<wchar_t,MAX_PATH> windows{};
    GetWindowsDirectoryW(windows.data(),UINT(windows.size()));
    const auto fonts=std::filesystem::path(windows.data())/"Fonts";
    ImFontConfig cfg;
    cfg.OversampleH=cfg.OversampleV=1;
    cfg.RasterizerMultiply=1.2f;
    io.Fonts->TexDesiredWidth=4096;
    for (const char* file:{"msyh.ttc","Deng.ttf","simhei.ttf","simsun.ttc"}) {
        if (!std::filesystem::exists(fonts/file)) continue;
        auto path=(fonts/file).u8string();
        if (io.Fonts->AddFontFromFileTTF(reinterpret_cast<const char*>(path.c_str()),17,&cfg,
                                         io.Fonts->GetGlyphRangesChineseFull())) break;
    }
    if (io.Fonts->Fonts.empty()) throw std::runtime_error("No Simplified Chinese system font");
    auto& style=ui::GetStyle();
    style.WindowPadding={16,14};
    style.WindowRounding=8;
    style.ChildRounding=5;
    style.ScrollbarSize=9;
    style.Colors[ImGuiCol_WindowBg]={0.081f,0.112f,0.16f,1};
    style.Colors[ImGuiCol_Border]={0.20f,0.31f,0.40f,1};
    style.Colors[ImGuiCol_FrameBg]={0.05f,0.075f,0.12f,1};
    style.Colors[ImGuiCol_TextDisabled]={0.55f,0.66f,0.76f,1};
    if (!ImGui_ImplGlfw_InitForOpenGL(window,true) || !ImGui_ImplOpenGL3_Init("#version 330 core"))
        throw std::runtime_error("Cannot initialize radio panel");
}
Radio::~Radio() {
    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplGlfw_Shutdown();
    ui::DestroyContext();
}
float Radio::begin(Game& game,int width) {
    panel.talk.update(game);
    ImGui_ImplOpenGL3_NewFrame();
    ImGui_ImplGlfw_NewFrame();
    ui::NewFrame();
    width_=std::clamp(float(width)*0.29f,374.f,460.f);
    return visible?(width_+20)/float(width):0.f;
}
void Radio::finish(Game& game,bool& paused) {
    if (visible) {
        const auto sz=ui::GetIO().DisplaySize;
        const auto margin=std::min(sz.x/1600.f,sz.y/1000.f)*82+10;
        ui::SetNextWindowPos({sz.x-width_-12,margin});
        ui::SetNextWindowSize({width_,sz.y-2*margin});
        if (ui::Begin("##qingyu",nullptr,ImGuiWindowFlags_NoDecoration|ImGuiWindowFlags_NoMove|
                      ImGuiWindowFlags_NoSavedSettings|ImGuiWindowFlags_AlwaysVerticalScrollbar)) {
            ui::AlignTextToFramePadding();
            ui::TextColored({0.50f,0.79f,0.99f,1},"维修频道   /   07");
            ui::SameLine(width_-193);
            if (ui::Button(paused?"继续":"暂停")) paused=!paused;
            ui::SameLine();
            if (ui::Button("关闭  F9")) visible=false;
            ui::Separator();
            panel.draw(game,true);
        }
        ui::End();
    }
    ui::Render();
    ImGui_ImplOpenGL3_RenderDrawData(ui::GetDrawData());
}
} // namespace relay
