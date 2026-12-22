#include "match.hpp"
#include <algorithm>
#include <charconv>
#include <iostream>
#include <sstream>

namespace {
using namespace front::league;
constexpr std::array stages{"initial","middle","final"};
constexpr unsigned validation=4000000;
int number(std::string_view text,int lo,int hi) {
    int v{};
    auto end=text.data()+text.size();
    auto parsed=std::from_chars(text.data(),end,v);
    if (parsed.ec!=std::errc{} || parsed.ptr!=end || v<lo || v>hi)
        throw std::invalid_argument("number outside supported range");
    return v;
}
void compare(const fs::path& path,int pairs) {
    std::cout<<"stage,script,map,first_seed,pairs,wins,draws,losses,turns,points,damage,timeouts\n";
    for (auto stage:stages) {
        const auto policy=load(path/(std::string(stage)+".policy"));
        for (int k=0;k<4;++k) for (int m=0;m<maps;++m) {
            Rules rules{validation+unsigned(std::min(m,3))*10000,m,9};
            auto r=series({&policy},{nullptr,Script(k)},rules,pairs);
            std::cout<<stage<<','<<opponents[k]<<','<<m<<','<<rules.seed<<','<<pairs<<','<<r.wins<<','
                     <<r.draws<<','<<r.losses<<','<<r.turns<<','<<r.points<<','<<r.damage<<','<<r.timeouts<<'\n';
        }
    }
}
void balance(const fs::path& path,int n) {
    auto policy=load(path);
    std::cout<<"map,goal,first_seed,games,blue,violet,draws,turns,blue_points,violet_points,knockouts,timeouts\n";
    for (int map=0;map<maps;++map) for (int goal:{6,9,12}) {
        const unsigned seed=5000000+unsigned(std::min(map,3))*10000;
        Results r;
        int violet=0,kos=0;
        for (int k=0;k<n;++k) {
            auto replay=play({seed+unsigned(k),map,goal},{&policy},{&policy});
            auto& s=replay.back().state;
            r.add(s,0);violet+=s.mech[1].score;
            kos+=!s.mech[0].hp || !s.mech[1].hp;
        }
        std::cout<<map<<','<<goal<<','<<seed<<','<<n<<','<<r.wins<<','<<r.losses<<','<<r.draws
                 <<','<<r.turns<<','<<r.points<<','<<violet<<','<<kos<<','<<r.timeouts<<'\n';
    }
}
void analyze(const Replay& replay) {
    std::cout<<"turn,blue_action,violet_action,hp0,hp1,score0,score1,damage0,damage1,blocked0,blocked1,"
                "relocation,collision,reward0,outcome,digest\n";
    for (std::size_t i=1;i<replay.size();++i) {
        auto& f=replay[i];auto& s=f.state;auto& t=f.turn;
        std::cout<<s.turn<<','<<names[int(t.actions[0])]<<','<<names[int(t.actions[1])]<<','
                 <<s.mech[0].hp<<','<<s.mech[1].hp<<','<<s.mech[0].score<<','<<s.mech[1].score<<','
                 <<t.damage[0]<<','<<t.damage[1]<<','<<t.reflected[0]<<','<<t.reflected[1]<<','
                 <<t.relocated<<','<<t.collision<<','<<t.reward<<','<<int(s.outcome)<<','<<digest(s)<<'\n';
    }
}
void trace(const fs::path& path) {
    const auto policy=load(path);
    unsigned games=0,turns=0;
    for (int map=0;map<maps;++map) for (int k=0;k<4;++k) {
        auto replay=play({validation+unsigned(k),map,9},{&policy},{nullptr,Script(k)});
        std::stringstream saved;
        write(saved,replay);
        auto verified=read(saved);
        auto& last=verified.back().state;
        ++games;turns+=unsigned(last.turn);
        std::cout<<"map="<<map<<" script="<<opponents[k]<<" steps="<<last.turn
                 <<" outcome="<<int(last.outcome)<<" digest="<<digest(last)<<'\n';
    }
    std::cout<<"games="<<games<<" turns="<<turns<<" replay=verified\n";
}
}
int main(int argc,char** argv) {
    try {
        const auto cmd=argc>=2?std::string_view(argv[1]):"";
        if (cmd=="--trace" && argc==3) trace(argv[2]);
        else if (cmd=="--league" && (argc==3 || argc==4)) compare(argv[2],argc==4?number(argv[3],1,4096):128);
        else if (cmd=="--balance" && (argc==3 || argc==4)) balance(argv[2],argc==4?number(argv[3],1,4096):256);
        else if (cmd=="--record" && argc==6) {
            auto p=load(argv[2]);
            auto m=number(argv[3],0,maps-1),seed=number(argv[4],0,2147483647);
            auto it=std::find(opponents.begin(),opponents.end(),std::string_view(argv[5]));
            if (it==opponents.end()) throw std::invalid_argument("unknown script");
            write(std::cout,play({unsigned(seed),m,9},{&p},{nullptr,Script(it-opponents.begin())}));
        } else if (cmd=="--replay" && argc==3) analyze(replay_file(argv[2]));
        else {
            std::cerr<<"SentinelArena --league FOLDER [pairs] | --balance POLICY [games] | --trace POLICY\n"
                       "              --record POLICY map seed random|rush|keeper|duelist | --replay FILE\n";
            return 2;
        }
        return std::cout?0:1;
    } catch (const std::exception& e) {std::cerr<<e.what()<<'\n';return 1;}
}
