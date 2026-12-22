#pragma once
#include <array>
#include <cstdint>
#include <string_view>

namespace front::league {
constexpr int width=13,height=9,cells=width*height,maps=5,turn_limit=48;
constexpr int moves=6,features=32,max_hp=12;
enum class Move : int {claim,hunt,evade,fire,guard,pulse};
enum class Outcome : int {active,blue,violet,draw};
enum class Script : int {random,rush,keeper,duelist};
constexpr std::array<std::string_view,6> names{"claim","hunt","evade","fire","guard","pulse"};
constexpr std::array<std::string_view,4> opponents{"random","rush","keeper","duelist"};
constexpr int cell(int x,int y){return y*width+x;}
constexpr int x(int id){return id%width;}
constexpr int y(int id){return id/width;}
constexpr int square(int a){return a*a;}
constexpr int range2(int a,int b){return square(x(a)-x(b))+square(y(a)-y(b));}
struct Board {
    std::array<bool,cells> wall{};
    std::array<std::array<unsigned char,cells>,cells> steps{};
    std::array<std::array<bool,cells>,cells> sight{};
    explicit Board(int map);
};
const Board& board(int map);
struct Rules {
    std::uint32_t seed=1;
    int map=0,goal=9;
    bool operator==(const Rules&) const=default;
};
struct Mech {
    int at{},hp=max_hp,score{},gun{},guard{},pulse{};
    Move previous=Move::claim;
    bool operator==(const Mech&) const=default;
};
struct State {
    Rules rules;
    int turn{},beacon{};
    std::array<Mech,2> mech;
    Outcome outcome=Outcome::active;
    bool operator==(const State&) const=default;
};
struct Transition {
    std::array<Move,2> actions;
    std::array<int,2> damage{},points{};
    std::array<bool,2> reflected{};
    bool collision{},relocated{};
    float reward{}; // blue perspective, violet receives the exact negative
};
using Mask=std::array<int,moves>;
using Observation=std::array<float,features>;
State reset(Rules rules);
Mask legal(const State& s,int side);
Observation observe(const State& s,int side);
Transition step(State& s,std::array<Move,2> actions);
Move scripted(const State& s,int side,Script policy);
std::uint64_t digest(const State& s);
inline int result(const State& s,int side) {
    if (s.outcome==Outcome::active || s.outcome==Outcome::draw) return 0;
    return int(s.outcome)==side+1?1:-1;
}
} // namespace front::league
