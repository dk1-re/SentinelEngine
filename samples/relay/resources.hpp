#pragma once
#include "stage.hpp"

namespace relay {

// A frame can only observe an entire published set. CPU reads are staged on
// the job pool; parsing, validation and all OpenGL work run on this thread.
class Resources {
public:
    explicit Resources(std::filesystem::path root);
    bool request(bool force);
    [[nodiscard]] bool ready() const;
    [[nodiscard]] bool pending() const { return !loads_.empty(); }
    void finish();
    void reset(bool demo = false);
    void use_scene(Map layout,std::shared_ptr<const Tree> behavior,std::optional<Script> script={});
    [[nodiscard]] Game& game() const { return *game_; }
    [[nodiscard]] Stage& stage() const { return *stage_; }
    [[nodiscard]] const sentinel::gfx::Pipeline& pipeline() const { return *pipeline_; }
    [[nodiscard]] const auto& stats() const { return store_.stats(); }
    [[nodiscard]] bool modified() const;

private:
    sentinel::JobPool workers_{2};
    sentinel::assets::Store store_;
    std::vector<sentinel::assets::Ticket> loads_;
    std::unique_ptr<Game> game_;
    std::unique_ptr<Stage> stage_;
    std::shared_ptr<const Tree> override_;
    std::optional<Script> script_;
    std::unique_ptr<sentinel::gfx::Pipeline> pipeline_;
};
} // namespace relay
