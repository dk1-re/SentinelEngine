#include "resources.hpp"

namespace relay {
namespace {
constexpr std::array keys{"sector.map", "scene.vert", "scene.frag", "grade.frag", "deck.ppm"};
}

Resources::Resources(std::filesystem::path root) : store_(std::move(root),workers_) {
    request(false);
    finish();
}

bool Resources::request(bool force) {
    if (pending()) return false;
    std::vector<sentinel::assets::Ticket> next;
    for (const auto* key : keys) next.push_back(store_.request(key,force));
    loads_ = std::move(next);
    return true;
}

bool Resources::modified() const {
    return std::any_of(keys.begin(),keys.end(),[this](auto key) { return store_.changed(key); });
}

bool Resources::ready() const {
    return pending() && std::all_of(loads_.begin(),loads_.end(),[](const auto& t) { return t.ready(); });
}

void Resources::finish() {
    if (!pending()) throw std::logic_error("no resource batch");
    auto batch = std::exchange(loads_,{});
    const auto layout = batch[0].get();
    const auto previous = store_.current(keys[0]);
    std::unique_ptr<Game> game;
    std::unique_ptr<Stage> stage;
    if (!override_ && (!previous || previous->bytes != layout->bytes)) {
        game = std::make_unique<Game>(parse_map(layout->bytes));
        stage = std::make_unique<Stage>(game->map());
    }
    const auto paint = sentinel::assets::decode_ppm(batch[4].get()->bytes);
    const sentinel::gfx::Sources inputs{batch[1].get()->bytes,batch[2].get()->bytes,batch[3].get()->bytes,paint};
    auto gpu = std::make_unique<sentinel::gfx::Pipeline>(inputs);
    store_.publish(batch);
    if (game) {
        game_.swap(game);
        stage_.swap(stage);
    }
    pipeline_.swap(gpu);
}

void Resources::use_scene(Map layout,std::shared_ptr<const Tree> behavior,std::optional<Script> script) {
    validate_map(layout);
    if (!behavior) throw std::invalid_argument("missing behavior tree");
    auto next_game=std::make_unique<Game>(std::move(layout),false,behavior);
    if (script && !next_game->reload(*script)) throw std::invalid_argument(next_game->director().error());
    auto next_stage=std::make_unique<Stage>(next_game->map());
    game_.swap(next_game);
    stage_.swap(next_stage);
    override_=std::move(behavior);
    script_=std::move(script);
}

void Resources::reset(bool demo) {
    auto fresh=std::make_unique<Game>(game_->map(),demo,override_);
    if (script_ && !fresh->reload(*script_)) throw std::invalid_argument(fresh->director().error());
    game_=std::move(fresh);
}
} // namespace relay
