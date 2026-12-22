#pragma once
#include "sentinel/ai/navigation.hpp"
#include "sentinel/assets/model.hpp"
#include <array>
#include <filesystem>
#include <string>

namespace front {
namespace fs=std::filesystem;
using namespace sentinel::physics;
namespace model=sentinel::model;
constexpr Box arena{{-13,-8},{13,8}};
constexpr float step_time=1.f/60;
constexpr int dash_delay=105, pulse_delay=300;
constexpr std::array action_names{"idle","walk","fire","dash","down"};
enum class Objective { clear,defend,overload };
enum class Role { pilot,hunter,flanker,gunner,warden };
enum class Action { idle,walk,fire,dash,down };
enum class Intent { seek,flank,aim,evade,stunned,defeat };
enum class Result { running,won,lost };
enum class Maneuver { roles, close, pincer, dodge, siege };
struct Orders {
    Maneuver tactic{};
    int tempo{}; // -1 / 0 / +1, changes future enemy telegraphs and recovery only
    bool operator==(const Orders&) const=default;
};
struct Spawn { Role role{}; Vec at{}; };
struct Level {
    std::string title;
    Objective task{};
    Vec start{};
    unsigned duration{};
    std::vector<Box> cover;
    std::vector<std::vector<Spawn>> waves;
};
using Missions=std::array<Level,3>;
Missions parse_levels(std::string_view text);
Space battlefield(const Level& level);
struct Record {
    std::array<int,3> best{};
    unsigned unlocked() const;
    void complete(unsigned sector,int score);
    bool operator==(const Record&) const=default;
};
Record read_save(const fs::path& name);
void save(const fs::path& name,const Record& record);
struct Animation {
    Action current{},previous{};
    unsigned elapsed{},past{};
    void set(Action next);
    model::Pose pose(const model::Model& mesh) const;
};
struct Agent {
    unsigned id{};
    Role role{};
    Vec pos{},facing{1,0},velocity{},target{},lock{};
    int hp{},maximum{},cooldown{},flash{},windup{},stun{},muzzle{},dash{},leg{};
    Intent intent{};
    unsigned recalc{};
    sentinel::ai::Path route{};
    Animation anim{};
    bool alive() const {return hp>0;}
    float radius() const {return role==Role::warden?.86f:role==Role::pilot?.48f:.43f;}
};
struct Input {
    Vec move{},aim{};
    bool fire{},dash{},pulse{};
};
struct Shot { Vec pos,velocity; bool friendly; int life,damage; };
struct Spark {
    glm::vec3 pos{},velocity{};
    int life{},total{};
    bool friendly{};
};
struct Stats {
    int kills{},fired{},hits{},received{},plans{},flanks{},volleys{},waves{},pulses{},emitted{},dodges{},blocked{};
};
class Battle {
public:
    explicit Battle(Level level);
    void step(Input input,Orders orders={});
    Input automatic(const sentinel::ai::NavGrid* pilot_grid=nullptr) const;
    const auto& agents() const {return foes_;}
    const auto& hero() const {return player_;}
    const auto& shots() const {return shots_;}
    const auto& level() const {return level_;}
    const auto& world() const {return world_;}
    const auto& stats() const {return stats_;}
    std::span<const Spark> sparks() const {return {sparks_.data(),count_};}
    unsigned tick() const {return tick_;}
    int alive() const;
    int score() const;
    int core() const {return integrity_;}
    int dash() const {return dash_;}
    int pulse() const {return pulse_;}
    Vec pulse_center() const {return center_;}
    Result result() const {return result_;}
    bool shield() const;
    std::uint64_t checksum() const;
    static constexpr std::size_t capacity=640;
private:
    void wave();
    void think(Agent& a);
    void steer(Agent& a,Vec goal,float speed);
    void move(Agent& a,Vec velocity);
    void weapon(Agent& a,Vec aim);
    void impact(Agent& a,int damage);
    void shoot();
    void burst(Vec p,int n,bool friendly);
    void animate();
    unsigned random();
    Level level_;
    Space world_;
    sentinel::ai::NavGrid nav_;
    Agent player_;
    std::vector<Agent> foes_;
    std::vector<Shot> shots_;
    std::array<Spark,capacity> sparks_{};
    std::size_t count_{};
    Stats stats_;
    Orders orders_{};
    Result result_{};
    Vec center_{},thrust_{};
    int integrity_=180,dash_{},pulse_{},wait_{};
    unsigned next_{},tick_{},rng_=31129;
};
std::string replay(const Missions& levels);
int verify_campaign(const fs::path& folder);
} // namespace front
