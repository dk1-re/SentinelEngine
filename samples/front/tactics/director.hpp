#pragma once
#include "../battle.hpp"
#include "sentinel/ai/behavior.hpp"
#include "sentinel/ai/policy.hpp"
#include <optional>

namespace front::tactics {
constexpr unsigned interval=24,limit=2700;
using Policy=sentinel::ai::MaskedPolicy<24,48,5>;
constexpr std::array names{"roles","close","pincer","dodge","siege"};
enum class Mode { classic, shadow, hybrid, adaptive };
enum class Pilot { cadet, line, ace };
enum class Reason { classic, idle, offline, critical, unsure, actor };
constexpr std::array modes{"classic","shadow","hybrid","adaptive"};
constexpr std::array pilots{"cadet","line","ace"};
constexpr std::array reasons{"classic","idle","offline","critical","unsure","actor"};
struct Situation {
    Policy::Observation observation{};
    Policy::Mask mask{};
    int active{},visible{},nearby{},hp{},core{};
    bool defending{};
};
struct Decision {
    unsigned tick{};
    Situation scene{};
    Policy::Prediction prediction{};
    Reason reason{};
    Orders proposal{},applied{};
    bool inferred{};
};
struct Counters {
    unsigned samples{},inferred{},committed{},different{},fallback{},forced{},changes{},relief{},pressure{};
    std::array<unsigned,5> actions{};
};
struct Brain {
    std::optional<Policy> policy;
    bool missing{};
    static Brain load(const fs::path& file);
};
struct Regulator {
    int tempo{},damage{},last_hp=150,last_core=180;
    unsigned next=120,ready{};
    void update(unsigned tick,int hp,int core);
};
Situation sense(const Battle&);
Level variant(Level level,unsigned seed);
struct Driver {
    Pilot skill=Pilot::line;
    unsigned seed{},next{};
    Input cached{};
    std::optional<sentinel::ai::NavGrid> navigation{};
    Input act(const Battle& b);
};
// The behavior tree is shared. The execution record and clock belong to one battle.
class Director {
public:
    explicit Director(Mode mode=Mode::adaptive):mode_(mode){}
    Orders advance(const Battle&,const Brain&);
    Mode mode() const {return mode_;}
    const auto& last() const {return decision_;}
    const auto& stats() const {return counters_;}
    const auto& regulator() const {return regulator_;}
    const auto& history() const {return trail_;}
    static constexpr float threshold=.40f;
private:
    struct Context;
    using Tree=sentinel::ai::Behavior<Context>;
    static const Tree& program();
    Mode mode_;
    Decision decision_{};
    Tree::Execution tree_;
    Regulator regulator_;
    Counters counters_{};
    std::array<int,24> trail_{};
    unsigned next_{};
};
Missions missions(const fs::path& folder);
int cli(const fs::path& folder,int argc,char** argv);
} // namespace front::tactics
