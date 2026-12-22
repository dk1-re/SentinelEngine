#include "game.hpp"

#include <sstream>
#include <locale>

namespace relay {
namespace {
constexpr int hz = 60;
constexpr float dt = 1.0f / hz;
constexpr Id node_id = 10;
constexpr float post_radius = 0.48f;
constexpr float trigger_radius = 1.32f;

struct Activated { int index; };
// Fixed-step input recording for the bundled sector. No position writes,
// immunity or alternative interaction paths are used during playback.
struct Clip { int ticks; Input input; };
constexpr Clip playback[]{
    {66,{{0,-1}}}, {1,{{},true}}, {66,{{0,1}}},
    {158,{{1,0}}}, {66,{{0,1}}}, {1,{{},true}},
    {66,{{0,-1}}}, {130,{{1,0}}}, {69,{{0,-1}}},
    {1,{{},true}}, {69,{{0,1}}}, {40,{{1,0}}}
};

constexpr Clip exercise[]{
    {1,{{},false,false,true}}, {49,{}}, {44,{{1,0}}}, {39,{}},
    {1,{{1,0},false,true}}, {43,{{1,0}}}, {74,{{0,-1}}}, {549,{}}
};
std::optional<Input> recording(std::uint64_t tick, std::span<const Clip> clips) {
    for (const auto& clip : clips) {
        if (tick <= static_cast<std::uint64_t>(clip.ticks)) return clip.input;
        tick -= clip.ticks;
    }
    return std::nullopt;
}
struct Callback final : sentinel::System {
    using Handler = std::function<void(sentinel::World&, sentinel::Tick)>;
    explicit Callback(Handler fn) : callback(std::move(fn)) {}
    void update(sentinel::World& w, sentinel::Tick t) override { callback(w, t); }
    Handler callback;
};

bool inside(Vec p, float margin) {
    return std::isfinite(p.x) && std::isfinite(p.z) &&
        deck.contains(Box::around(p, {margin,margin}));
}
} // namespace

Space build_space(const Map& map, bool open) {
    Space space({{-18,-12},{18,12}}, 5, 3);
    std::vector<Collider> shapes{
        {1, {{-16,-10},{-15,10}}}, {2, {{15,-10},{16,10}}},
        {3, {{-15,-10},{15,-9}}}, {4, {{-15,9},{15,10}}},
        {exit_id, Box::around(exit_pad,{1.07f,1.28f}), sensor_layer, true}
    };
    for (Id i = 0; i < map.relays.size(); ++i) {
        shapes.push_back(Collider::circle(node_id + i, map.relays[i], trigger_radius, sensor_layer, true));
        shapes.push_back(Collider::circle(post_id + i, map.relays[i], post_radius, wall_layer));
    }
    if (!open) shapes.push_back({gate_id, gate});
    Id next = 100;
    for (const auto& block : map.blocks) shapes.push_back({next++, block.base});
    space.rebuild(shapes);
    return space;
}

Map parse_map(std::string_view text) {
    Map map{};
    bool spawn = false;
    std::size_t node = 0;
    std::istringstream source{std::string(text)};
    std::string line;
    int row = 0;
    while (std::getline(source, line)) {
        ++row;
        std::istringstream in(line.substr(0, line.find('#')));
        in.imbue(std::locale::classic());
        std::string name;
        if (!(in >> name)) continue;
        auto fail = [&] { throw std::invalid_argument("invalid sector.map row " + std::to_string(row)); };
        Vec p{};
        if (!(in >> p.x >> p.z) || !inside(p, 0)) fail();
        if (name == "spawn") {
            if (spawn || !inside(p, pilot_radius)) fail();
            map.spawn = p;
            spawn = true;
        } else if (name == "relay") {
            if (node >= map.relays.size() || !inside(p, trigger_radius)) fail();
            map.relays[node++] = p;
        } else if (name == "drone") {
            Flight flight{p, {}, 0, 0};
            if (!(in >> flight.to.x >> flight.to.z >> flight.heading >> flight.period) ||
                !inside(p, 0.5f) || !inside(flight.to, 0.5f) || flight.period < 2 ||
                flight.period > 240 || !std::isfinite(flight.heading) || map.flights.size() >= 8) fail();
            map.flights.push_back(flight);
        } else {
            Vec size{};
            float height{};
            if (!(in >> size.x >> size.z >> height) || size.x < 0.5f || size.z < 0.5f ||
                height < 0.25f || height > 4.0f || map.blocks.size() >= 128) fail();
            const auto box = Box::around(p, size * 0.5f);
            if (!deck.contains(box)) fail();
            Kind kind{};
            if (name == "plant") kind = Kind::plant;
            else if (name == "tower") kind = Kind::tower;
            else if (name == "crate") kind = Kind::crate;
            else if (name == "cargo") kind = Kind::cargo;
            else if (name == "divider") kind = Kind::divider;
            else fail();
            map.blocks.push_back({kind, box, height});
        }
        if (in >> name) fail();
    }
    if (!spawn || node != map.relays.size()) throw std::invalid_argument("map needs a spawn and three relays");
    validate_map(map);
    return map;
}

namespace {
void validate_tuning(const Tuning& t) {
    const auto& s=t.sensor;
    if (!(t.speed>=0.1f && t.speed<=3 && s.range>=1 && s.range<=15 &&
          s.half_angle>=0.1f && s.half_angle<=1.55f && s.wall_gain>=0 && s.wall_gain<=1 &&
          s.confirmation>=1 && s.confirmation<=180 && s.retain>0 && s.retain<=3600 &&
          s.recall<=s.retain)) throw std::invalid_argument("invalid guard tuning");
}
}

void validate_map(const Map& map) {
    if (!inside(map.spawn,pilot_radius) || map.flights.size()>8 || map.blocks.size()>128)
        throw std::invalid_argument("invalid spawn or object count");
    for (const auto p : map.relays) if (!inside(p,trigger_radius))
        throw std::invalid_argument("relay outside deck");
    for (const auto& b : map.blocks) {
        const auto size=b.base.hi-b.base.lo;
        if (!(size.x>=0.5f && size.z>=0.5f && deck.contains(b.base) && b.height>=0.25f &&
              b.height<=4 && b.turns<4 && b.kind>=Kind::plant && b.kind<=Kind::divider))
            throw std::invalid_argument("invalid obstacle bounds");
    }
    for (const auto& f : map.flights) {
        if (!(inside(f.from,0.5f) && inside(f.to,0.5f) && std::isfinite(f.heading) &&
              f.period>=2 && f.period<=240)) throw std::invalid_argument("invalid patrol endpoints or period");
        validate_tuning(f.tuning);
    }
    const auto space = build_space(map, false);
    if (!space.overlaps(map.spawn, pilot_radius).empty() || !space.overlaps(exit_pad, pilot_radius).empty()) {
        throw std::invalid_argument("spawn or exit is blocked");
    }
    for (Id i = 0; i < map.relays.size(); ++i) {
        if (!space.overlaps(map.relays[i], post_radius, {wall_layer, false, post_id + i}).empty()) {
            throw std::invalid_argument("relay inside solid geometry");
        }
    }
    // A route is a pair of waypoints. A straight segment may cross a wall,
    // but both endpoints must be reachable on the closed-gate nav grid.
    const ai::NavGrid nav(space,deck,nav_cell,drone_radius);
    for (const auto& flight : map.flights) {
        if (!nav.find(flight.from,flight.to)) throw std::invalid_argument("unreachable patrol route");
    }
}

int Progress::count() const {
    return static_cast<int>(std::count(powered.begin(), powered.end(), true));
}

Vec direction(float radians) { return {std::cos(radians), std::sin(radians)}; }

bool visible(const Space& space, Vec from, float angle, Vec target) {
    return ai::can_see(space,senses,from,direction(angle),target);
}

Game::Game(Map layout, bool demo, std::shared_ptr<const Tree> tree, bool profile)
    : map_(std::move(layout)), space_(build_space(map_, false)),
      grid_(space_,deck,nav_cell,drone_radius), tree_(std::move(tree)), demo_(demo) {
    if (profile) scene_.enable_profiling();
    auto& world = scene_.world();
    player_ = world.entities.create();
    world.entities.emplace<Pilot>(player_, Pilot{map_.spawn});
    ai::AgentId id=0;
    for (const auto& f : map_.flights) {
        auto& drone=world.entities.emplace<Drone>(world.entities.create(), Drone{f, f.from, f.heading});
        drone.id=++id;
    }
    partner_=world.entities.create();
    world.entities.emplace<Partner>(partner_,Partner{map_.spawn});
    power_ = world.events.subscribe<Activated>([this](Activated event) {
        progress_.powered.at(event.index) = true;
        progress_.flash = 0.8f;
        if (progress_.open()) {
            auto next=build_space(map_,true);
            grid_.rebuild(next);
            space_=std::move(next);
        }
    });
    scene_.add<Callback>("script", [this](auto&, auto t) { scripting(t); });
    scene_.add<Callback>("movement", [this](auto& w, auto t) { movement(w,t); });
    scene_.add<Callback>("perception", [this](auto& w, auto t) { sense(w,t); });
    scene_.add<Callback>("squad", [this](auto& w, auto t) { assign(w,t); });
    scene_.add<Callback>("behavior", [this](auto& w, auto t) { decide(w,t); });
    scene_.add<Callback>("steering", [this](auto& w, auto t) { steer(w,t); });
    scene_.add<Callback>("triggers", [this](auto& w, auto t) { interact(w,t); });
    scene_.after("movement","script");
    scene_.after("perception","movement");
    scene_.after("squad","perception");
    scene_.after("behavior","squad");
    scene_.after("steering","behavior");
    scene_.after("triggers","steering");
    scene_.start();
}

Snapshot Game::inputs(std::uint64_t number) const {
    return {number,progress_.count(),pilot().captures,partner().repairs,pilot().alert};
}
bool Game::reload(Script script) {
    return director_.install(std::move(script),inputs(stats().ticks+1));
}
void Game::scripting(sentinel::Tick tick) {
    if (progress_.won) return;
    effects_=director_.update(inputs(tick.number));
    if (effects_.order>=0) {
        auto& bot=scene_.world().entities.get<Partner>(partner_);
        auto task=Goal(effects_.order);
        if (!bot.active || bot.goal!=task) {
            bot.goal=task;
            bot.active=true;
            replan(bot);
        }
    }
}

void Game::tune(ai::AgentId id,Tuning tuning) {
    validate_tuning(tuning);
    map_.flights.at(id-1).tuning=tuning;
    scene_.world().entities.each<Drone>([&](sentinel::Entity,Drone& d) {
        if (d.id!=id) return;
        d.flight.tuning=tuning;
        d.memory.evidence=std::min(d.memory.evidence,tuning.sensor.confirmation);
    });
}

void Game::start_drill() {
    if (stats().ticks) throw std::logic_error("start exercise on a fresh scene");
    demo_=false;
    drill_=true;
}

void Game::latch(Input input) {
    controls_.movement = input.movement;
    // Preserve edges between render frames until the first simulation step.
    controls_.dash |= input.dash;
    controls_.interact |= input.interact;
    controls_.lure |= input.lure;
}

void Game::step(Input controls) {
    latch(controls);
    if (!progress_.won) scene_.step();
}

void Game::advance(std::chrono::nanoseconds elapsed, Input controls) {
    latch(controls);
    if (!progress_.won) scene_.advance(elapsed);
}

void Game::movement(sentinel::World& w, sentinel::Tick tick) {
    if (progress_.won) return;
    if (playing_demo()) {
        const std::span<const Clip> clips=drill_?std::span<const Clip>(exercise):std::span<const Clip>(playback);
        if (auto input = recording(tick.number,clips)) controls_ = *input;
        else { take_control(); controls_={}; }
    }
    auto& pilot = w.entities.get<Pilot>(player_);
    pilot.cooldown = std::max(0.0f, pilot.cooldown - dt);
    pilot.grace = std::max(0.0f, pilot.grace - dt);
    pilot.lure_cooldown=std::max(0.0f,pilot.lure_cooldown-dt);
    sounds_.clear();
    if (pulse_ && (pulse_->age+=dt)>1.2f) pulse_.reset();
    if (effects_.pulse) {
        const auto point=map_.relays[effects_.pulse-1];
        sounds_.push_back({point,effects_.radius});
        pulse_=Pulse{point,0};
    }
    if (pilot.burst <= 0 && length(controls_.movement) > 0.01f) pilot.facing = unit(controls_.movement);
    if (controls_.lure && pilot.lure_cooldown<=0) {
        const auto hit=space_.sweep(pilot.at,drone_radius,pilot.facing*5.5f);
        const auto p=pilot.at+pilot.facing*(hit?std::max(0.0f,hit->distance-0.02f):5.5f);
        sounds_.push_back({p,9.0f});
        pulse_=Pulse{p,0};
        pilot.lure_cooldown=3.0f;
    }
    controls_.lure=false;
    if (controls_.dash && pilot.cooldown <= 0) {
        sounds_.push_back({pilot.at,4.0f});
        pilot.burst = 0.13f;
        pilot.cooldown = 1.25f;
    }
    controls_.dash = false;
    const auto velocity = pilot.burst > 0 ? pilot.facing * 18.0f : unit(controls_.movement) * 4.8f;
    pilot.burst = std::max(0.0f, pilot.burst - dt);
    auto motion = space_.slide(pilot.at, pilot_radius, velocity * (dt*effects_.player));
    contacts_ = std::move(motion.contacts);
    pilot.stride += length(motion.position - pilot.at) * 7;
    pilot.at = motion.position;
}

void Game::capture(sentinel::World& w) {
    auto& pilot = w.entities.get<Pilot>(player_);
    bool spotted=false;
    w.entities.each<Drone>([&](sentinel::Entity, Drone& drone) { spotted|=drone.sees; });
    pilot.alert = std::clamp(pilot.alert + (spotted ? dt : -dt * 0.7f), 0.0f, 1.0f);
    if (pilot.alert >= 1) {
        ++pilot.captures;
        pilot.at = map_.spawn;
        pilot.grace = 1.5f;
        pilot.alert = pilot.burst = 0;
        tracker_.reset();
        contacts_.clear();
    }
}

void Game::interact(sentinel::World& w, sentinel::Tick tick) {
    if (progress_.won) return;
    progress_.flash = std::max(0.0f, progress_.flash - dt);
    const auto p = w.entities.get<Pilot>(player_).at;
    auto active = space_.overlaps(p, pilot_radius, {sensor_layer,true});
    changes_ = tracker_.update(active);
    progress_.nearby = -1;
    for (Id id : active) {
        if (id == exit_id) {
            if (progress_.open()) {
                progress_.finish_tick = tick.number;
                progress_.won = true;
            }
        } else if (id >= node_id && id < node_id + 3) {
            const auto index = static_cast<int>(id - node_id);
            if (progress_.nearby < 0 && !progress_.powered[index] &&
                !space_.ray(p, map_.relays[index] - p, length(map_.relays[index] - p),
                            {wall_layer, false, post_id + id - node_id})) {
                progress_.nearby = index;
                if (controls_.interact) w.events.post(Activated{index});
            }
        }
    }
    auto& bot=w.entities.get<Partner>(partner_);
    if (bot.busy() && !progress_.won) {
        const auto index=maintain(bot,controls_.interact?progress_.nearby:-1);
        if (index>=0) w.events.post(Activated{index});
    }
    controls_.interact = false;
}
} // namespace relay
