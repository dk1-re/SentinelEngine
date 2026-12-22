#pragma once
#include "dialogue.hpp"

namespace relay::npc {
class Panel {
public:
    explicit Panel(bool interactive);
    void reset();
    void draw(Game& game,bool vertical=false);
    Dialogue talk;
    std::array<float,2> entry_point{},confirm_point{};
private:
    void ledger(const Game& game);
    void plan(const Partner& bot);
    void radio(Game& game);
    std::array<char,385> input_{};
    std::size_t seen_{};
    bool erase_{};
};
} // namespace relay::npc
