#include "match.hpp"
#include <fstream>
#include <sstream>
namespace front::league {
namespace {
std::ifstream open(const fs::path& path) {
    if (!fs::is_regular_file(path) || fs::file_size(path)>131072)
        throw std::invalid_argument("missing or oversized input");
    std::ifstream file(path,std::ios::binary);
    if (!file) throw std::runtime_error("cannot open input");
    return file;
}
}
Policy load(const fs::path& path) {
    auto input=open(path);
    return Policy::read(input);
}
Policy::Prediction Controller::decide(const State& s,int side) const {
    if (policy) return (*policy)(observe(s,side),legal(s,side));
    Policy::Prediction p;
    p.action=std::size_t(scripted(s,side,script));
    p.probability[p.action]=1;
    return p;
}
Replay play(Rules rules,Controller blue,Controller violet) {
    Replay log;
    log.reserve(turn_limit+1);
    auto state=reset(rules);
    log.push_back(Frame{state});
    while (state.outcome==Outcome::active) {
        auto a=blue.decide(state,0),b=violet.decide(state,1);
        auto events=step(state,{Move(a.action),Move(b.action)});
        log.push_back({state,events,{a,b}});
    }
    return log;
}
void write(std::ostream& out,const Replay& match) {
    if (match.size()<2 || match.size()>turn_limit+1 || match.back().state.outcome==Outcome::active)
        throw std::invalid_argument("incomplete match");
    const auto r=match.front().state.rules;
    out<<"SE_DUEL 1 "<<r.seed<<' '<<r.map<<' '<<r.goal<<' '<<match.size()-1<<'\n';
    for (std::size_t i=1;i<match.size();++i) {
        auto& f=match[i];
        out<<i<<' '<<int(f.turn.actions[0])<<' '<<int(f.turn.actions[1])<<' '<<digest(f.state)<<'\n';
    }
    if (!out) throw std::runtime_error("cannot write replay");
}
Replay read(std::istream& in) {
    std::string tag;
    unsigned version{};
    Rules r;
    int count{};
    if (!(in>>tag>>version>>r.seed>>r.map>>r.goal>>count) ||
        tag!="SE_DUEL" || version!=1 || count<1 || count>turn_limit)
        throw std::invalid_argument("bad replay header");
    State state=reset(r);
    Replay log{Frame{state}};
    for (int i=1;i<=count;++i) {
        int turn{},a{},b{};
        std::uint64_t expected{};
        if (!(in>>turn>>a>>b>>expected) || turn!=i || state.outcome!=Outcome::active)
            throw std::invalid_argument("bad replay step");
        auto t=step(state,{Move(a),Move(b)});
        if (digest(state)!=expected) throw std::invalid_argument("replay diverged on turn "+std::to_string(i));
        log.push_back(Frame{state,t});
    }
    in>>std::ws;
    if (!in.eof() || state.outcome==Outcome::active) throw std::invalid_argument("incomplete or extra replay data");
    return log;
}
Replay replay_file(const fs::path& path) {
    auto input=open(path);
    return read(input);
}
void Results::add(const State& s,int side) {
    if (s.outcome==Outcome::active) throw std::invalid_argument("unfinished match");
    int v=result(s,side);
    wins+=v>0;losses+=v<0;draws+=v==0;turns+=s.turn;
    timeouts+=s.turn==turn_limit;
    points+=s.mech[side].score;damage+=max_hp-s.mech[1-side].hp;
}
Results series(Controller candidate,Controller rival,Rules start,int pairs) {
    if (pairs<1 || pairs>100000) throw std::invalid_argument("invalid pair count");
    Results total;
    for (int k=0;k<pairs;++k,++start.seed) {
        for (int side=0;side<2;++side) {
            auto state=reset(start);
            while (state.outcome==Outcome::active) {
                auto a=(side?rival:candidate).decide(state,0).action;
                auto b=(side?candidate:rival).decide(state,1).action;
                step(state,{Move(a),Move(b)});
            }
            total.add(state,side);
        }
    }
    return total;
}
} // namespace front::league
