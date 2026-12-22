#pragma once

#include "document.hpp"
#include "relay/resources.hpp"
#include "npc/panel.hpp"
#include "traffic_lab.hpp"
#include "script_lab.hpp"

#include <glad/gl.h>
#include <GLFW/glfw3.h>
#include <imgui.h>

#include <array>
#include <deque>
#include <unordered_map>

namespace studio {
namespace gfx=sentinel::gfx;
namespace ui=ImGui;
using V=ImVec2;
using Color=ImU32;
namespace hue {
constexpr Color bg=IM_COL32(16,22,31,255), panel=IM_COL32(24,31,43,255),
    bar=IM_COL32(30,40,54,255), line=IM_COL32(49,64,83,255),
    white=IM_COL32(232,239,249,255), muted=IM_COL32(151,169,191,255),
    mint=IM_COL32(78,232,194,255), gold=IM_COL32(255,198,99,255),
    red=IM_COL32(255,116,109,255), blue=IM_COL32(109,184,255,255),
    violet=IM_COL32(186,151,255,255), fill_on=IM_COL32(32,68,75,255);
}
inline constexpr std::array block_names{"冷却机组","信号塔","集装箱","货箱","隔断"};
inline constexpr std::array check_names{"目击已确认","收到支援令","丢失目标","发现声源","无条件","目击证据","共享情报"};
inline constexpr std::array task_names{"追踪目标","协同拦截","分区搜索","调查声源","航线巡逻","原地扫描"};
inline constexpr std::array action_names{"巡逻","调查","追踪","侧翼包抄","拦截","搜索","扫描"};
inline constexpr std::array panel_names{"场景层级","关卡视口","属性检查器","行为树","资源浏览器","性能分析","控制台","青羽通讯"};
inline constexpr std::array tools{"移动","旋转","缩放"};
inline ImVec4 rgba(Color c) { return ui::ColorConvertU32ToFloat4(c); }
inline std::string utf8(const fs::path& path) {
    const auto bytes=path.u8string();
    return std::string(bytes.begin(),bytes.end());
}
inline void label(const char* s,Color c=hue::muted) { ui::TextColored(rgba(c),"%s",s); }

std::string name_of(const Map& m,Selection s);
const Drone* find_guard(const Game& game,Selection selected);
void theme();
void section(const char* text);
void glyph(ImDrawList* list,V center,Object kind,Color color);
bool chip(const char* title,bool active=false,float width=0);
void remember(std::unordered_map<std::string,V>& marks,const std::string& key);

struct Surface {
    GLuint framebuffer{},texture{};
    int width{},height{};
    void resize(int w,int h);
    ~Surface();
};
struct Manipulation {
    Selection target;
    Vec start{},position{},bound{},end{};
    float heading{};
    bool endpoint{};
    int turns{};
    std::uint64_t gesture{};
};
struct ConsoleItem { std::string message; Color color; };
class Editor {
    friend class TrafficLab;
    friend class ScriptLab;
public:
    void scripts();
    ScriptLab* script_lab() { return scripts_.get(); }
    void laboratory();
    TrafficLab* lab() { return lab_.get(); }
    Editor(GLFWwindow* win,const fs::path& assets,bool interactive);
    void partner(bool demo=true);
    relay::npc::Dialogue& dialogue() { return radio_.talk; }
    void frame(std::chrono::nanoseconds elapsed);
    bool discard();
    bool discard_script();
    void open(const fs::path& path);
    void play(bool exercise);
    void example_frame();
    void show_tab(int index) { focus_=index; }
    void finish();
    void choose(Selection s);
    Session& session() { return session_; }
    const auto& marks() const { return marks_; }
    const auto& counters() const { return counters_; }
    const auto& surface() const { return surface_; }
    Selection selected() const { return selection_; }
    int selected_node() const { return node_; }
    std::size_t errors() const { return errors_; }

private:
    void dock();
    void toolbar();
    void hierarchy();
    void inspector();
    void view();
    void graph();
    void node_properties();
    void assets();
    void profiler();
    void console();
    void status();
    void keys();
    void file(bool save,bool as=false);
    void remove();
    void add(int prototype,Vec point);
    void history(bool forward);
    void log(std::string message,Color tint=hue::mint);
    void record(const char* key);
    void change(const char* name,const std::function<void(Document&)>& edit,std::uint64_t gesture=0);
    template<class Fn>
    bool attempt(Fn&& fn) {
        try { fn(); return true; }
        catch (const std::exception& e) { log(e.what(),hue::red); return false; }
    }
    void draw_rows(const Map& m,Object type,std::size_t count,const char* group);
    bool drag(const char* text,float& value,float lo,float hi,float speed=0.025f,const char* fmt="%.2f");
    void start_gesture();
    std::uint64_t gesture() { return ++sequence_; }
    [[nodiscard]] bool editing() const { return session_.mode()==Mode::editing; }
    GLFWwindow* win_;
    fs::path root_;
    Resources source_;
    Session session_;
    relay::npc::Panel radio_;
    gfx::Renderer renderer_;
    gfx::DrawStats counters_;
    gfx::View shading_{gfx::View::lit};
    Surface surface_;
    std::unique_ptr<Stage> stage_;
    std::unique_ptr<TrafficLab> lab_;
    std::unique_ptr<ScriptLab> scripts_;
    std::uint64_t staged_{},sequence_{},property_gesture_{};
    Selection selection_{Object::guard,0};
    int node_{},tool_{},placement_{-1},drag_node_{},link_{},focus_{};
    V node_offset_{},pan_{},graph_pan_{};
    std::uint64_t graph_gesture_{};
    std::optional<Manipulation> drag_;
    float zoom_{1},graph_zoom_{1};
    bool reset_dock_{true},snap_{},show_paths_{true},colliders_{},show_names_{true};
    std::array<char,120> filter_{};
    std::deque<ConsoleItem> messages_;
    std::unordered_map<std::string,V> marks_;
    std::size_t errors_{};
    std::array<float,180> samples_{};
    int sample_{};
    float cpu_ms_{},sim_ms_{};
};
} // namespace studio
