#include "editor.hpp"

#include <imgui_impl_glfw.h>
#include <imgui_impl_opengl3.h>
#include <stb_image_write.h>
#include <Windows.h>
#include <shellapi.h>

#include <algorithm>
#include <fstream>
#include <random>
#include <sstream>

namespace studio {
namespace {
using Clock=std::chrono::steady_clock;
using namespace std::chrono_literals;

fs::path assets_folder() {
    std::wstring buffer(32768,0);
    const auto count=GetModuleFileNameW(nullptr,buffer.data(),DWORD(buffer.size()));
    if (!count || count==buffer.size()) throw std::runtime_error("cannot locate editor");
    buffer.resize(count);
    const auto base=fs::path(buffer).parent_path();
    for (const auto& dir:{base,base.parent_path()}) {
        const auto assets=dir/"assets"/"relay07";
        if (fs::exists(assets/"sector.map")) return assets;
    }
    throw std::runtime_error("assets/relay07 missing");
}

struct Window {
    GLFWwindow* handle{};
    std::string font_path;
    explicit Window(bool hidden) {
        if (!glfwInit()) throw std::runtime_error("GLFW initialization failed");
        glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR,3);
        glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR,3);
        glfwWindowHint(GLFW_OPENGL_PROFILE,GLFW_OPENGL_CORE_PROFILE);
        glfwWindowHint(GLFW_VISIBLE,GLFW_FALSE);
        int w=1680,h=1050,x=0,y=0;
        if (!hidden) {
            int aw=w,ah=h;
            if (auto* m=glfwGetPrimaryMonitor()) glfwGetMonitorWorkarea(m,&x,&y,&aw,&ah);
            w=std::clamp(aw-64,1100,1800);
            h=std::clamp(ah-86,680,1110);
            x+=(aw-w)/2;
            y+=std::max(30,(ah-h)/2);
        }
        handle=glfwCreateWindow(w,h,"Sentinel Studio    /    中继站 07    -    Scene & AI Editor",nullptr,nullptr);
        if (!handle) throw std::runtime_error("OpenGL 3.3 Core required");
        if (!hidden) glfwSetWindowPos(handle,x,y);
        glfwSetWindowSizeLimits(handle,1100,680,GLFW_DONT_CARE,GLFW_DONT_CARE);
        glfwMakeContextCurrent(handle);
        glfwSwapInterval(hidden?0:1);
        if (!gladLoadGL(glfwGetProcAddress) || !GLAD_GL_VERSION_3_3)
            throw std::runtime_error("OpenGL initialization failed");
        IMGUI_CHECKVERSION();
        ui::CreateContext();
        auto& io=ui::GetIO();
        io.ConfigFlags|=ImGuiConfigFlags_DockingEnable;
        io.IniFilename=nullptr;
        io.LogFilename=nullptr;
        io.ConfigWindowsMoveFromTitleBarOnly=true;
        io.ConfigInputTrickleEventQueue=false;
        theme();
        std::array<wchar_t,MAX_PATH> windows{};
        GetWindowsDirectoryW(windows.data(),UINT(windows.size()));
        auto fonts=fs::path(windows.data())/"Fonts";
        for (const auto* filename : {"msyh.ttc","Deng.ttf","simhei.ttf","simsun.ttc"}) {
            if (fs::exists(fonts/filename)) { font_path=utf8(fonts/filename); break; }
        }
        if (font_path.empty()) throw std::runtime_error("Please install a Simplified Chinese Windows font");
        ImFontConfig cfg;
        cfg.OversampleH=1;
        cfg.OversampleV=1;
        cfg.RasterizerMultiply=1.20f;
        io.Fonts->TexDesiredWidth=4096;
        if (!io.Fonts->AddFontFromFileTTF(font_path.c_str(),17.0f,&cfg,io.Fonts->GetGlyphRangesChineseFull()))
            throw std::runtime_error("font loading failed");
        if (!ImGui_ImplGlfw_InitForOpenGL(handle,true) || !ImGui_ImplOpenGL3_Init("#version 330 core"))
            throw std::runtime_error("ImGui backend initialization failed");
    }
    ~Window() {
        ImGui_ImplOpenGL3_Shutdown();
        ImGui_ImplGlfw_Shutdown();
        ui::DestroyContext();
        glfwDestroyWindow(handle);
        glfwTerminate();
    }
    void paint(Editor& editor,std::chrono::nanoseconds dt=0ns,
               std::optional<V> mouse=std::nullopt,bool press=false) {
        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplGlfw_NewFrame();
        if (mouse) {
            ui::GetIO().AddMousePosEvent(mouse->x,mouse->y);
            ui::GetIO().AddMouseButtonEvent(0,press);
        }
        ui::NewFrame();
        editor.frame(dt);
        ui::Render();
        int w=0,h=0;
        glfwGetFramebufferSize(handle,&w,&h);
        glBindFramebuffer(GL_FRAMEBUFFER,0);
        glViewport(0,0,w,h);
        glClearColor(0.03f,0.05f,0.08f,1);
        glClear(GL_COLOR_BUFFER_BIT);
        ImGui_ImplOpenGL3_RenderDrawData(ui::GetDrawData());
    }
    void run(Editor& editor) {
        glfwShowWindow(handle);
        auto last=Clock::now();
        for (;;) {
            glfwPollEvents();
            if (glfwWindowShouldClose(handle)) {
                if (editor.discard()) break;
                glfwSetWindowShouldClose(handle,GLFW_FALSE);
            }
            if (glfwGetWindowAttrib(handle,GLFW_ICONIFIED)) {
                glfwWaitEventsTimeout(0.1);
                last=Clock::now();
                continue;
            }
            const auto now=Clock::now();
            if (!glfwGetWindowAttrib(handle,GLFW_FOCUSED) && editor.session().mode()==Mode::running)
                editor.session().pause();
            paint(editor,std::chrono::duration_cast<std::chrono::nanoseconds>(now-last));
            last=now;
            glfwSwapBuffers(handle);
        }
    }
    std::vector<std::uint8_t> pixels() const {
        int w=0,h=0;
        glfwGetFramebufferSize(handle,&w,&h);
        std::vector<std::uint8_t> result(std::size_t(w)*h*4);
        glBindFramebuffer(GL_READ_FRAMEBUFFER,0);
        glReadBuffer(GL_BACK);
        glReadPixels(0,0,w,h,GL_RGBA,GL_UNSIGNED_BYTE,result.data());
        for (int y=0;y<h/2;++y) {
            auto* row=result.data()+std::size_t(y)*w*4;
            std::swap_ranges(row,row+w*4,result.data()+std::size_t(h-1-y)*w*4);
        }
        return result;
    }
    void save(const fs::path& file) const {
        int w=0,h=0;
        glfwGetFramebufferSize(handle,&w,&h);
        auto data=pixels();
        std::ofstream out(file,std::ios::binary);
        const auto sink=[](void* stream,void* bytes,int n) {
            static_cast<std::ofstream*>(stream)->write(static_cast<char*>(bytes),n);
        };
        if (!out || !stbi_write_png_to_func(sink,&out,w,h,4,data.data(),w*4) || !out.flush())
            throw std::runtime_error("cannot save screenshot");
    }
};

void check(bool ok,const char* message) {
    if (!ok) throw std::runtime_error(message);
}
void verify(Window& window,Editor& app,const fs::path& output) {
    std::ostringstream report;
    auto& s=app.session();
    report<<"GPU "<<glGetString(GL_RENDERER)<<" | ImGui "<<IMGUI_VERSION<<'\n';
    check(app.surface().texture!=0 && app.counters().instances>1000,"no scene presented");
    report<<"viewport="<<app.surface().width<<"x"<<app.surface().height
          <<" instances="<<app.counters().instances<<" calls="<<app.counters().calls<<'\n';
    const auto mark=[&](const std::string& key) {
        const auto found=app.marks().find(key);
        if (found==app.marks().end()) throw std::runtime_error("editor control not found: "+key);
        return found->second;
    };
    // Inject into ImGui's per-frame input queue only; never move the system
    // cursor, send OS keys, show the test window or change the live scene.
    const auto point=[&](V p,bool down) {window.paint(app,0ns,p,down);};
    const auto click=[&](const std::string& key) {
        const auto p=mark(key);
        point(p,false); point(p,true); point(p,false);
    };
    const auto drag=[&](V a,V b) {
        point(a,false); point(a,true);
        point((a+b)*0.5f,true); point(b,true); point(b,false);
    };
    const auto original=encode(s.document());
    const auto first=window.pixels();
    click("guard2");
    check(app.selected()==Selection{Object::guard,1},"hierarchy click failed");
    const auto center=mark("drone1");
    drag(center,center+V(14,2));
    check(app.selected()==Selection{Object::guard,0} && s.dirty(),"3D pick and drag failed");
    click("undo");
    check(!s.dirty() && encode(s.document())==original,"drag not grouped into one command");
    const auto node=mark("node2");
    drag(node,node+V(24,6));
    check(app.selected_node()==2 && s.dirty(),"graph drag failed");
    click("undo");
    check(!s.dirty(),"graph drag undo failed");
    drag(mark("out2"),mark("in5"));
    check(s.document().graph.get(2).next==5 && s.document().graph.get(4).next==0,"graph link failed");
    click("play");
    check(s.mode()==Mode::editing,"incomplete graph was allowed to run");
    click("undo");
    check(!s.dirty(),"relink undo failed");
    click("drill");
    check(s.mode()==Mode::running,"toolbar play failed");
    click("pause");
    check(s.mode()==Mode::paused,"toolbar pause failed");
    click("step");
    check(s.game().stats().ticks==1,"toolbar single step failed");
    for (int i=1;i<128;++i) s.step();
    app.choose({Object::guard,2});
    window.paint(app);
    const auto* drone=find_guard(s.game(),app.selected());
    check(drone && drone->intent.action==Action::flank && s.game().timings().size()>=6,"AI scene failed");
    check(window.pixels()!=first,"simulation not visible");
    report<<"tick="<<s.game().stats().ticks<<" agent=3 action=flank\n";
    const auto field=mark("property/视觉距离");
    drag(field,field+V(30,0));
    check(s.game().map().flights.at(2).tuning.sensor.range>5.3f,"live component edit failed");
    click("stop");
    check(s.mode()==Mode::editing && s.game().stats().ticks==0 && encode(s.document())==original &&
          s.game().map().flights.at(2).tuning.sensor.range==5.3f,"play mode leaked into edit scene");
    app.show_tab(4);
    for (int i=0;i<3;++i) window.paint(app);
    drag(mark("asset0"),mark("openFloor"));
    check(s.document().map.flights.size()==5,"prefab drag failed");
    click("undo");
    check(encode(s.document())==original,"prefab undo failed");
    click("sample");
    check(s.mode()==Mode::paused && s.game().stats().ticks==128 && app.selected()==Selection{Object::guard,2},
          "sample frame shortcut failed");
    app.show_tab(5);
    for (int i=0;i<3;++i) window.paint(app);
    check(app.marks().contains("plot") && !s.game().timings().empty(),"profiler missing");
    click("stop");
    click("partner");
    for (int i=0;i<3;++i) window.paint(app);
    check(s.game().partner().busy() && s.game().partner().plan.actions.size()==4,"partner dispatch");
    for (int i=0;i<790;++i) s.step();
    window.paint(app);
    check(s.game().progress().open() && s.game().partner().repairs==3,"partner repair failed");
    click("stop");
    check(!s.game().partner().active && !s.game().progress().open(),"partner state leaked");
    app.partner(false);
    app.dialogue().model(false);
    for (int i=0;i<3;++i) window.paint(app);
    click("message");
    ui::GetIO().AddInputCharactersUTF8("请修复 B 站");
    window.paint(app);
    ui::GetIO().AddKeyEvent(ImGuiKey_Enter,true);
    window.paint(app);
    ui::GetIO().AddKeyEvent(ImGuiKey_Enter,false);
    window.paint(app);
    check(app.dialogue().pending()==Goal::b && !s.game().partner().active,"typed proposal failed");
    click("confirm");
    check(s.game().partner().goal==Goal::b && s.game().partner().busy(),"typed dispatch failed");
    click("stop");
    report<<"partner=ok plans=1 repairs=3 restored=yes utf8_input=ok confirm=ok\n";
    click("laboratory");
    for (int i=0;i<3;++i) window.paint(app);
    auto* lab=app.lab();
    check(lab && lab->scene().crowd().agents().size()==1024,"cannot open navigation lab");
    check(lab->visible()==1024 && app.counters().calls<=7,"crowd instancing regression");
    click("trafficPause");
    click("trafficStep");
    check(lab->scene().crowd().tick()==1,"lab single step failed");
    click("target1");
    click("labFloor");
    check(length(lab->scene().pad(1)-Vec{8,0})<0.25f && lab->scene().builds()==5,"pad move failed");
    click("zone");
    check(lab->scene().zone().has_value() && lab->scene().builds()==9,"cost update failed");
    const auto before_layers=window.pixels();
    click("flow");
    click("heat");
    window.paint(app);
    check(before_layers!=window.pixels(),"navigation layers missing");
    const auto origin=mark("labOrigin");
    point(origin,false);
    ui::GetIO().AddMouseWheelEvent(0,6);
    point(origin,false);
    check(lab->zoom()>1.55f && lab->visible()<1024 && lab->visible()>0,"zoom or culling failed");
    click("size128");
    click("compare");
    const auto end=Clock::now()+std::chrono::seconds{40};
    while (lab->measuring() && Clock::now()<end) { window.paint(app); glfwPollEvents(); }
    check(lab->compared() && lab->scene().crowd().tick()==0,"live benchmark failed");
    const auto sceneCalls=app.counters().calls;
    report<<"crowd=1024 calls="<<sceneCalls<<" single_step=ok move_pad=ok reroute=ok layers=ok cull=ok comparison=ok\n";
    click("leaveLab");
    for (int i=0;i<3;++i) window.paint(app);
    check(!app.lab() && encode(s.document())==original && app.marks().contains("play"),"crowd leaked into editor");
    click("scripts");
    for (int i=0;i<3;++i) window.paint(app);
    auto* scripts=app.script_lab();
    check(scripts!=nullptr,"script workspace missing");
    click("luaPause");
    click("luaStep");
    check(scripts->game().stats().ticks==1 && scripts->game().director().ledger().waves==1,
          "script step did not commit");
    scripts->advance(239);
    const auto points=scripts->game().director().ledger().points;
    click("luaFast");
    check(scripts->game().director().version()==2 && scripts->game().director().ledger().points==points,
          "script hot swap lost state");
    click("luaStep");
    check(scripts->game().director().ledger().points>points && scripts->game().effects().guards==0.55f,
          "changed script did not run");
    check(!scripts->apply({"while true do end"}) && scripts->game().director().version()==2,
          "invalid script replaced live version");
    click("luaBase");
    click("luaEdit");
    window.paint(app);
    click("luaCode");
    auto& events=ui::GetIO();
    events.AddKeyEvent(ImGuiMod_Ctrl,true);
    events.AddKeyEvent(ImGuiKey_A,true);
    window.paint(app);
    events.AddKeyEvent(ImGuiKey_A,false);
    events.AddKeyEvent(ImGuiMod_Ctrl,false);
    window.paint(app);
    events.AddInputCharactersUTF8("emit('award', 42) -- 测试");
    window.paint(app);
    check(scripts->modified(),"Lua text edit not captured");
    click("luaApply");
    check(scripts->game().director().version()==4,"edited script failed to apply");
    click("luaAttach");
    check(s.document().script.has_value() && s.dirty() && !scripts->modified(),"cannot attach script");
    click("luaLeave");
    for (int i=0;i<3;++i) window.paint(app);
    click("play");
    click("step");
    check(s.game().director().ledger().points==42,"authored Lua not played by session");
    click("stop");
    click("undo");
    check(!app.script_lab() && encode(s.document())==original,"script undo failed");
    report<<"lua=ok pulse=ok reload=ok budget=ok typed_utf8=ok attach=ok play=ok undo=ok\n";
    glfwSetWindowSize(window.handle,1280,800);
    glfwPollEvents();
    for (int i=0;i<3;++i) window.paint(app);
    check(app.surface().width<1000 && app.surface().height>200,"resize failed");
    check(glGetError()==GL_NO_ERROR,"editor GL error");
    report<<"hierarchy=ok pick_drag=ok graph_drag=ok rewire=ok invalid_blocked=ok undo=ok\n"
          <<"play=ok pause=ok step=ok tune=ok stop_restore=ok sample=ok resize=ok GL_errors=0\n"
          <<"prefab_drop=ok profiler=ok\n";
    std::ofstream file(output);
    if (!(file<<report.str())) throw std::runtime_error("cannot write test report");
}
int launch(int argc,wchar_t** argv) {
    const std::wstring_view opt=argc>1?argv[1]:L"";
    const bool open=opt==L"--open";
    const bool crowd=opt==L"--crowd" && argc==2;
    const bool scripting=opt==L"--scripts" && argc==2;
    if (!crowd && !scripting && argc>1 && (argc!=3 || !(open || opt==L"--smoke" || opt==L"--snapshot" ||
                               opt==L"--edit-snapshot" || opt==L"--profile-snapshot" ||
                               opt==L"--npc-snapshot" || opt==L"--crowd-snapshot" || opt==L"--flow-snapshot" ||
                               opt==L"--script-small" || opt==L"--script-snapshot" || opt==L"--export"))) return 2;
    const bool interactive=argc==1 || open || crowd || scripting;
    Window window(!interactive);
    Editor editor(window.handle,assets_folder(),interactive);
    if (open) editor.open(argv[2]);
    if (crowd) editor.laboratory();
    if (scripting) editor.scripts();
    if (interactive) window.run(editor);
    else {
        for (int i=0;i<4;++i) window.paint(editor);
        if (opt==L"--smoke") verify(window,editor,argv[2]);
        else if (opt==L"--export") editor.session().save(argv[2]);
        else {
            if (opt==L"--script-snapshot" || opt==L"--script-small") {
                if (opt==L"--script-small") { glfwSetWindowSize(window.handle,1100,680); glfwPollEvents(); }
                editor.scripts();
                auto* lab=editor.script_lab();
                check(lab!=nullptr,"cannot create script preview");
                lab->advance(240);
                lab->preset(true);
                lab->advance(181);
                lab->pause();
                for (int i=0;i<4;++i) window.paint(editor);
            }
            if (opt==L"--crowd-snapshot" || opt==L"--flow-snapshot") {
                editor.laboratory();
                auto* lab=editor.lab();
                check(lab!=nullptr,"failed to start traffic lab");
                if (opt==L"--flow-snapshot") {
                    for (int i=0;i<3;++i) window.paint(editor);
                    for (auto control:{"zone","flow"}) {
                        const auto at=editor.marks().at(control);
                        window.paint(editor,0ns,at,false);
                        window.paint(editor,0ns,at,true);
                        window.paint(editor,0ns,at,false);
                    }
                    lab->advance(585);
                } else lab->advance(160);
                lab->compare();
                while (lab->measuring()) { window.paint(editor); glfwPollEvents(); }
                check(lab->compared(),"parallel motion diverged");
                for (int i=0;i<3;++i) window.paint(editor);
            }
            if (opt==L"--npc-snapshot") {
                editor.partner(false);
                auto& talk=editor.dialogue();
                auto& game=*editor.session().simulation();
                talk.ask(game,"记住 叫我北辰");
                talk.ask(game,"请恢复全部中继站的供电");
                while (talk.busy()) { window.paint(editor); glfwPollEvents(); }
                check(talk.pending()==Goal::all,"partner did not propose a full repair");
                talk.confirm(game);
                for (int i=0;i<396;++i) { editor.session().step(); talk.update(game); }
                for (int i=0;i<6;++i) window.paint(editor);
            }
            if (opt==L"--snapshot" || opt==L"--profile-snapshot") {
                editor.example_frame();
            }
            if (opt==L"--profile-snapshot") {
                editor.show_tab(5);
                for (int i=0;i<6;++i) window.paint(editor);
            }
            window.paint(editor);
            window.paint(editor);
            window.save(argv[2]);
        }
    }
    return 0;
}
} // namespace
} // namespace studio

int WINAPI wWinMain(HINSTANCE,HINSTANCE,PWSTR,int) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    int argc{};
    auto** args=CommandLineToArgvW(GetCommandLineW(),&argc);
    if (!args) return 1;
    int result=1;
    try { result=studio::launch(argc,args); }
    catch (const std::exception& error) {
        if (argc==1 || (argc>1 && (std::wstring_view(args[1])==L"--open" || std::wstring_view(args[1])==L"--crowd" ||
                                    std::wstring_view(args[1])==L"--scripts")))
            MessageBoxA(nullptr,error.what(),"Sentinel Studio",MB_OK|MB_ICONERROR);
        else if (argc==3 && std::wstring_view(args[1])==L"--smoke")
            std::ofstream(std::filesystem::path(args[2]))<<error.what()<<'\n';
    }
    LocalFree(args);
    return result;
}
