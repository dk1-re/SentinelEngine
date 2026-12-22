#include "hud.hpp"
#include "radio.hpp"
#include "resources.hpp"
#include "editor/document.hpp"

#include <glad/gl.h>
#include <GLFW/glfw3.h>
#include <stb_image_write.h>
#include <Windows.h>
#include <shellapi.h>

#include <fstream>
#include <random>
#include <sstream>

namespace relay {
namespace fs = std::filesystem;
namespace {
using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;
using sentinel::gfx::Renderer;
std::string glfw_error;

struct Window {
    GLFWwindow* handle{};
    explicit Window(bool hidden) {
        glfwSetErrorCallback([](int, const char* msg) { glfw_error = msg; });
        if (!glfwInit()) throw std::runtime_error("GLFW: " + glfw_error);
        glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR,3);
        glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR,3);
        glfwWindowHint(GLFW_OPENGL_PROFILE,GLFW_OPENGL_CORE_PROFILE);
        glfwWindowHint(GLFW_VISIBLE,GLFW_FALSE);
        glfwWindowHint(GLFW_SAMPLES,0);
        int x=0,y=0,w=1600,h=1000;
        if (!hidden) {
            int area_w=1600,area_h=1000;
            if (auto* monitor=glfwGetPrimaryMonitor()) glfwGetMonitorWorkarea(monitor,&x,&y,&area_w,&area_h);
            const float scale=std::min({float(area_w-64)/1600,float(area_h-98)/1000,1.2f});
            w=std::max(840,int(1600*scale));
            h=std::max(525,int(1000*scale));
            x+=(area_w-w)/2;
            y+=(area_h-h)/2;
        }
        handle = glfwCreateWindow(w,h,"Sentinel Engine   /   RELAY 07   -   中继站行动",nullptr,nullptr);
        if (!handle) {
            glfwTerminate();
            throw std::runtime_error("An OpenGL 3.3 Core driver is required. " + glfw_error);
        }
        glfwMakeContextCurrent(handle);
        if (!gladLoadGL(glfwGetProcAddress) || !GLAD_GL_VERSION_3_3) {
            glfwDestroyWindow(handle);
            glfwTerminate();
            throw std::runtime_error("OpenGL 3.3 entry points unavailable");
        }
        glfwSwapInterval(hidden?0:1);
        if (!hidden) {
            glfwSetWindowSizeLimits(handle,840,525,GLFW_DONT_CARE,GLFW_DONT_CARE);
            glfwSetWindowPos(handle,x,y);
        }
    }
    ~Window() { glfwDestroyWindow(handle); glfwTerminate(); }
    Window(const Window&) = delete;
    Window& operator=(const Window&) = delete;
};

fs::path locate_assets() {
    std::wstring buffer(32768,L'\0');
    const auto n=GetModuleFileNameW(nullptr,buffer.data(),static_cast<DWORD>(buffer.size()));
    if (!n || n==buffer.size()) throw std::runtime_error("cannot locate executable");
    buffer.resize(n);
    const auto dir=fs::path(buffer).parent_path();
    for (const auto& root : {dir / "assets" / "relay07", dir.parent_path() / "assets" / "relay07"}) {
        if (fs::is_directory(root)) return root;
    }
    throw std::runtime_error("assets/relay07 missing. Extract the complete package before starting.");
}

void write_png(const fs::path& path,const std::vector<std::uint8_t>& pixels,int w,int h) {
    std::ofstream stream(path,std::ios::binary);
    auto emit=[](void* arg,void* ptr,int size) {
        static_cast<std::ostream*>(arg)->write(static_cast<char*>(ptr),size);
    };
    if (!stream || !stbi_write_png_to_func(emit,static_cast<std::ostream*>(&stream),
        w,h,4,pixels.data(),w*4) || !stream.flush()) throw std::runtime_error("cannot write screenshot");
}

class Client {
public:
    explicit Client(const fs::path& root) : resources(root), graphics(hud_size(), hud.pixels()) {}
    static constexpr int hud_size() { return Hud::atlas_size; }

    void draw(int w,int h) {
        const float aspect=float(w)/float(h);
        const float reserve=radio?radio->begin(resources.game(),w):0;
        const auto& frame=resources.stage().compose(resources.game(),aspect,info.inspector,reserve);
        info.assets=resources.stats();
        const auto& overlay=hud.compose(resources.game(),frame,info,aspect);
        info.draws=graphics.draw(frame,resources.pipeline(),overlay,w,h,info.view);
        if (radio) radio->finish(resources.game(),info.paused);
    }
    void key(int keycode) {
        if (radio && keycode==GLFW_KEY_F9) {
            radio->visible=!radio->visible;
            info.inspector=info.debug=false;
            input={};
            return;
        }
        if (radio && radio->visible) {
            if (keycode==GLFW_KEY_ESCAPE) radio->visible=false;
            return;
        }
        if (keycode==GLFW_KEY_SPACE) info.paused=!info.paused;
        if (keycode==GLFW_KEY_F1) { info.debug=!info.debug; info.inspector=false; }
        if (keycode==GLFW_KEY_F3) { info.inspector=!info.inspector; info.debug=false; }
        if (keycode>=GLFW_KEY_1 && keycode<=GLFW_KEY_8 &&
            std::size_t(keycode-GLFW_KEY_1)<resources.game().map().flights.size()) {
            info.selected=static_cast<unsigned>(keycode-GLFW_KEY_1+1);
            info.inspector=true;
            info.debug=false;
        }
        if (keycode==GLFW_KEY_F4) {
            if (resources.game().drill()) resources.game().take_control();
            else {
                restart=play_drill=info.inspector=true;
                play_demo=info.debug=false;
                info.selected=1;
            }
        }
        if (keycode==GLFW_KEY_F2) {
            info.view=static_cast<sentinel::gfx::View>((static_cast<int>(info.view)+1)%3);
        }
        if (keycode==GLFW_KEY_F5) reload=true;
        if (keycode==GLFW_KEY_R) { restart=true; play_demo=play_drill=false; }
        if (keycode==GLFW_KEY_F6) {
            if (resources.game().playing_demo() && !resources.game().drill()) resources.game().take_control();
            else { restart=play_demo=true; play_drill=info.inspector=false; }
        }
        if (keycode==GLFW_KEY_N) { info.paused=true; single=true; }
        if (keycode==GLFW_KEY_E) input.interact=true;
        if (keycode==GLFW_KEY_Q) input.lure=true;
        if (keycode==GLFW_KEY_LEFT_SHIFT || keycode==GLFW_KEY_RIGHT_SHIFT) input.dash=true;
    }
    void open_scene(const fs::path& name) {
        auto doc=studio::read_document(name);
        resources.use_scene(std::move(doc.map),compile_rules(doc.graph.rules()),std::move(doc.script));
    }
    void reset() {
        if (radio) radio->panel.reset();
        resources.reset(play_demo);
        if (play_drill) resources.game().start_drill();
        info.paused=restart=single=false;
        input={};
    }
    void run(GLFWwindow* window) {
        glfwSetWindowUserPointer(window,this);
        glfwSetKeyCallback(window,[](GLFWwindow* w,int key,int,int action,int) {
            if (action != GLFW_PRESS) return;
            auto& app=*static_cast<Client*>(glfwGetWindowUserPointer(w));
            if (key==GLFW_KEY_ESCAPE && !(app.radio && app.radio->visible))
                glfwSetWindowShouldClose(w,GLFW_TRUE);
            app.key(key);
        });
        glfwSetMouseButtonCallback(window,[](GLFWwindow* w,int button,int action,int) {
            if (button!=GLFW_MOUSE_BUTTON_LEFT || action!=GLFW_PRESS) return;
            double x{},y{};
            int width{},height{};
            glfwGetCursorPos(w,&x,&y);
            glfwGetWindowSize(w,&width,&height);
            const double scale=std::min(width/1600.0,height/1000.0);
            if (x>width-76*scale && y<82*scale) static_cast<Client*>(glfwGetWindowUserPointer(w))->key(GLFW_KEY_SPACE);
        });
        glfwSetWindowFocusCallback(window,[](GLFWwindow* w,int focused) {
            if (!focused) static_cast<Client*>(glfwGetWindowUserPointer(w))->info.paused=true;
        });
        radio=std::make_unique<Radio>(window,true);
        glfwShowWindow(window);
        auto previous=Clock::now(), fps_start=previous, poll=previous, message=previous;
        int frames=0;
        while (!glfwWindowShouldClose(window)) {
            glfwPollEvents();
            int width{},height{};
            glfwGetFramebufferSize(window,&width,&height);
            if (width<=0 || height<=0 || glfwGetWindowAttrib(window,GLFW_ICONIFIED)) {
                glfwWaitEventsTimeout(0.1);
                previous=Clock::now();
                continue;
            }
            const auto now=Clock::now();
            auto elapsed=std::chrono::duration_cast<std::chrono::nanoseconds>(now-previous);
            previous=now;
            if (now-fps_start>=500ms) {
                info.fps=int(std::round(frames/std::chrono::duration<double>(now-fps_start).count()));
                fps_start=now;
                frames=0;
            }
            try {
                if (!resources.pending() && (reload || now-poll>=750ms)) {
                    poll=now;
                    if (reload || resources.modified()) {
                        resources.request(reload);
                        info.state=Diagnostic::State::loading;
                    }
                }
                if (resources.ready()) {
                    const auto* previous_game=&resources.game();
                    resources.finish();
                    if (&resources.game()!=previous_game) radio->panel.reset();
                    info.state=Diagnostic::State::published;
                    message=now;
                    glfwSetWindowTitle(window,"Sentinel Engine   /   RELAY 07   -   中继站行动");
                } else if (!resources.pending() && now-message>=2100ms) {
                    info.state=Diagnostic::State::normal;
                }
            } catch (const std::exception& error) {
                info.state=Diagnostic::State::failed;
                glfwSetWindowTitle(window,("Asset rejected | " + std::string(error.what())).c_str());
                message=now;
                poll=now+2s;
            }
            reload=false;
            if (restart) {
                reset();
                elapsed=0ns;
            }
            auto down=[window](int a,int b) {
                return float(glfwGetKey(window,a)==GLFW_PRESS || glfwGetKey(window,b)==GLFW_PRESS);
            };
            input.movement={down(GLFW_KEY_D,GLFW_KEY_RIGHT)-down(GLFW_KEY_A,GLFW_KEY_LEFT),
                            down(GLFW_KEY_S,GLFW_KEY_DOWN)-down(GLFW_KEY_W,GLFW_KEY_UP)};
            if (radio->visible) input={};
            if (length(input.movement)>0 || input.dash || input.interact || input.lure) resources.game().take_control();
            if (resources.game().drill()) elapsed/=2;
            if (single) resources.game().step(input);
            else if (!info.paused) resources.game().advance(elapsed,input);
            input={};
            single=false;
            draw(width,height);
            glfwSwapBuffers(window);
            ++frames;
            if (info.paused || resources.game().progress().won) glfwWaitEventsTimeout(0.04);
        }
    }

    Resources resources;
    Hud hud;
    Renderer graphics;
    Diagnostic info;
    std::unique_ptr<Radio> radio;
private:
    bool reload{}, restart{}, single{}, play_demo{}, play_drill{};
    Input input;
};

// GPU testing writes only into a new private fixture. Never patch live art.
struct Fixture {
    const std::array<const char*,5> files{"scene.vert","scene.frag","grade.frag","sector.map","deck.ppm"};
    fs::path root;
    explicit Fixture(const fs::path& source) {
        root=fs::current_path()/("relay-gpu-"+std::to_string(std::random_device{}()));
        if (!fs::create_directory(root)) throw std::runtime_error("cannot create GPU fixture");
        for (auto name : files) fs::copy_file(source/name,root/name);
    }
    ~Fixture() {
        std::error_code ec;
        for (auto name : files) fs::remove(root/name,ec);
        fs::remove(root,ec);
    }
};

void check(bool ok,const char* failure) {
    if (!ok) throw std::runtime_error(failure);
}

void smoke(GLFWwindow* window,const fs::path& root,std::ostream& log) {
    Fixture scratch(root);
    Client app(scratch.root);
    auto& content=app.resources;
    log<<"GPU "<<glGetString(GL_RENDERER)<<" | "<<glGetString(GL_VERSION)<<'\n';
    app.draw(800,500);
    const auto first=app.graphics.read_rgba();
    const auto shadow=app.graphics.nearest_shadow_depth();
    check(shadow>0 && shadow<1,"empty shadow framebuffer");
    std::size_t light=0;
    for (std::size_t i=0;i<first.size();i+=4) if (first[i]>125 || first[i+1]>125) ++light;
    check(light>8000 && light<390000,"blank or saturated frame");
    for (int i=0;i<60;++i) content.game().step({{1,0}});
    app.draw(800,500);
    const auto moved=app.graphics.read_rgba();
    check(moved!=first,"moving scene has identical pixels");
    check(app.info.draws.calls==8 && app.info.draws.instances>300,"instancing regression");
    app.key(GLFW_KEY_F2);
    app.draw(800,500);
    const auto normals=app.graphics.read_rgba();
    app.key(GLFW_KEY_F2);
    app.draw(800,500);
    const auto shadows=app.graphics.read_rgba();
    const auto center=static_cast<std::size_t>((250*800+400)*4);
    check(normals[center+1]>240 && normals[center+1]>normals[center] &&
          shadows[center+1]==shadows[center] && normals!=shadows,"normal or shadow view incorrect");
    app.key(GLFW_KEY_F2);
    log<<"draw_calls="<<app.info.draws.calls<<" instances="<<app.info.draws.instances
       <<" msaa="<<app.info.draws.msaa<<" samples, shadow_min="<<shadow<<" lit_pixels="<<light<<'\n';
    const auto* old=&content.pipeline();
    const auto version=content.stats().publications;
    const auto bad=scratch.root/"scene.frag";
    std::ofstream(bad)<<"#version 330 core\ninvalid_shader!\n";
    check(content.modified(),"modified asset not detected");
    content.request(false);
    bool rejected=false;
    try { content.finish(); } catch (const std::runtime_error&) { rejected=true; }
    check(rejected && &content.pipeline()==old && content.stats().publications==version,"bad GPU transaction");
    app.draw(800,500);
    check(app.graphics.read_rgba()==moved,"failed reload changed frame");
    fs::copy_file(root/"scene.frag",bad,fs::copy_options::overwrite_existing);
    content.request(true);
    content.finish();
    check(content.stats().publications==version+1 && content.game().stats().ticks==60,"lost gameplay on shader reload");
    std::ofstream(scratch.root/"sector.map",std::ios::app)<<"\n# changed map\n";
    content.request(false);
    content.finish();
    check(content.game().stats().ticks==0 && content.stats().cache_hits>=4,"map reload or caching failed");
    app.key(GLFW_KEY_F1);
    glfwSetWindowSize(window,1024,640);
    glfwPollEvents();
    int w{}, h{};
    glfwGetFramebufferSize(window,&w,&h);
    check(w==1024 && h==640,"native framebuffer did not resize");
    app.draw(w,h);
    check(app.graphics.read_rgba().size()==1024*640*4,"resize readback size");
    glfwSwapBuffers(window);
    app.key(GLFW_KEY_F1);
    app.key(GLFW_KEY_F4);
    app.reset();
    for (int i=0;i<128;++i) content.game().step({});
    check(content.game().squad().contact() && content.game().squad().contact()->observation.source==ai::Source::visual,
          "missing visual contact in AI playback");
    app.draw(w,h);
    const auto first_guard=app.graphics.read_rgba();
    app.key(GLFW_KEY_3);
    app.draw(w,h);
    const auto third_guard=app.graphics.read_rgba();
    check(app.info.inspector && app.info.selected==3 && first_guard!=third_guard,
          "changing inspected guard did not affect frame");
    app.key(GLFW_KEY_F3);
    app.draw(w,h);
    check(app.graphics.read_rgba()!=third_guard,"AI overlay did not toggle");
    app.key(GLFW_KEY_F3);
    app.key(GLFW_KEY_N);
    content.game().step({});
    app.draw(w,h);
    check(app.info.paused && app.info.inspector && content.game().stats().ticks==129,
          "paused guard step failed");
    app.key(GLFW_KEY_SPACE);
    app.key(GLFW_KEY_F3);
    log<<"ai_inspector=yes agents="<<content.game().map().flights.size()<<" grid="
       <<content.game().grid().width()<<"x"<<content.game().grid().height()
       <<" plans="<<content.game().telemetry().plans<<" step="<<content.game().stats().ticks<<'\n';
    content.reset(true);
    int frames=0;
    while (content.game().playing_demo() && frames<150) {
        content.game().advance(100ms,{});
        if (frames%5==0 || content.game().progress().won) {
            app.draw(w,h);
            glfwSwapBuffers(window);
            glfwPollEvents();
        }
        ++frames;
    }
    check(content.game().progress().won && content.game().pilot().captures==0,"mission replay failed");
    log<<"mission=complete powered="<<content.game().progress().count()
       <<" ticks="<<content.game().mission_ticks()<<" captures="<<content.game().pilot().captures<<'\n';
    studio::Document doc{content.game().map()};
    doc.map.flights.at(0).tuning.sensor.range=8;
    doc.graph.get(11).operation=int(Task::scan);
    doc.graph.get(2).linked=false;
    doc.script=Script{"if tick==1 then emit('award', 77) end",90};
    const auto scene=scratch.root/"override.json";
    studio::write_document(scene,doc);
    app.open_scene(scene);
    fs::remove(scene);
    content.reset();
    content.game().step({});
    check(content.game().director().ledger().points==77,"scene script not restored after reset");
    log<<"script_scene=v2 reset=ok points=77\n";
    check(content.game().behavior().program()[0].children.size()==4,"custom rule count");
    content.game().entities().each<Drone>([](sentinel::Entity,const Drone& d) {
        if (d.id==1) check(d.flight.tuning.sensor.range==8 && d.intent.action==Action::scan,
                           "editor scene and player disagree");
    });
    app.key(GLFW_KEY_F3);
    app.draw(w,h);
    log<<"json_scene=loaded reset=retained authored_action=scan range=8\n";
    app.radio=std::make_unique<Radio>(window,false);
    app.key(GLFW_KEY_F9);
    auto& talk=app.radio->panel.talk;
    talk.model(false);
    talk.ask(content.game(),"请修复 B 站");
    check(talk.pending()==Goal::b && !content.game().partner().active,"unexpected automatic dispatch");
    talk.confirm(content.game());
    app.key(GLFW_KEY_R);
    app.draw(w,h);
    for (int i=0;i<580 && content.game().partner().busy();++i) content.game().step({});
    app.draw(w,h);
    check(content.game().progress().powered[1] && talk.memory().notes().size()==1,"radio job failed");
    app.key(GLFW_KEY_ESCAPE);
    check(!app.radio->visible,"escape did not close radio");
    log<<"partner_ui=yes proposal=B confirmed=yes memory=1\n";
    check(glGetError()==GL_NO_ERROR,"GL error after smoke");
    log<<"normal_view=yes shadow_view=yes reload_rejected=yes old_frame_identical=yes recovered=yes resize=yes GL_errors=0\n";
}

int entry(int argc,wchar_t** argv) {
    const std::wstring_view option=argc>1?argv[1]:L"";
    const bool testing=option==L"--smoke";
    const bool ai_preview=option==L"--ai-snapshot";
    const bool radio_preview=option==L"--npc-snapshot";
    const bool preview=radio_preview || option==L"--snapshot" || option==L"--debug-snapshot" || ai_preview;
    const bool custom=option==L"--scene" && argc==3;
    if (argc>1 && !((testing && argc<=3) || (preview && argc==3) || custom)) return 2;
    const auto root=locate_assets();
    Window window(argc>1 && !custom);
    if (testing) {
        std::ostringstream report;
        smoke(window.handle,root,report);
        if (argc==3) {
            std::ofstream out{fs::path(argv[2])};
            if (!(out<<report.str())) return 3;
        }
    } else {
        Client app(root);
        if (custom) app.open_scene(argv[2]);
        if (preview) {
            if (ai_preview) { app.key(GLFW_KEY_F4); app.reset(); app.key(GLFW_KEY_3); }
            if (radio_preview) {
                app.radio=std::make_unique<Radio>(window.handle,false);
                app.key(GLFW_KEY_F9);
                auto& talk=app.radio->panel.talk;
                auto& game=app.resources.game();
                talk.ask(game,"记住 叫我北辰");
                talk.ask(game,"请恢复全部中继站的供电");
                while (talk.busy()) { talk.update(game); std::this_thread::sleep_for(1ms); }
                check(talk.pending()==Goal::all,"expected all");
                talk.confirm(game);
                for (int i=0;i<403;++i) { game.step({}); talk.update(game); }
            } else for (int i=0;i<(ai_preview?128:96);++i) app.resources.game().step({});
            app.info.debug=option==L"--debug-snapshot";
            app.draw(1600,1000);
            app.draw(1600,1000);
            write_png(fs::path(argv[2]),app.graphics.read_rgba(),1600,1000);
        } else app.run(window.handle);
    }
    return 0;
}
} // namespace
} // namespace relay

int WINAPI wWinMain(HINSTANCE,HINSTANCE,PWSTR,int) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    int argc{};
    auto* args=CommandLineToArgvW(GetCommandLineW(),&argc);
    if (!args) return 1;
    int result=1;
    try { result=relay::entry(argc,args); }
    catch (const std::exception& error) {
        if (argc==1 || (argc>1 && std::wstring_view(args[1])==L"--scene"))
            MessageBoxA(nullptr,error.what(),"Sentinel | Relay 07",MB_OK|MB_ICONERROR);
        else {
            const auto handle=GetStdHandle(STD_ERROR_HANDLE);
            const std::string msg=std::string(error.what())+"\n";
            DWORD written{};
            if (handle && handle!=INVALID_HANDLE_VALUE) WriteFile(handle,msg.data(),static_cast<DWORD>(msg.size()),&written,nullptr);
            if (argc==3 && std::wstring_view(args[1])==L"--smoke") {
                std::ofstream{std::filesystem::path(args[2])}<<msg;
            }
        }
    }
    LocalFree(args);
    return result;
}
