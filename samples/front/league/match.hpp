#pragma once
#include "duel.hpp"
#include "sentinel/ai/policy.hpp"
#include <filesystem>
#include <vector>

namespace front::league {
namespace fs=std::filesystem;
using Policy=sentinel::ai::MaskedPolicy<features,48,moves>;
Policy load(const fs::path& path);
struct Controller {
    const Policy* policy{};
    Script script=Script::keeper;
    Policy::Prediction decide(const State& s,int side) const;
};
struct Frame {
    State state;
    Transition turn{};
    std::array<Policy::Prediction,2> info{};
};
using Replay=std::vector<Frame>;
Replay play(Rules rules,Controller blue,Controller violet);
void write(std::ostream& out,const Replay& match);
Replay read(std::istream& input);
Replay replay_file(const fs::path& path);
struct Results {
    int wins{},draws{},losses{},turns{},points{},damage{},timeouts{};
    int games() const {return wins+draws+losses;}
    void add(const State& state,int side);
};
Results series(Controller candidate,Controller rival,Rules start,int pairs);
} // namespace front::league
