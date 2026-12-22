#include "director.hpp"
#include "sentinel/core/job_pool.hpp"
#include <charconv>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <algorithm>

namespace front::tactics {
namespace {
constexpr unsigned first_seed=7300000;
unsigned number(std::string_view str,unsigned low,unsigned high) {
    unsigned n{};
    const auto end=str.data()+str.size();
    const auto r=std::from_chars(str.data(),end,n);
    if (r.ec!=std::errc{} || r.ptr!=end || n<low || n>high)
        throw std::invalid_argument("tactical benchmark argument out of range");
    return n;
}
struct Run {
    std::uint64_t hash{};
    std::string csv;
};
Run trial(const Level& level,unsigned sector,unsigned seed,Pilot skill,Mode mode,
          const Brain& brain,std::ostream* log=nullptr) {
    Battle b(variant(level,seed));
    Director command(mode);
    Driver driver{skill,seed};
    Run result;
    if (log) *log<<"tick,alive,visible,hp,core,pilot_x,pilot_z,nearest,fire,kills,reason,proposed,applied,tempo,"
                    "roles,close,pincer,dodge,siege,mask\n"<<std::fixed<<std::setprecision(5);
    while (b.result()==Result::running && b.tick()<limit) {
        auto orders=command.advance(b,brain);
        if (log && b.tick()==command.last().tick) {
            const auto& d=command.last();
            *log<<b.tick()<<','<<d.scene.active<<','<<d.scene.visible<<','<<b.hero().hp<<','<<b.core()<<','
                <<b.hero().pos.x<<','<<b.hero().pos.z<<','<<d.scene.observation[12]*32<<','
                <<b.stats().fired<<','<<b.stats().kills<<','<<reasons[int(d.reason)]<<','
                <<names[int(d.proposal.tactic)]<<','<<names[int(orders.tactic)]<<','<<orders.tempo;
            for (auto p:d.prediction.probability) *log<<','<<p;
            *log<<',';
            for (auto m:d.scene.mask) *log<<m;
            *log<<'\n';
        }
        b.step(driver.act(b),orders);
        result.hash=(result.hash^b.checksum())*1099511628211ULL;
    }
    const auto& n=command.stats();
    std::ostringstream row;
    row<<seed<<','<<sector+1<<','<<pilots[int(skill)]<<','<<modes[int(mode)]<<','
       <<(b.result()==Result::won?"won":b.result()==Result::lost?"lost":"timeout")<<','
       <<b.tick()<<','<<b.hero().hp<<','<<b.core()<<','<<b.stats().kills<<','<<b.stats().fired<<','
       <<b.stats().volleys<<','<<n.samples<<','<<n.inferred<<','<<n.committed<<','<<n.different<<','
       <<n.fallback<<','<<n.forced<<','<<n.changes<<','<<n.relief<<','<<n.pressure;
    for (auto a:n.actions) row<<','<<a;
    row<<','<<std::hex<<result.hash<<'\n';
    result.csv=row.str();
    return result;
}
}
int cli(const fs::path& folder,int argc,char** argv) {
    const auto levels=missions(folder);
    const std::string_view cmd=argv[1];
    const bool trace=cmd=="--tactics-trace",log=cmd=="--tactics-log";
    if ((trace && argc!=2) || (log && (argc<6 || argc>7)) || (!trace && !log && argc>5)) {
        std::cerr<<"--tactics-trace | --tactics-bench [count [seed [model]]] | "
                     "--tactics-log sector pilot mode seed [model]\n";
        return 2;
    }
    const auto model=(!trace && argc==(log?7:5))?fs::path(argv[argc-1]):folder/"policies"/"squad.policy";
    const auto brain=Brain::load(model);
    if (!brain.policy) throw std::invalid_argument("cannot benchmark a missing or invalid squad model");
    if (log) {
        const auto sector=number(argv[2],1,3)-1;
        trial(levels[sector],sector,number(argv[5],0,2147483647),Pilot(number(argv[3],1,3)-1),
              Mode(number(argv[4],1,4)-1),brain,&std::cout);
        return 0;
    }
    const auto count=argc>2?number(argv[2],1,512):1;
    const auto start=argc>3?number(argv[3],0,2147483136):first_seed;
    const auto groups=trace?3u:count*9;
    std::vector<std::array<Run,4>> table(groups);
    sentinel::JobPool pool(std::min(6u,groups));
    pool.distribute(groups,1,[&](auto begin,auto end) {
        for (auto j=begin;j<end;++j) {
            const auto sector=unsigned(j%3);
            const auto skill=trace?Pilot::line:Pilot((j/3)%3);
            auto& block=table[j];
            for (int k=0;k<4;++k)
                block[k]=trial(levels[sector],sector,start+unsigned(j/9),skill,Mode(k),brain);
            if (block[0].hash!=block[1].hash) throw std::runtime_error("shadow mode changed the simulation");
        }
    });
    std::cout<<"seed,sector,pilot,mode,result,ticks,hp,core,kills,shots,volleys,samples,inferred,committed,"
               "proposals,fallback,forced,changes,relief,pressure,roles,close,pincer,dodge,siege,checksum\n";
    for (const auto& block:table) for (const auto& r:block) std::cout<<r.csv;
    return 0;
}
} // namespace front::tactics
