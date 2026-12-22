#pragma once
#include "front/battle.hpp"
#include <deque>

namespace front::duo {
constexpr unsigned max_age=15,deadline=5400;
constexpr int repair_time=90;
constexpr float repair_radius=2.35f;
constexpr unsigned enemies=7;
struct Pilot {
    Agent body;
    Vec thrust{},center{};
    int dash{},pulse{},repair{};
    unsigned damage{},hits{},shots{};
};
struct State {
    std::array<Pilot,2> pilots;
    std::array<Agent,enemies> guards;
    unsigned tick{},combos{},rewinds{},oldest{};
    Result result{};
    bool reinforced{};
    unsigned escorts() const;
    bool shield() const {return escorts()>0;}
};
struct Map {
    Level level;
    Space world;
    sentinel::ai::NavGrid nav;
    Map();
};
struct Command {unsigned sequence{},view{}; Input input;};
void predict(Pilot& pilot,const Space& world,Input input);
void repair(Pilot& pilot,const Agent& buddy,const Space& world);
Input automatic(const Map& map,const State& state,unsigned slot);
struct History {
    struct Sample {unsigned tick{};std::array<Vec,enemies> poses{};};
    std::deque<Sample> frames;
    void save(const State& state);
    const Sample& rewind(unsigned requested) const;
};
class Raid {
public:
    explicit Raid(const Map& map);
    void step(const std::array<Command,2>& inputs);
    const State& state() const {return now_;}
private:
    void fire(unsigned index,unsigned view);
    void enemy(Agent& a);
    void damage(unsigned slot,Agent& a,int amount);
    const Map& map_;
    State now_;
    History past_;
    std::array<Vec,enemies> waypoint_{};
    std::array<unsigned,enemies> birth_{};
    std::array<std::array<unsigned,2>,enemies> recent_{};
};
} // namespace front::duo
