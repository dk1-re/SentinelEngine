#include "director.hpp"
#include <algorithm>
#include <fstream>

namespace front::tactics {
Brain Brain::load(const fs::path& file) {
    std::error_code ec;
    const auto size=fs::file_size(file,ec);
    if (ec || size==0 || size>131072) return {{},bool(ec)};
    std::ifstream in(file,std::ios::binary);
    if (!in) return {{},true};
    try {return {Policy::read(in),false};}
    catch (const std::invalid_argument&) {return {};}
}

void Regulator::update(unsigned tick,int hp,int core) {
    if (tick<next) return;
    next=tick+120;
    damage=last_hp-hp+last_core-core;
    last_hp=hp;last_core=core;
    if (tick<ready) return;
    int target=tempo;
    if (hp<=45 || core<=50 || damage>=24) target=-1;
    else if (hp>=100 && core>=115 && damage<=6) target=1;
    else if (damage>=12 || (tempo<0 && damage<=6)) target=0;
    if (tempo!=target) {
        tempo+=(target>tempo?1:-1);
        ready=tick+240; // minimum dwell, with separate enter/exit thresholds
    }
}
struct Director::Context {
    Decision& d;
    const Brain& brain;
};
const Director::Tree& Director::program() {
    using Status=sentinel::ai::Status;
    const auto choose=[](const char* name,Reason reason,Maneuver action=Maneuver::roles) {
        return Tree::action(name,[=](Context& c) {
            c.d.reason=reason;c.d.proposal.tactic=action;
            return Status::success;
        });
    };
    static const Tree tree(Tree::selector("squad",{
        Tree::sequence("wave break",{
            Tree::condition("no contacts",[](const Context& c){return !c.d.scene.active;}),
            choose("stand by",Reason::idle)}),
        Tree::sequence("loss of model",{
            Tree::condition("missing",[](const Context& c){return !c.brain.policy;}),
            choose("original roles",Reason::offline)}),
        Tree::sequence("unprotected reactor",{
            Tree::condition("critical",[](const Context& c){return c.d.scene.defending && c.d.scene.core<=40;}),
            choose("finish siege",Reason::critical,Maneuver::siege)}),
        Tree::sequence("learned tactics",{
            Tree::action("masked forward pass",[](Context& c){
                auto& d=c.d;
                try {
                    d.prediction=(*c.brain.policy)(d.scene.observation,d.scene.mask);
                    d.inferred=true;
                } catch (const std::invalid_argument&) {return Status::failure;}
                return Status::success;
            }),
            Tree::condition("enough confidence",[](const Context& c) {
                auto& p=c.d.prediction;
                return p.action<c.d.scene.mask.size() && c.d.scene.mask[p.action] &&
                       p.probability[p.action]>=threshold;
            }),
            Tree::action("issue order",[](Context& c){
                c.d.reason=Reason::actor;
                c.d.proposal.tactic=Maneuver(c.d.prediction.action);
                return Status::success;
            })}),
        choose("abstain",Reason::unsure)
    }));
    return tree;
}
Orders Director::advance(const Battle& b,const Brain& brain) {
    if (b.result()!=Result::running) return {};
    if (b.tick()<next_) return decision_.applied;
    next_=b.tick()+interval;
    auto& n=counters_;
    const auto previous=decision_.applied;
    auto& d=decision_;
    d={};d.tick=b.tick();d.scene=sense(b);
    if (mode_!=Mode::classic) {
        Context context{d,brain};
        program().tick(tree_,context);
    }
    if (mode_==Mode::adaptive && brain.policy) {
        regulator_.update(b.tick(),b.hero().hp,b.core());
        if (d.reason==Reason::actor || d.reason==Reason::critical)
            d.proposal.tempo=regulator_.tempo;
    }
    // Shadow computes the complete suggestion while keeping the battle untouched.
    if (mode_==Mode::hybrid || mode_==Mode::adaptive) d.applied=d.proposal;
    n.changes+=n.samples && d.applied!=previous;
    ++n.samples;
    n.inferred+=d.inferred;
    n.fallback+=d.reason==Reason::offline || d.reason==Reason::unsure;
    n.forced+=d.reason==Reason::critical;
    n.different+=d.proposal.tactic!=Maneuver::roles;
    n.committed+=d.reason==Reason::actor && mode_!=Mode::shadow;
    n.relief+=d.applied.tempo<0;
    n.pressure+=d.applied.tempo>0;
    ++n.actions[std::size_t(d.applied.tactic)];
    std::move(trail_.begin()+1,trail_.end(),trail_.begin());
    trail_.back()=int(d.applied.tactic)+1;
    return d.applied;
}
} // namespace front::tactics
