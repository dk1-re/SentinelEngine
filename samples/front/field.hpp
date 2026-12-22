#pragma once
#include "sentinel/ecs/registry.hpp"
#include "sentinel/core/slot_pool.hpp"
#include "sentinel/physics/space.hpp"
#include <array>
#include <span>
#include <string_view>

namespace front {
using sentinel::physics::Vec;
enum class Solver { scan, grid, parallel };

struct Fighter {
    Vec at{},axis{};
    int hp{},cooldown{},respawn{},flash{};
    unsigned side{};
    bool operator==(const Fighter&) const=default;
};
struct Pulse {
    Vec start,end;
    unsigned side,life;
    bool lethal;
    bool operator==(const Pulse&) const=default;
};
struct Counters {
    unsigned step{};
    std::array<unsigned,2> kills{},active{};
    std::uint64_t queries{},shots{};
    bool operator==(const Counters&) const=default;
};
class Field {
public:
    static constexpr unsigned limit=4096;
    explicit Field(unsigned count,std::size_t pool_size=0);
    void step(Solver mode,sentinel::JobPool* jobs=nullptr);
    std::span<const Fighter> units() const {return snapshot_;}
    Vec half_size() const {return half_;}
    const auto& counters() const {return counters_;}
    const auto& beams() const {return beams_;}
    std::uint64_t digest() const;
private:
    struct Order {
        Vec velocity{},aim{};
        int target=-1;
        unsigned tests{};
    };
    Fighter spawn(unsigned index,unsigned wave) const;
    int cell(Vec p) const;
    void plan(unsigned index,const Fighter& self,Order& move,bool all) const;
    sentinel::Registry ecs_;
    std::vector<Fighter> snapshot_;
    std::vector<int> first_,next_,damage_;
    sentinel::SlotPool<Pulse> beams_;
    Vec half_;
    int rows_{},columns_{},stride_{};
    Counters counters_;
};
int field_cli(bool stress,int argc,char** argv);
int field_trace();
} // namespace front
