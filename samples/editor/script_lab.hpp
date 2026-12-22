#pragma once
#include "document.hpp"
#include "relay/stage.hpp"
#include <imgui.h>

namespace studio {
class Editor;
class ScriptLab {
public:
    ScriptLab(const Document& doc,const fs::path& root);
    bool frame(Editor& app,std::chrono::nanoseconds elapsed);
    const Game& game() const { return *play_; }
    void advance(unsigned steps);
    bool apply(Script spec);
    void preset(bool fast);
    void pause() { paused_=true; }
    bool modified() const { return manual_ && (buffer_.data()!=baseline_.source || period_!=baseline_.period); }
    const std::string& status() const { return message_; }
private:
    void reset(const Script& script);
    void source(const Script& script);
    void update_watch(std::chrono::nanoseconds elapsed);
    void controls(Editor& app,ImVec2 area);
    void viewport(Editor& app,ImVec2 area);
    void profile(Editor& app,ImVec2 area);
    void notice(std::string message,bool error=false);
    void trace();
    Map map_;
    std::shared_ptr<const Tree> tree_;
    Stage stage_;
    fs::path root_;
    std::unique_ptr<Game> play_;
    ScriptWatch watcher_;
    std::chrono::nanoseconds poll_{};
    std::array<char,sentinel::script::Program::max_bytes+1> buffer_{};
    int period_=120;
    bool manual_{};
    Script baseline_;
    unsigned faults_{};
    bool paused_{},editing_{},warning_{},fast_{},embedded_{};
    std::string message_;
};
} // namespace studio
