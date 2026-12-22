#pragma once
#include "relay/traffic.hpp"
#include "relay/stage.hpp"
#include <deque>
#include <imgui.h>

namespace studio {
class Editor;
class TrafficLab {
public:
    explicit TrafficLab(const relay::Map& map);
    ~TrafficLab();
    bool frame(Editor& app,std::chrono::nanoseconds elapsed);
    void advance(unsigned ticks);
    void compare();
    bool measuring() const { return future_.valid(); }
    bool compared() const { return result_ && result_->equal; }
    const auto& scene() const { return run_; }
    void pause() { paused_=true; }
    float zoom() const { return zoom_; }
    std::size_t visible() const { return visible_; }
private:
    void viewport(Editor& app,ImVec2 area);
    void sidebar(Editor& app,ImVec2 area);
    void graph(ImVec2 area);
    void reset(std::size_t count);
    relay::Map map_;
    relay::Traffic run_;
    relay::Stage stage_;
    sentinel::JobPool pool_{4};
    sentinel::FixedClock clock_;
    relay::Solver solver_{relay::Solver::parallel};
    std::deque<sentinel::ai::CrowdStep> history_;
    std::optional<relay::Comparison> result_;
    std::stop_source stop_;
    std::future<relay::Comparison> future_;
    bool paused_{},arrows_{},heat_{};
    unsigned selected_{},speed_{1};
    float zoom_{1};
    ImVec2 pan_{};
    std::size_t visible_{};
    std::uint64_t dropped_{};
    std::string message_="左键移动选中的站点    /    右键设置绕行区    /    滚轮缩放    /    中键平移";
};
} // namespace studio
