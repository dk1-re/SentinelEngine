#include "console.hpp"
#include <glad/gl.h>
#include <GLFW/glfw3.h>
#include <imgui_impl_glfw.h>
#include <imgui_impl_opengl3.h>
#include <stb_image_write.h>
#include <Windows.h>
#include <shellapi.h>
#include <chrono>
#include <thread>
#include <fstream>
#include <sstream>
#include <algorithm>

namespace front {
namespace {
using namespace std::chrono_literals;
namespace ui=ImGui;
void check(bool ok,const char* msg) { if (!ok) throw std::runtime_error(msg); }
fs::path location() {
    std::wstring name(32768,0);
    auto count=GetModuleFileNameW(nullptr,name.data(),DWORD(name.size()));
    check(count>0 && count<name.size(),"executable location unavailable");
    name.resize(count);
    return fs::path(name).parent_path();
}
fs::path assets() {
    auto dir=location();
    for (auto base:{dir,dir.parent_path()}) {
        auto root=base/"assets"/"relay07";
        if (fs::exists(root/"front"/"kestrel.glb")) return root;
    }
    throw std::runtime_error("Open the complete package with assets/relay07/front");
}
struct Window {
    GLFWwindow* handle{};
    ImFont* title{};
    ImVector<ImWchar> ranges;
    explicit Window(bool hidden) {
        check(glfwInit()!=0,"GLFW unavailable");
        glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR,3);
        glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR,3);
        glfwWindowHint(GLFW_OPENGL_PROFILE,GLFW_OPENGL_CORE_PROFILE);
        glfwWindowHint(GLFW_VISIBLE,GLFW_FALSE);
        int w=1600,h=1000,x=0,y=0;
        if (!hidden) {
            int mw=1600,mh=1000;
            if (auto* monitor=glfwGetPrimaryMonitor()) glfwGetMonitorWorkarea(monitor,&x,&y,&mw,&mh);
            const float factor=std::clamp(std::min(float(mw-70)/1600,float(mh-88)/1000),.6f,1.24f);
            w=int(1600*factor); h=int(1000*factor);
            x+=std::max(0,(mw-w)/2); y+=std::max(28,(mh-h)/2);
        }
        handle=glfwCreateWindow(w,h,"SENTINEL  /  余烬防线  ·  EMBER LINE",nullptr,nullptr);
        check(handle!=nullptr,"OpenGL 3.3 is required");
        glfwMakeContextCurrent(handle);
        check(gladLoadGL(glfwGetProcAddress) && GLAD_GL_VERSION_3_3,"OpenGL 3.3 unavailable");
        glfwSwapInterval(hidden?0:1);
        if (!hidden) {
            glfwSetWindowSizeLimits(handle,960,600,GLFW_DONT_CARE,GLFW_DONT_CARE);
            glfwSetWindowPos(handle,x,y);
        }
        IMGUI_CHECKVERSION();
        ui::CreateContext();
        auto& io=ui::GetIO();
        io.IniFilename=io.LogFilename=nullptr;
        io.ConfigInputTrickleEventQueue=false;
        std::array<wchar_t,MAX_PATH> windows{};
        GetWindowsDirectoryW(windows.data(),UINT(windows.size()));
        const auto fonts=fs::path(windows.data())/"Fonts";
        auto path=[&](bool bold) {
            for (auto* f:{bold?"msyhbd.ttc":"msyh.ttc","msyh.ttc","Deng.ttf","simhei.ttf","simsun.ttc"}) {
                if (!fs::exists(fonts/f)) continue;
                auto raw=(fonts/f).u8string();
                return std::string(raw.begin(),raw.end());
            }
            throw std::runtime_error("Requires a Simplified Chinese font");
        };
        ImFontConfig cfg;
        cfg.OversampleH=cfg.OversampleV=1;
        cfg.RasterizerMultiply=1.18f;
        io.Fonts->TexDesiredWidth=4096;
        check(io.Fonts->AddFontFromFileTTF(path(false).c_str(),22,&cfg,io.Fonts->GetGlyphRangesChineseFull())!=nullptr,
              "cannot load font");
        ImFontGlyphRangesBuilder pack;
        pack.AddRanges(io.Fonts->GetGlyphRangesDefault());
        pack.AddText("余烬防线战役完成行动受阻暂停作区域肃清已坚守胜利败机体失联全程通关");
        pack.BuildRanges(&ranges);
        title=io.Fonts->AddFontFromFileTTF(path(true).c_str(),86,&cfg,ranges.Data);
        check(title!=nullptr,"cannot load display font");
        check(ImGui_ImplGlfw_InitForOpenGL(handle,true) && ImGui_ImplOpenGL3_Init("#version 330 core"),
              "cannot initialize interface");
    }
    ~Window() {
        ImGui_ImplOpenGL3_Shutdown();
        ImGui_ImplGlfw_Shutdown();
        ui::DestroyContext();
        glfwDestroyWindow(handle);
        glfwTerminate();
    }
    void paint(Game& game,std::chrono::nanoseconds elapsed=0ns) {
        int w=0,h=0;
        glfwGetFramebufferSize(handle,&w,&h);
        if (w<=0 || h<=0) return;
        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplGlfw_NewFrame();
        ui::NewFrame();
        game.frame(elapsed,w,h,title);
        ui::Render();
        ImGui_ImplOpenGL3_RenderDrawData(ui::GetDrawData());
        check(glGetError()==GL_NO_ERROR,"OpenGL error during frame");
    }
    void run(Game& game) {
        glfwShowWindow(handle);
        using Clock=std::chrono::steady_clock;
        auto prev=Clock::now();
        while (!glfwWindowShouldClose(handle) && !game.quit()) {
            glfwPollEvents();
            if (!glfwGetWindowAttrib(handle,GLFW_FOCUSED)) game.focus_lost();
            if (glfwGetWindowAttrib(handle,GLFW_ICONIFIED) && !game.online()) {
                glfwWaitEventsTimeout(.1);prev=Clock::now();continue;
            }
            const auto now=Clock::now();
            auto delta=std::chrono::duration_cast<std::chrono::nanoseconds>(now-prev);
            prev=now;
            paint(game,std::min(delta,std::chrono::nanoseconds(150ms)));
            glfwSwapBuffers(handle);
        }
    }
    void capture(Game& game,const fs::path& name) {
        paint(game);
        auto data=game.renderer().read_rgba();
        auto d=game.stats();
        std::ofstream dest(name,std::ios::binary);
        const auto sink=[](void* ptr,void* bytes,int size){
            static_cast<std::ostream*>(ptr)->write(static_cast<char*>(bytes),size);
        };
        check(dest && stbi_write_png_to_func(sink,&dest,d.width,d.height,4,data.data(),d.width*4) && dest.flush(),
              "cannot save snapshot");
    }
};

void smoke(Window& win,Game& game,const fs::path& report) {
    std::ostringstream out;
    win.paint(game);
    auto frame=game.renderer().read_rgba();
    check(game.stats().indexed_triangles>=4272 && game.renderer().nearest_shadow_depth()<1,"missing hangar geometry");
    out<<"gpu="<<glGetString(GL_RENDERER)<<" gl="<<glGetString(GL_VERSION)<<"\n";
    game.material_test(1600,1000);
    auto key=[&](ImGuiKey k) {
        ui::GetIO().AddKeyEvent(k,true);win.paint(game);
        ui::GetIO().AddKeyEvent(k,false);win.paint(game);
    };
    key(ImGuiKey_2);
    check(game.page()==Page::hangar && frame!=game.renderer().read_rgba(),"rig preview unchanged");
    key(ImGuiKey_Tab);
    check(game.renderer().read_rgba()==frame,"rig preview failed to close");
    key(ImGuiKey_Enter);
    check(game.page()==Page::live,"start button failed");
    ui::GetIO().AddKeyEvent(ImGuiKey_D,true);
    ui::GetIO().AddKeyEvent(ImGuiKey_Q,true);
    win.paint(game,50ms);
    ui::GetIO().AddKeyEvent(ImGuiKey_Q,false);
    ui::GetIO().AddKeyEvent(ImGuiKey_D,false);
    check(game.battle().hero().pos.x>-1 && game.battle().stats().pulses==1,"combat input failed");
    key(ImGuiKey_Space);
    auto paused=game.battle().tick();
    win.paint(game,100ms);
    check(game.page()==Page::paused && game.battle().tick()==paused,"pause drift");
    key(ImGuiKey_Space);
    key(ImGuiKey_Tab);
    win.paint(game);
    check(frame!=game.renderer().read_rgba(),"command did not change scene");
    out<<"pbr=ok lights=ok animation=ok rig=ok input=ok pause=ok tactics=ok\n";
    glfwSetWindowSize(win.handle,1100,690);
    glfwPollEvents();
    for (unsigned i=0;i<3;++i) {
        game.launch(i,true);
        game.advance(120);
        win.paint(game);
        check(game.stats().width==1100 && game.stats().height==690 && game.stats().calls<=9,"bad resized battle");
        game.advance(7080);
        win.paint(game);
        check(game.battle().result()==Result::won,"demo unable to complete mission");
        out<<"sector="<<i+1<<" ticks="<<game.battle().tick()<<" score="<<game.battle().score()
           <<" calls="<<game.stats().calls<<" result=won\n";
    }
    key(ImGuiKey_R);
    check(game.page()==Page::live && !game.battle().tick() &&
          game.battle().level().task==Objective::overload,"boss retry failed");
    key(ImGuiKey_Escape);
    check(game.page()==Page::hangar,"return to hangar failed");
    key(ImGuiKey_F8);
    check(game.page()==Page::range && game.field().units().size()==512,"range not opened");
    key(ImGuiKey_Space);
    key(ImGuiKey_N);
    check(game.field().counters().step==1,"range single step failed");
    const auto census=game.census();
    check(game.stats().skinned>0 && census.rejected>0 && census.palettes<census.visible,"bad visibility");
    key(ImGuiKey_C);
    check(game.census().rejected==0 && game.stats().skinned==512,"culling toggle failed");
    key(ImGuiKey_1);
    key(ImGuiKey_F4);
    check(!game.gpu() && game.stats().skinned==0,"software skinning switch failed");
    key(ImGuiKey_F4);
    key(ImGuiKey_T);
    key(ImGuiKey_L);
    check(game.gpu() && game.census().levels[0]==game.census().visible,"LOD switch failed");
    game.advance(10);
    win.paint(game);
    auto remaining=game.renderer().timings(true);
    check(!remaining.empty() || game.meter().gpu.size()>0,"GPU timestamps unavailable");
    key(ImGuiKey_5);
    check(game.field().units().size()==4096 && game.stats().skinned>2000 &&
          game.census().levels[2]>0,"far LOD stress failed");
    out<<"field_max=4096 far="<<game.census().levels[2]<<" skin_bytes="<<game.stats().dynamic_bytes<<"\n";
    out<<"cpu_gpu_skin=ok timers=ok field=512 visible="<<census.visible<<" rejected="<<census.rejected
       <<" palettes="<<census.palettes<<" toggles=ok\n";
    key(ImGuiKey_Escape);
    key(ImGuiKey_F7);
    check(game.online(),"cannot start co-op");
    for (int i=0;i<12;++i) win.paint(game,50ms);
    check(game.match().client().status()==duo::Status::playing,"UDP handshake failed");
    key(ImGuiKey_F9);
    key(ImGuiKey_F6);
    key(ImGuiKey_F3);
    for (int i=0;i<25;++i) win.paint(game,50ms);
    auto& c=game.match().client();
    check(game.match().link().profile==1 && c.metrics().interpolated>0 && c.metrics().replays>0 &&
        c.display().pilots[c.slot()].shots>0 && game.stats().skinned>=3,"network rendering failed");
    out<<"udp=ok prediction=ok snapshots="<<c.metrics().accepted<<" replays="<<c.metrics().replays
       <<" interpolated="<<c.metrics().interpolated<<"\n";
    key(ImGuiKey_R);
    check(game.online() && game.match().client().time()==0,"local restart failed");
    key(ImGuiKey_Escape);
    check(game.page()==Page::hangar,"failed to leave co-op");
    key(ImGuiKey_F5);
    check(game.page()==Page::academy && game.lab().scores.at(2).games()==256,"policy arena failed");
    key(ImGuiKey_Space);
    key(ImGuiKey_RightArrow);
    check(game.lab().paused && game.lab().cursor==1 && game.stats().skinned==2,"duel seek failed");
    key(ImGuiKey_LeftArrow);
    check(game.lab().cursor==0,"rewind failed");
    key(ImGuiKey_1);
    check(game.lab().checkpoint==0 && !game.lab().paused,"policy change failed");
    key(ImGuiKey_M);
    key(ImGuiKey_T);
    key(ImGuiKey_End);
    check(game.lab().rules.map==1 && game.lab().rival==league::Script::random &&
          game.lab().frame().state.outcome!=league::Outcome::active,"league comparison failed");
    out<<"arena=ok policy=ok paired=256 seek=ok agents="<<game.stats().skinned<<"\n";
    key(ImGuiKey_Escape);
    check(game.page()==Page::hangar,"failed to exit duel");
    game.academy({},assets()/"front"/"policies"/"example.duel");
    key(ImGuiKey_End);
    check(game.lab().recorded && game.lab().frame().state.turn==14,"recorded playback failed");
    key(ImGuiKey_Escape);
    out<<"recorded_actions=ok result_rebuilt=ok\n";
    key(ImGuiKey_F9);
    check(game.page()==Page::live && game.trial().brain.policy && game.driving(),"tactics launch failed");
    key(ImGuiKey_Space);
    key(ImGuiKey_N);
    check(game.page()==Page::paused && game.battle().tick()==1,"single step failed");
    key(ImGuiKey_B);
    check(game.page()==Page::paused && game.battle().tick()==25 &&
          game.trial().director.last().tick==24 && game.trial().director.stats().samples==2,"decision step failed");
    key(ImGuiKey_1);
    game.advance(240);
    const auto traditional=game.battle().checksum();
    key(ImGuiKey_2);
    game.advance(240);
    check(game.battle().checksum()==traditional && game.trial().director.stats().different>0 &&
          !game.trial().director.stats().committed,"shadow side effects");
    key(ImGuiKey_3);
    game.advance(240);
    check(game.battle().checksum()!=traditional && game.trial().director.stats().committed>0,"no control changes");
    key(ImGuiKey_4);
    game.advance(1800);win.paint(game);
    check(game.page()==Page::result && game.trial().director.stats().relief>0 &&
          game.trial().director.stats().pressure>0,"adaptive trial incomplete");
    out<<"tactics=ok shadow=identical decisions="<<game.trial().director.stats().samples
       <<" pilot_hp="<<game.battle().hero().hp<<" core="<<game.battle().core()<<"\n";
    key(ImGuiKey_R);
    key(ImGuiKey_Y);
    key(ImGuiKey_T);
    key(ImGuiKey_M);
    check(game.trial().pilot.seed==7300001 && game.trial().pilot.skill==tactics::Pilot::line &&
          game.battle().level().task==Objective::overload,"trial selection failed");
    key(ImGuiKey_D);
    check(!game.driving(),"trial takeover failed");
    key(ImGuiKey_F);
    check(game.driving(),"pilot restore failed");
    key(ImGuiKey_Escape);
    game.tactics_trial(assets()/"front"/"policies"/"final.policy");
    game.advance(26);
    win.paint(game);
    check(!game.trial().brain.policy && game.trial().director.stats().fallback==2,
          "wrong topology should use original campaign logic");
    key(ImGuiKey_Escape);
    check(game.page()==Page::hangar,"trial did not return");
    out<<"takeover=ok wrong_policy=fallback pause=stable\n";
    out<<"retry=ok hangar=ok GL_errors=0 campaign=complete\n";
    std::ofstream file(report);
    check(bool(file<<out.str()),"cannot write campaign report");
}

void join_test(Window& win,Game& game,wchar_t** args) {
    using Clock=std::chrono::steady_clock;
    std::wstring_view mode=args[4];
    if (mode!=L"0" && mode!=L"1" && mode!=L"2") throw std::invalid_argument("bad profile");
    auto address=sentinel::net::endpoint(fs::path(args[2]).string(),fs::path(args[3]).string());
    check(address.ip==0x7f000001,"automated GUI test is loopback-only");
    glfwSetWindowSize(win.handle,960,600);
    glfwPollEvents();
    game.coop(address,true,unsigned(mode[0]-L'0'));
    check(game.online(),"client startup failed");
    const auto& c=game.match().client();
    auto last=Clock::now(),start=last;
    unsigned frames=0;
    while (c.status()!=duo::Status::finished) {
        auto now=Clock::now();
        check(now-start<100s && c.status()!=duo::Status::offline && c.status()!=duo::Status::full,
              "UDP join timed out");
        glfwPollEvents();
        win.paint(game,std::chrono::duration_cast<std::chrono::nanoseconds>(now-last));
        last=now;
        ++frames;
        std::this_thread::sleep_until(now+33ms);
    }
    glFinish();
    check(game.stats().skinned>=2 && c.metrics().accepted>10 && glGetError()==GL_NO_ERROR,"incomplete GPU match");
    std::ofstream report{fs::path(args[5])};
    report<<"slot="<<c.slot()+1<<" rendered="<<frames<<" snapshots="<<c.metrics().accepted
          <<" replayed="<<c.metrics().replays<<" stale="<<c.metrics().stale
          <<" peak_error_m="<<c.metrics().peak_error<<" GL_errors=0\n"
          <<duo::summary(c.latest().state)<<'\n';
    check(bool(report.flush()),"cannot write network report");
}
int run(int argc,wchar_t** args) {
    const std::wstring_view cmd=argc>1?args[1]:L"";
    const bool demo=argc==2 && cmd==L"--demo";
    const bool lab=argc==2 && cmd==L"--range";
    const bool duo=argc==2 && cmd==L"--coop";
    const bool teamshot=argc==3 && cmd==L"--duo-shot";
    const bool nettest=argc==6 && cmd==L"--join-test";
    const bool arena_mode=(argc==2 || argc==3) && cmd==L"--arena";
    const bool tactical_mode=(argc==2 || argc==3) && cmd==L"--tactics";
    const bool tactical_shot=argc==3 && cmd==L"--tactics-shot";
    const bool record_mode=argc==3 && cmd==L"--replay";
    const bool labshot=argc==3 && cmd==L"--arena-shot";
    const bool join=(argc==4 || (argc==5 && std::wstring_view(args[4])==L"--auto")) && cmd==L"--join";
    const bool test=argc==3 && cmd==L"--smoke";
    const bool bench=argc==3 && cmd==L"--gpu-bench";
    if (bench && fs::path(args[2]).extension()!=L".csv") return 2;
    const bool snapshot=argc==3 && (cmd==L"--hangar" || cmd==L"--rig" || cmd==L"--fight" ||
                                    cmd==L"--reactor" || cmd==L"--boss");
    const bool photo=argc==3 && (cmd==L"--range-shot" || cmd==L"--stress-shot" || cmd==L"--profile-shot");
    if (argc>1 && !(demo || lab || test || snapshot || photo || bench || duo || teamshot || join ||
                    nettest || arena_mode || record_mode || labshot || tactical_mode || tactical_shot)) return 2;
    const auto root=assets();
    const bool hidden=test || snapshot || photo || bench || teamshot || nettest || labshot || tactical_shot;
    Window win(hidden);
    Game game(root,location()/"userdata"/"ember.json",hidden);
    if (nettest) join_test(win,game,args);
    else if (test) smoke(win,game,args[2]);
    else if (tactical_shot) {
        game.tactics_trial();
        game.advance(958);
        win.capture(game,args[2]);
    }
    else if (labshot) {
        game.academy();
        for (int i=0;i<9;++i) {
            ui::GetIO().AddKeyEvent(ImGuiKey_RightArrow,true);win.paint(game);
            ui::GetIO().AddKeyEvent(ImGuiKey_RightArrow,false);win.paint(game);
        }
        win.capture(game,args[2]);
    }
    else if (teamshot) {
        game.coop({},true,2);
        check(game.online(),"UDP unavailable");
        for (int i=0;i<172;++i) win.paint(game,16666667ns);
        check(game.match().client().status()==front::duo::Status::playing,"session failed to start");
        win.capture(game,args[2]);
    }
    else if (bench) {
        glfwSetWindowSize(win.handle,1280,800);
        glfwPollEvents();
        game.benchmark(args[2],1280,800);
    }
    else if (photo) {
        if (cmd==L"--range-shot" || cmd==L"--stress-shot") game.range(cmd==L"--stress-shot"?4096:512);
        else {game.launch(2,true);ui::GetIO().AddKeyEvent(ImGuiKey_F3,true);}
        for (int i=0;i<155;++i) {
            win.paint(game,16666667ns);
            // Hidden export has no present cadence. Drain each frame here
            // so the offline graph contains the full history of GPU samples.
            glFinish();
        }
        win.capture(game,args[2]);
    }
    else if (snapshot) {
        if (cmd==L"--rig") {
            ui::GetIO().AddKeyEvent(ImGuiKey_2,true);
            win.paint(game,120ms);
            ui::GetIO().AddKeyEvent(ImGuiKey_2,false);
        } else if (cmd!=L"--hangar") {
            game.launch(cmd==L"--boss"?2:cmd==L"--reactor"?1:0,true);
            game.advance(cmd==L"--reactor"?507:cmd==L"--boss"?95:86);
        }
        win.capture(game,args[2]);
    } else {
        if (demo) game.launch(0,true);
        if (lab) game.range();
        if (duo) game.coop();
        if (arena_mode) game.academy(argc==3?fs::path(args[2]):fs::path{});
        if (tactical_mode) game.tactics_trial(argc==3?fs::path(args[2]):fs::path{});
        if (record_mode) game.academy({},fs::path(args[2]));
        if (join) game.coop(sentinel::net::endpoint(fs::path(args[2]).string(),fs::path(args[3]).string()),argc==5);
        win.run(game);
    }
    return 0;
}
} // namespace
} // namespace front
int WINAPI wWinMain(HINSTANCE,HINSTANCE,PWSTR,int) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    int argc{};
    auto** args=CommandLineToArgvW(GetCommandLineW(),&argc);
    if (!args) return 1;
    int rc=1;
    try {rc=front::run(argc,args);}
    catch (const std::exception& e) {
        if (argc==3 && std::wstring_view(args[1])==L"--smoke") std::ofstream{std::filesystem::path(args[2])}<<e.what();
        if (argc==6 && std::wstring_view(args[1])==L"--join-test") std::ofstream{std::filesystem::path(args[5])}<<e.what();
        if (argc==3 && std::wstring_view(args[1])==L"--gpu-bench")
            std::ofstream{std::filesystem::path(args[2]),std::ios::app}<<"error,"<<e.what()<<'\n';
        if (argc<=2 || (argc>1 && (std::wstring_view(args[1])==L"--join" ||
            std::wstring_view(args[1])==L"--arena" || std::wstring_view(args[1])==L"--replay" ||
            std::wstring_view(args[1])==L"--tactics")))
            MessageBoxA(nullptr,e.what(),"Sentinel Front",MB_OK|MB_ICONERROR);
    }
    LocalFree(args);
    return rc;
}
