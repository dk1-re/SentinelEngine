#pragma once
#include "presentation.hpp"
#include "duo/session.hpp"
#include "tactics/director.hpp"
#include "sentinel/core/fixed_clock.hpp"
#include "sentinel/runtime/samples.hpp"
#include <imgui.h>

namespace front {
enum class Page { hangar,live,paused,result,range,duo,academy };
struct Meter {
    using History=sentinel::Samples<150>;
    History simulation,prepare,submit,gpu,shadow,main,post;
    std::uint64_t after{};
};
struct TacticalRun {
    tactics::Brain brain;
    tactics::Director director;
    tactics::Driver pilot;
    bool custom{};
    static constexpr float panel_width=422;
};
class Game {
public:
    Game(const fs::path& root,fs::path save_path,bool testing);
    void coop(std::optional<duo::Endpoint> remote={},bool bot=false,unsigned profile=0);
    const auto& match() const {return *match_;}
    bool online() const {return page_==Page::duo;}
    void academy(const fs::path& policy={},const fs::path& replay={});
    const league::Lab& lab() const {return *lab_;}
    void tactics_trial(const fs::path& policy={});
    const auto& trial() const {return *trial_;}
    bool driving() const {return demo_;}
    void launch(unsigned sector,bool demo,bool practice=false);
    void advance(unsigned count);
    void frame(std::chrono::nanoseconds delta,int w,int h,ImFont* title);
    bool quit() const {return quit_;}
    Page page() const {return page_;}
    const Battle& battle() const {return *current_;}
    gfx::Renderer& renderer() {return graphics_;}
    gfx::DrawStats stats() const {return stats_;}
    void material_test(int w,int h);
    void range(unsigned agents=512);
    void benchmark(const fs::path& output,int width,int height);
    const auto& field() const {return *field_;}
    const auto& meter() const {return meter_;}
    auto census() const {return stage_->census();}
    bool gpu() const {return stage_->gpu();}
    void focus_lost();
private:
    void step(Input input);
    void menu(ImFont* title);
    void hud(ImFont* title);
    void link_command(std::chrono::nanoseconds delta,int width,int height);
    void link_hud(ImFont* title);
    void league_command(std::chrono::nanoseconds delta);
    void league_hud(ImFont* title);
    void restart_trial(unsigned sector,tactics::Mode mode,tactics::Pilot pilot,unsigned seed);
    bool trial_keys();
    void trial_hud(ImFont* title);
    void command(std::chrono::nanoseconds elapsed,int width,int height);
    void proceed();
    void instruments(ImFont* title);
    void range_command(std::chrono::nanoseconds delta);
    void reset_meter();
    fs::path save_path_;
    fs::path policies_;
    std::unique_ptr<league::Lab> lab_;
    std::unique_ptr<TacticalRun> trial_;
    std::unique_ptr<Stage> stage_;
    std::unique_ptr<gfx::Pipeline> pipeline_;
    gfx::Renderer graphics_;
    gfx::DrawStats stats_{};
    Missions levels_;
    std::unique_ptr<Battle> current_;
    std::unique_ptr<Field> field_;
    std::unique_ptr<sentinel::JobPool> workers_;
    std::unique_ptr<duo::Match> match_;
    std::optional<duo::Endpoint> remote_;
    bool network_panel_=true;
    Meter::History latency_,backlog_;
    unsigned long long traffic_{};
    float throughput_{};
    Options options_;
    Meter meter_;
    Solver solver_=Solver::parallel;
    bool hold_{},show_profile_{};
    std::size_t released_{};
    Record record_;
    sentinel::FixedClock clock_;
    Page page_=Page::hangar;
    gfx::View view_{};
    unsigned sector_{},index_{};
    bool demo_{},routes_{},quit_{},can_save_=true,dash_{},emp_{},trigger_{};
    bool practice_{},inspect_{};
    Action action_{};
    float time_{},finished_{};
    std::string message_;
};
} // namespace front
