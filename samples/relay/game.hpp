#pragma once

#include "sentinel/physics/space.hpp"
#include "sentinel/runtime/scene.hpp"
#include "sentinel/ai/behavior.hpp"
#include "sentinel/ai/navigation.hpp"
#include "sentinel/ai/squad.hpp"
#include "partner.hpp"
#include "director.hpp"

#include <array>
#include <memory>
#include <string_view>

namespace relay {
using namespace sentinel::physics;
namespace ai = sentinel::ai;

constexpr Mask wall_layer = 1, sensor_layer = 2;
constexpr float pilot_radius = 0.34f;
constexpr Box gate{{11.05f,-1.8f},{11.45f,1.8f}};
constexpr Vec exit_pad{13.15f,0};
constexpr Id exit_id = 40, gate_id = 50, post_id = 20;
constexpr ai::Senses senses{};
constexpr float nav_cell=0.5f;
constexpr float cone_half = senses.half_angle, sight = senses.range, drone_radius=0.30f;
constexpr Box deck{{-15,-9},{15,9}};

enum class Kind { plant, tower, cargo, crate, divider };
struct Block {
    Kind kind;
    Box base;
    float height;
    unsigned turns{}; // Quarter turns. base is always the world-space footprint.
    bool operator==(const Block&) const = default;
};
struct Tuning {
    ai::Senses sensor{};
    float speed{1};
    bool operator==(const Tuning&) const = default;
};
struct Flight {
    Vec from, to;
    float heading, period;
    Tuning tuning{};
    bool operator==(const Flight&) const = default;
};
struct Map {
    Vec spawn;
    std::array<Vec, 3> relays;
    std::vector<Block> blocks;
    std::vector<Flight> flights;
    bool operator==(const Map&) const = default;
};
[[nodiscard]] Map parse_map(std::string_view data);
void validate_map(const Map& map);
[[nodiscard]] Space build_space(const Map& layout, bool open);

struct Input {
    Vec movement{};
    bool interact{}, dash{}, lure{};
};
struct Pilot {
    Vec at{}, facing{1,0};
    float cooldown{}, burst{}, alert{}, grace{};
    unsigned captures{};
    float stride{};
    float lure_cooldown{};
};
struct Drone;
struct Decision {
    Drone& drone;
    ai::Step now;
    const std::optional<ai::Contact>& intel;
};
using Tree=ai::Behavior<Decision>;
enum class Check { confirmed, assigned, lost, noise, always, evidence, report, count };
enum class Task { track, support, search, investigate, patrol, scan, count };
inline constexpr std::array check_keys{"confirmed","assigned","lost","noise","always","evidence","report"};
inline constexpr std::array task_keys{"track","support","search","investigate","patrol","scan"};
struct Rule {
    Check check;
    Task task;
    unsigned threshold{8};
};
constexpr std::array default_rules{
    Rule{Check::confirmed,Task::track}, Rule{Check::assigned,Task::support},
    Rule{Check::lost,Task::search}, Rule{Check::noise,Task::investigate},
    Rule{Check::always,Task::patrol}
};
[[nodiscard]] std::shared_ptr<const Tree> compile_rules(std::span<const Rule> rules);
[[nodiscard]] const Tree& guard_tree();
enum class Action { patrol, investigate, track, flank, intercept, search, scan };
struct Intent {
    Action action{};
    Vec target{};
    float speed{};
    std::optional<Vec> face;
};
struct Drone {
    Flight flight;
    Vec at;
    float angle{};
    bool sees{};
    ai::AgentId id{};
    ai::Memory memory{};
    ai::Order order{};
    Tree::Execution execution{};
    Intent intent{};
    ai::Path path{};
    Vec requested{}, desired_motion{};
    std::size_t waypoint{}, plans{}, expansions{};
    ai::Step next_plan{};
    bool returning{};
    unsigned stuck{};
};
struct Pulse { Vec at; float age; };
struct Telemetry {
    std::size_t observations{}, investigations{}, plans{}, expansions{}, failed{}, interruptions{};
};
struct Progress {
    std::array<bool, 3> powered{};
    int nearby{-1};
    bool won{};
    std::uint64_t finish_tick{};
    float flash{};
    int count() const;
    bool open() const { return count() == 3; }
};

class Game {
public:
    explicit Game(Map layout, bool demo = false, std::shared_ptr<const Tree> tree = {}, bool profile = false);
    [[nodiscard]] const Tree& behavior() const { return tree_?*tree_:guard_tree(); }
    [[nodiscard]] auto timings() const { return scene_.timings(); }
    [[nodiscard]] const auto& profile() const { return scene_.profile(); }
    [[nodiscard]] const Director& director() const { return director_; }
    [[nodiscard]] const Effects& effects() const { return effects_; }
    bool reload(Script script);
    void tune(ai::AgentId id, Tuning tuning);
    [[nodiscard]] bool playing_demo() const { return (demo_ || drill_) && !progress_.won; }
    [[nodiscard]] bool drill() const { return drill_; }
    void start_drill();
    void take_control() { demo_ = drill_ = false; }
    void dispatch(Goal goal);
    const Partner& partner() const { return entities().get<Partner>(partner_); }
    void step(Input controls);
    void advance(std::chrono::nanoseconds elapsed, Input controls);
    [[nodiscard]] const Map& map() const { return map_; }
    [[nodiscard]] const Space& space() const { return space_; }
    [[nodiscard]] const auto& grid() const { return grid_; }
    [[nodiscard]] const auto& squad() const { return squad_; }
    [[nodiscard]] const auto& pulse() const { return pulse_; }
    [[nodiscard]] const auto& telemetry() const { return telemetry_; }
    [[nodiscard]] const Progress& progress() const { return progress_; }
    [[nodiscard]] const Pilot& pilot() const { return scene_.world().entities.get<Pilot>(player_); }
    [[nodiscard]] const sentinel::Registry& entities() const { return scene_.world().entities; }
    [[nodiscard]] const auto& stats() const { return scene_.stats(); }
    [[nodiscard]] const auto& contacts() const { return contacts_; }
    [[nodiscard]] const auto& triggers() const { return changes_; }
    [[nodiscard]] std::uint64_t mission_ticks() const {
        return progress_.won ? progress_.finish_tick : stats().ticks;
    }
    [[nodiscard]] float time() const { return static_cast<float>(mission_ticks()) / 60.0f; }

private:
    Snapshot inputs(std::uint64_t number) const;
    void scripting(sentinel::Tick tick);
    Director director_;
    Effects effects_{};
    void latch(Input input);
    void movement(sentinel::World& world, sentinel::Tick tick);
    void interact(sentinel::World& world, sentinel::Tick tick);
    void replan(Partner& bot);
    void depart(Partner& bot);
    int maintain(Partner& bot,int manual);
    void sense(sentinel::World& world, sentinel::Tick tick);
    void assign(sentinel::World& world, sentinel::Tick tick);
    void decide(sentinel::World& world, sentinel::Tick tick);
    void steer(sentinel::World& world, sentinel::Tick tick);
    void plan(Drone& drone, ai::Step now);
    void capture(sentinel::World& world);
    Map map_;
    Space space_;
    ai::NavGrid grid_;
    std::shared_ptr<const Tree> tree_;
    ai::Squad squad_;
    std::vector<ai::Member> members_;
    std::vector<ai::Sound> sounds_;
    std::optional<Pulse> pulse_;
    Telemetry telemetry_;
    bool demo_{}, drill_{};
    Input controls_;
    Progress progress_;
    TriggerTracker tracker_;
    SensorChanges changes_;
    std::vector<Hit> contacts_;
    sentinel::Entity player_;
    sentinel::Entity partner_;
    sentinel::Connection power_;
    sentinel::Scene scene_;
};

[[nodiscard]] bool visible(const Space& space, Vec from, float angle, Vec target);
[[nodiscard]] Vec direction(float radians);
} // namespace relay
