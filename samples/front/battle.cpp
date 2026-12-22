#include "battle.hpp"
#include <algorithm>
#include <cmath>
#include <sstream>
#include <stdexcept>

namespace front {
namespace {
Vec side(Vec v) {return {-v.z,v.x};}
Vec turn(Vec v,float angle) {return v*std::cos(angle)+side(v)*std::sin(angle);}
void decay(int& n){if (n>0) --n;}
void countdown(Agent& a) {
    decay(a.cooldown); decay(a.flash); decay(a.stun); decay(a.muzzle); decay(a.dash);
}
float hit_distance(Vec p,Vec dir,Vec center,float radius) {
    auto to=center-p;
    float along=dot(to,dir),lat=dot(to,side(dir));
    float disc=radius*radius-lat*lat;
    if (disc<0) return 1000;
    float half=std::sqrt(disc);
    if (along+half<0) return 1000;
    return std::max(0.f,along-half);
}
}
void Animation::set(Action next) {
    if (next==current) {++elapsed; return;}
    previous=current;
    past=elapsed;
    elapsed=0;
    current=next;
}
model::Pose Animation::pose(const model::Model& m) const {
    auto at=[&](Action action,unsigned frame) {
        const auto index=std::size_t(action);
        return m.sample(m.clip(action_names.at(index)),float(frame)*step_time,
                        action==Action::idle || action==Action::walk);
    };
    if (elapsed>=4) return at(current,elapsed);
    return model::blend(at(previous,past),at(current,elapsed),float(elapsed+1)*.2f,m.bones.size());
}

Battle::Battle(Level level):level_(std::move(level)),world_(battlefield(level_)),nav_(world_,arena,.42f,.89f) {
    player_.pos=level_.start;
    player_.facing={0,-1};
    player_.hp=player_.maximum=150;
    foes_.reserve(24);
    shots_.reserve(128);
    wave();
}
void Battle::wave() {
    for (const auto& spawn:level_.waves.at(next_++)) {
        Agent a;
        a.id=unsigned(foes_.size())+1;
        a.role=spawn.role;
        a.pos=spawn.at;
        a.facing=unit(player_.pos-a.pos);
        a.hp=a.maximum=a.role==Role::warden?560:a.role==Role::hunter?65:80;
        a.cooldown=25+int(a.id%3)*7;
        a.leg=a.id%2?1:-1;
        foes_.push_back(a);
        burst(a.pos,12,false);
    }
    ++stats_.waves;
}
int Battle::alive() const {
    return int(std::ranges::count_if(foes_,[](const Agent& a){return a.alive();}));
}
bool Battle::shield() const {
    return level_.task==Objective::overload && alive()>1;
}
int Battle::score() const {
    return 100*stats_.kills+std::max(0,player_.hp)*2+
        (level_.task==Objective::defend?std::max(0,integrity_):0)+
        (result_==Result::won?500+std::max(0,900-int(tick_/4)):0);
}
unsigned Battle::random() {
    rng_^=rng_<<13;
    rng_^=rng_>>17;
    rng_^=rng_<<5;
    return rng_;
}
void Battle::burst(Vec p,int n,bool friendly) {
    auto random_value=[this](){return float(random()%10000)/10000.f;};
    for (int i=0;i<n && count_<capacity;++i) {
        auto& s=sparks_[count_++];
        s.pos={p.x,.58f,p.z};
        auto v=turn({1,0},random_value()*6.2831853f)*(1.f+4.5f*random_value());
        s.velocity={v.x,1.2f+random_value()*5.8f,v.z};
        s.life=s.total=12+int(random()%29);
        s.friendly=friendly;
        ++stats_.emitted;
    }
}
void Battle::move(Agent& a,Vec velocity) {
    const auto before=a.pos;
    a.pos=world_.slide(a.pos,a.radius(),velocity*step_time).position;
    if (level_.task==Objective::defend && length(a.pos)<a.radius()+.72f) {
        auto outward=length(a.pos)>.001f?unit(a.pos):Vec{0,1};
        a.pos=outward*(a.radius()+.72f);
    }
    a.velocity=(a.pos-before)*60.f;
}
void Battle::steer(Agent& a,Vec goal,float speed) {
    Vec waypoint=goal;
    if (!nav_.clear(a.pos,goal)) {
        if (tick_>=a.recalc || length(goal-a.target)>1.55f) {
            a.recalc=tick_+22;
            a.target=goal;
            auto projected=nav_.project(a.pos,goal);
            a.route=projected?nav_.find(a.pos,*projected):sentinel::ai::Path{};
            ++stats_.plans;
        }
        for (auto p:a.route.points) {
            if (length(a.pos-p)>.32f && nav_.clear(a.pos,p)) waypoint=p;
        }
    } else a.route={};
    auto desired=unit(waypoint-a.pos)*std::min(speed,length(waypoint-a.pos)*7);
    auto repel=[&](const Agent& neighbour) {
        if (neighbour.id==a.id || !neighbour.alive()) return;
        auto v=a.pos-neighbour.pos;
        auto gap=a.radius()+neighbour.radius()+.33f-length(v);
        if (gap>0) desired=desired+unit(v)*(gap*4);
    };
    for (auto& other:foes_) repel(other);
    repel(player_);
    if (length(desired)>speed) desired=unit(desired)*speed;
    move(a,desired);
}

void Battle::weapon(Agent& a,Vec direction) {
    if (length(direction)<.01f) return;
    const bool friendly=a.role==Role::pilot;
    const bool heavy=a.role==Role::warden;
    const auto axis=unit(direction);
    a.facing=axis;
    a.muzzle=9;
    const auto barrel=a.pos+axis*(a.radius()+.1f);
    burst(barrel,4,friendly);
    auto add=[&](Vec v,int damage) {
        if (shots_.size()>=128) return;
        shots_.push_back({a.pos,v*(friendly?24.f:heavy?8.f:7.2f),friendly,150,damage});
    };
    if (friendly) {
        add(axis,18);
        a.cooldown=9;
        ++stats_.fired;
    } else {
        add(axis,heavy?14:10);
        if (heavy) {
            for (float angle:{-.27f,.27f}) add(turn(axis,angle),11);
            if (a.hp*2<a.maximum) for(float angle:{-.53f,.53f}) add(turn(axis,angle),10);
        }
        a.cooldown=heavy?(a.hp*2<a.maximum?34:55):a.role==Role::gunner?61:79;
        a.cooldown-=orders_.tempo*9;
        ++stats_.volleys;
    }
}
void Battle::think(Agent& a) {
    if (!a.alive()) return;
    if (a.stun) { a.intent=Intent::stunned; a.windup=0; a.velocity={}; return; }
    if (a.windup) {
        a.velocity={};
        if (--a.windup==0) weapon(a,a.lock);
        return;
    }
    const bool warden=a.role==Role::warden;
    const bool protect=level_.task==Objective::defend;
    const auto tactic=orders_.tactic;
    const bool attack_core=protect && (tactic==Maneuver::siege ||
        (tactic==Maneuver::roles && a.role!=Role::flanker && length(a.pos-player_.pos)>3.5f));
    auto target=attack_core?Vec{}:player_.pos;
    auto diff=target-a.pos;
    const float distance=length(diff);
    const float range=warden?12.f:a.role==Role::gunner?11.f:7.4f;
    const bool visible=!world_.sweep(a.pos,.1f,diff);
    Vec axis=unit(diff);
    if (distance>.001f) a.facing=axis;
    if (visible && distance<range && !a.cooldown && distance>.001f) {
        a.lock=unit(diff+(attack_core?Vec{}:player_.velocity*std::min(.30f,distance*.035f)));
        a.facing=a.lock;
        a.intent=Intent::aim;
        a.windup=(warden?32:23)-orders_.tempo*5;
        a.velocity={};
        return;
    }
    const float speed=warden?1.8f:a.role==Role::gunner?2.15f:a.role==Role::flanker?3.35f:2.65f;
    auto goal=target;
    Intent choice=Intent::seek;
    if (tactic==Maneuver::dodge && visible) {
        // Sidestep an approaching shot, otherwise keep outside pulse range.
        float soonest=.62f;
        Vec dodge{};
        for (const auto& shot:shots_) if (shot.friendly) {
            const auto offset=a.pos-shot.pos;
            float eta=dot(offset,shot.velocity)/dot(shot.velocity,shot.velocity);
            const auto miss=offset-shot.velocity*eta;
            if (eta>0 && eta<soonest && length(miss)<a.radius()+.48f) {
                soonest=eta;
                const auto normal=side(unit(shot.velocity));
                dodge=normal*(dot(normal,miss)<0?-1.f:1.f);
            }
        }
        choice=Intent::evade;
        goal=a.pos+(soonest<.62f?dodge*2.4f:
              side(axis)*(2.6f*float(a.leg))+axis*std::clamp(distance-5.7f,-3.f,3.f));
    } else if (tactic==Maneuver::pincer && distance>2.f) {
        choice=Intent::flank;
        if (a.intent!=choice) ++stats_.flanks;
        goal=target+side(axis)*(float(a.leg)*4.8f)-axis*1.3f;
    } else if (tactic==Maneuver::siege || tactic==Maneuver::close) {
        if (distance<1.7f) goal=a.pos+side(axis)*float(a.leg);
    } else if (visible && distance<range*.56f && (a.role!=Role::hunter || distance<1.9f)) {
        choice=Intent::evade;
        goal=a.pos-axis*1.9f+side(axis)*(1.9f*float(a.leg));
    } else if ((a.role==Role::flanker && distance>3.5f) || (warden && shield())) {
        choice=Intent::flank;
        goal=target+side(axis)*(float(a.leg)*3.8f)-axis*(warden?5.f:1.f);
        if (a.intent!=Intent::flank) ++stats_.flanks;
    } else if (visible && a.role==Role::gunner && distance<range*.83f) {
        choice=Intent::flank;
        goal=a.pos+side(axis)*(2.4f*float(a.leg));
    }
    a.intent=choice;
    goal.x=std::clamp(goal.x,-11.8f,11.8f);
    goal.z=std::clamp(goal.z,-6.8f,6.8f);
    steer(a,goal,speed);
}
void Battle::impact(Agent& a,int damage) {
    bool enemy=a.role!=Role::pilot;
    if ((a.role==Role::warden && shield()) || (!enemy && a.dash>0)) {
        ++stats_.blocked;
        burst(a.pos,5,true);
        return;
    }
    if (enemy) ++stats_.hits;
    else stats_.received+=damage;
    a.hp=std::max(0,a.hp-damage);
    a.flash=5;
    burst(a.pos,a.alive()?10:62,!enemy);
    if (!a.alive()) {
        a.windup=0;
        a.intent=Intent::defeat;
        if (enemy) ++stats_.kills;
    }
}
void Battle::shoot() {
    for (auto& b:shots_) {
        auto delta=b.velocity*step_time;
        auto axis=unit(delta);
        const auto wall=world_.sweep(b.pos,.08f,delta);
        float nearest=wall?wall->distance:length(delta)+.00001f;
        Agent* victim=nullptr;
        bool core=false;
        auto hit=[&](Agent& a) {
            if (!a.alive()) return;
            const auto d=hit_distance(b.pos,axis,a.pos,a.radius()+.10f);
            if (d<nearest) { nearest=d; victim=&a; }
        };
        if (b.friendly) for (auto& foe:foes_) hit(foe);
        if (!b.friendly) {
            hit(player_);
            if (level_.task==Objective::defend) {
                auto d=hit_distance(b.pos,axis,{},.86f);
                if (d<nearest) { nearest=d; core=true; victim=nullptr; }
            }
        }
        if (victim) impact(*victim,b.damage);
        else if (core) { integrity_=std::max(0,integrity_-b.damage); burst({},8,true); }
        else if (wall) { burst(wall->center,7,b.friendly); ++stats_.blocked; }
        else { b.pos=b.pos+delta; --b.life; continue; }
        b.life=0;
    }
    std::erase_if(shots_,[](const Shot& s){return s.life<=0;});
}

void Battle::animate() {
    auto update=[](Agent& a) {
        a.anim.set(!a.alive()?Action::down:a.dash?Action::dash:a.muzzle?Action::fire:
                   length(a.velocity)>.05f?Action::walk:Action::idle);
    };
    update(player_);
    for (auto& a:foes_) update(a);
    for (std::size_t i=0;i<count_;) {
        auto& p=sparks_[i];
        if (--p.life<=0) {p=sparks_[--count_];continue;}
        p.velocity.y-=17.5f*step_time;
        p.pos+=p.velocity*step_time;
        if (p.pos.y<.04f) {
            p.pos.y=.04f;
            p.velocity.y=std::abs(p.velocity.y)*.38f;
            p.velocity.x*=.76f; p.velocity.z*=.76f;
        }
        ++i;
    }
}

void Battle::step(Input input,Orders orders) {
    if (result_!=Result::running) return;
    if (!std::isfinite(length(input.move)) || !std::isfinite(length(input.aim)))
        throw std::invalid_argument("non-finite controls");
    if (orders.tempo < -1 || orders.tempo > 1 || orders.tactic<Maneuver::roles ||
        orders.tactic>Maneuver::siege ||
        (orders.tactic==Maneuver::siege && level_.task!=Objective::defend))
        throw std::invalid_argument("invalid squad orders");
    orders_=orders;
    ++tick_;
    auto& p=player_;
    countdown(p);
    decay(dash_); decay(pulse_);
    for (auto& a:foes_) countdown(a);
    if (length(input.aim)>.001f) p.facing=unit(input.aim);
    if (!dash_ && input.dash) {
        dash_=dash_delay;
        p.dash=12;
        thrust_=length(input.move)>.01f?unit(input.move):p.facing;
        ++stats_.dodges;
    }
    if (p.dash) burst(p.pos,3,true);
    move(p,p.dash?thrust_*15.5f:unit(input.move)*5.05f);
    if (input.fire && !p.cooldown) weapon(p,p.facing);
    if (!pulse_ && input.pulse) {
        center_=p.pos;
        pulse_=pulse_delay;
        ++stats_.pulses;
        burst(p.pos,56,true);
        for (auto& foe:foes_) {
            if (!foe.alive() || length(foe.pos-p.pos)>4.7f || world_.ray(p.pos,foe.pos-p.pos,length(foe.pos-p.pos))) continue;
            if (foe.role!=Role::warden || !shield()) {
                foe.stun=foe.role==Role::warden?21:85;
                impact(foe,32);
            }
        }
        std::erase_if(shots_,[&](const Shot& b){return !b.friendly && length(b.pos-p.pos)<4.7f;});
    }
    for (auto& foe:foes_) think(foe);
    shoot();
    animate();
    if (!p.alive() || !integrity_) result_=Result::lost;
    else if (level_.task==Objective::defend) {
        if (tick_>=level_.duration) result_=Result::won;
        else if (next_<level_.waves.size() && tick_*level_.waves.size()>=level_.duration*next_) wave();
    } else if (!alive()) {
        if (next_<level_.waves.size()) { if (++wait_>=90) {wave();wait_=0;} }
        else if (++wait_>=36) result_=Result::won;
    }
}
Input Battle::automatic(const sentinel::ai::NavGrid* pilot_grid) const {
    Input input;
    float best=1e6f;
    const Agent* target=nullptr;
    const auto at=player_.pos;
    for (auto& foe:foes_) {
        if (!foe.alive() || (foe.role==Role::warden && shield())) continue;
        float cost=length(foe.pos-at);
        if (world_.sweep(at,.10f,foe.pos-at)) cost+=40;
        if (level_.task==Objective::defend) cost+=length(foe.pos)*.6f;
        if (cost<best) {best=cost;target=&foe;}
    }
    if (target) {
        auto dir=target->pos-at;
        const auto d=length(dir);
        input.aim=dir+target->velocity*(d/24.f);
        input.fire=best<40;
        input.pulse=d<4.35f && input.fire;
        if (!input.fire) {
            const auto& grid=pilot_grid?*pilot_grid:nav_;
            auto goal=pilot_grid?grid.project(at,target->pos):std::optional<Vec>(target->pos);
            auto path=goal?grid.find(at,*goal):sentinel::ai::Path{};
            input.move=path && path.points.size()>1?path.points[1]-at:dir;
        } else if (d>6.4f) input.move=unit(dir)+side(unit(dir))*.24f;
        else {
            auto strafe=side(unit(dir))*((tick_/85)%2?1.f:-1.f);
            input.move=strafe+unit(dir)*(d<3.f?-.64f:.09f);
            if (world_.sweep(at,.5f,input.move*1.2f)) input.move=strafe*(-1);
        }
    }
    for (const auto& b:shots_) {
        if (b.friendly) continue;
        const auto distance=hit_distance(b.pos,unit(b.velocity),at,.75f);
        if (distance<1.9f) {
            input.dash=!dash_;
            if (!dash_) input.move=side(unit(b.velocity));
            else if (distance<1.15f) input.pulse=true;
            break;
        }
    }
    return input;
}
std::uint64_t Battle::checksum() const {
    std::uint64_t value=14695981039346656037ULL;
    auto mix=[&](int n) {value=(value^unsigned(n))*1099511628211ULL;};
    auto pos=[&](Vec p){mix(int(std::round(p.x*1000)));mix(int(std::round(p.z*1000)));};
    auto agent=[&](const Agent& a){
        pos(a.pos);pos(a.facing);mix(a.hp);mix(a.cooldown);mix(a.windup);mix(a.stun);
        mix(int(a.intent));mix(int(a.anim.current));
    };
    agent(player_);
    for (const auto& a:foes_) agent(a);
    for (const auto& shot:shots_) {pos(shot.pos);pos(shot.velocity);mix(shot.life);}
    mix(int(tick_)); mix(int(result_));mix(dash_);mix(pulse_);mix(integrity_);mix(stats_.kills);
    return value;
}

std::string replay(const Missions& levels) {
    std::ostringstream os;
    unsigned i=0;
    for (const auto& level:levels) {
        Battle run(level);
        std::uint64_t hash=0;
        while (run.result()==Result::running && run.tick()<7200) {
            run.step(run.automatic());
            hash=(hash^run.checksum())*1099511628211ULL;
        }
        const auto& s=run.stats();
        os<<"sector="<<++i<<" result="<<(run.result()==Result::won?"won":"lost")
          <<" ticks="<<run.tick()<<" hp="<<run.hero().hp<<" core="<<run.core()<<" kills="<<s.kills
          <<" shots="<<s.fired<<" attacks="<<s.volleys<<" plans="<<s.plans<<" flanks="<<s.flanks
          <<" dodges="<<s.dodges<<" pulses="<<s.pulses<<" sparks="<<s.emitted<<" score="<<run.score()
          <<" checksum="<<std::hex<<hash<<std::dec<<'\n';
    }
    return os.str();
}
} // namespace front
