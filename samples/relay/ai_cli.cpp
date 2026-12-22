#include "game.hpp"
#include "front/battle.hpp"
#include "front/tactics/director.hpp"
#include "front/field.hpp"
#include "traffic.hpp"
#include <charconv>
#include "npc/dialogue.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <sstream>

namespace relay {
int script_demo(Map,const std::filesystem::path&,std::string_view,const std::filesystem::path&);
}
namespace {
using namespace relay;
namespace fs=std::filesystem;

fs::path assets_folder(const fs::path& program) {
#ifdef _WIN32
    (void)program;
    const auto base=ai::application_dir();
#else
    const auto base=fs::absolute(program).parent_path();
#endif
    for (const auto& folder : {base,base.parent_path(),fs::current_path()}) {
        auto path=folder/"assets"/"relay07";
        if (fs::is_regular_file(path/"sector.map")) return path;
    }
    throw std::runtime_error("cannot find assets/relay07/sector.map");
}

Map load_map(const fs::path& program) {
    std::ifstream in(assets_folder(program)/"sector.map");
    return parse_map(std::string(std::istreambuf_iterator<char>(in),{}));
}

std::string describe(const Game& game,bool detail) {
    constexpr std::array names{"patrol","investigate","track","flank","intercept","search","scan"};
    const auto& contact=game.squad().contact();
    std::ostringstream out;
    out<<std::fixed<<std::setprecision(3);
    if (!contact) out<<"clear";
    else out<<(contact->observation.source==ai::Source::visual?"sight":"sound")
            <<"@"<<contact->reporter;
    game.entities().each<Drone>([&](sentinel::Entity,const Drone& d) {
        out<<" "<<d.id<<"="<<names.at(static_cast<unsigned>(d.intent.action));
        if (detail) {
            out<<"("<<d.at.x<<","<<d.at.z<<","<<d.angle<<" evidence="<<d.memory.evidence
               <<" target="<<d.requested.x<<","<<d.requested.z<<" path="<<d.plans<<"/"<<d.waypoint<<")";
        }
    });
    return out.str();
}

int drill(const Map& map,bool detail) {
    Game game(map);
    game.start_drill();
    const auto& nav=game.grid();
    std::cout<<"Relay 07 | "<<map.flights.size()<<" agents | grid="<<nav.width()<<"x"<<nav.height()
             <<" walkable="<<nav.walkable()<<" | fixed=60Hz\n";
    std::string last;
    bool investigate=false,track=false,flank=false,intercept=false,search=false,recovered=false;
    while (game.playing_demo() && game.stats().ticks<1800) {
        game.step({});
        const auto& p=game.pilot();
        const auto row=describe(game,detail);
        if (detail || row!=last) {
            std::cout<<std::setw(4)<<game.stats().ticks<<" "<<row<<" pilot=("<<std::fixed<<std::setprecision(3)
                     <<p.at.x<<","<<p.at.z<<") alert="<<p.alert<<" captures="<<p.captures;
            if (const auto& c=game.squad().contact()) {
                std::cout<<" intel=("<<c->observation.at.x<<","<<c->observation.at.z<<") age="
                         <<game.stats().ticks-c->observation.tick;
            }
            std::cout<<'\n';
        }
        last=row;
        game.entities().each<Drone>([&](sentinel::Entity,const Drone& d) {
            investigate|=d.intent.action==Action::investigate;
            track|=d.intent.action==Action::track;
            flank|=d.intent.action==Action::flank;
            intercept|=d.intent.action==Action::intercept;
            search|=d.order.duty==ai::Duty::search;
        });
        recovered|=search && !game.squad().contact();
    }
    const auto& t=game.telemetry();
    std::cout<<"ticks="<<game.stats().ticks<<" visual_samples="<<t.observations<<" sound_responses="
             <<t.investigations<<" preemptions="<<t.interruptions<<" plans="<<t.plans
             <<" expanded="<<t.expansions<<" failed="<<t.failed<<" captures="<<game.pilot().captures<<'\n';
    const bool ok=investigate && track && flank && intercept && search && recovered && !t.failed;
    std::cout<<"drill="<<(ok?"complete":"incomplete")<<'\n';
    return ok?0:1;
}

int local_probe(const Map& map) {
    Game game(map);
    npc::Dialogue talk({},ai::local_model());
    if (!talk.available()) throw std::runtime_error("model unavailable, check model/ and AVX2");
    const auto ask=[&](std::string text) {
        talk.ask(game,std::move(text));
        while (talk.busy()) {
            talk.update(game);
            std::this_thread::sleep_for(std::chrono::milliseconds{1});
        }
        const auto& answer=talk.history().back();
        std::cout<<"model="<<(answer.source==npc::Source::local?"qwen":"fallback")
            <<" latency_ms="<<talk.latency()<<" answer="<<answer.text<<std::endl;
        return answer.source==npc::Source::local;
    };
    talk.ask(game,"记住 叫我北辰");
    const bool chat=ask("你好，请介绍一下你自己。") && !talk.pending();
    const bool single=ask("请去修复B站") && talk.pending()==Goal::b;
    const bool full=ask("请恢复全部中继站的供电") && talk.pending()==Goal::all;
    if (full) talk.confirm(game);
    for (int i=0;i<2400 && game.partner().busy();++i) {
        game.step({});
        talk.update(game);
    }
    std::cout<<"chat="<<chat<<" single="<<single<<" all="<<full<<" powered="<<game.progress().count()
        <<" ticks="<<game.stats().ticks<<" notes="<<talk.memory().notes().size()<<std::endl;
    return chat && single && full && game.progress().open()?0:1;
}

int partner_run(const Map& map) {
    Game game(map);
    game.dispatch(Goal::all);
    const auto& bot=game.partner();
    std::cout<<"plan=";
    constexpr std::array tasks{"A","B","C","DOCK"};
    for (std::size_t i=0;i<bot.plan.actions.size();++i)
        std::cout<<(i?">":"")<<tasks.at(bot.plan.actions[i]);
    std::cout<<" estimated_ticks="<<bot.plan.cost<<" states="<<bot.plan.expanded<<'\n';
    for (int i=0;i<2400 && bot.busy();++i) {
        const auto current=bot.current;
        game.step({});
        if (current!=bot.current) std::cout<<"tick="<<game.stats().ticks
            <<" powered="<<game.progress().count()<<" battery="<<bot.energy<<" repairs="<<bot.repairs
            <<" charges="<<bot.charges<<'\n';
    }
    const bool ok=bot.phase==Phase::done && game.progress().open() && bot.repairs==3 &&
        bot.charges==1 && !game.space().ray({10,0},{1,0},2,{wall_layer,false});
    std::cout<<"partner="<<(ok?"complete":"incomplete")<<'\n';
    return ok?0:1;
}

int traffic_trace(const Map& map,bool stress) {
    const int ticks=stress?3600:960;
    Traffic run(map,stress?4096:256);
    sentinel::JobPool pool(4);
    std::cout<<"scenario=transfer seed=7 agents="<<run.crowd().agents().size()<<" hz=60\n";
    std::vector<double> samples;
    for (int i=0;i<ticks;++i) {
        if (i==60 && !run.avoid(Vec{0,0})) return 1;
        if (i==120 && !run.move_pad(1,{8.0f,0})) return 1;
        if (i==180 && !run.avoid(std::nullopt)) return 1;
        const auto sample=run.step(Solver::parallel,&pool);
        if (sample.stats.unreachable) return 1;
        samples.push_back(sample.total_ms);
        if ((i+1)%(stress?600:120)==0 || i==59 || i==179) std::cout<<"step="<<i+1<<" builds="<<run.builds()
            <<" checks="<<sample.stats.candidates<<" neighbours="<<sample.stats.neighbours
            <<" arrivals="<<sample.stats.deliveries<<" checksum="<<std::hex<<run.crowd().checksum()<<std::dec<<'\n';
    }
    const auto arrived=std::count_if(run.crowd().agents().begin(),run.crowd().agents().end(),
        [](const auto& agent){return agent.arrivals>0;});
    if (!arrived) return 1;
    std::cout<<"distinct_delivered="<<arrived<<'\n';
    if (stress) {
        const auto time=distribution(std::move(samples));
        std::cout<<"median_ms="<<time.median<<" p95_ms="<<time.p95<<" peak_ms="<<time.peak<<'\n';
    }
    std::cout<<"transfer=complete\n";
    return 0;
}

unsigned parse_count(std::string_view text,unsigned limit) {
    unsigned n=0;
    const char* end=text.data()+text.size();
    const auto [next,err]=std::from_chars(text.data(),end,n);
    if (err!=std::errc{} || next!=end || !n || n>limit) throw std::invalid_argument("invalid benchmark size");
    return n;
}
int traffic_bench(const Map& map,int argc,char** argv) {
    std::vector<unsigned> sizes{128,512,1024,2048};
    if (argc>=3) sizes={parse_count(argv[2],4096)};
    const unsigned ticks=argc>=4?parse_count(argv[3],2000):120;
    constexpr unsigned warmup=12;
    std::cout<<"agents,solver,workers,seed,warmup,steps,median_ms,p95_ms,max_ms,mean_candidates,checksum,match\n";
    Traffic run(map,sizes.front());
    for (auto n:sizes) {
        run.spawn(n);
        auto result=run.compare(ticks,warmup,4);
        for (int i=0;i<3;++i) {
            const auto& row=result.trials[i];
            std::cout<<n<<','<<method_keys[i]<<','<<(i==2?result.workers:1)<<",7,"<<warmup<<','<<ticks
                <<std::fixed<<std::setprecision(6)<<','<<row.time.median<<','<<row.time.p95<<','<<row.time.peak
                <<','<<std::setprecision(1)<<row.mean_checks<<','<<std::hex<<row.checksum<<std::dec
                <<','<<(result.equal?"yes":"no")<<'\n';
        }
        if (!result.equal) return 1;
    }
    return 0;
}

int benchmark(const Map& map) {
    Game game(map);
    const auto& grid=game.grid();
    std::vector<Vec> cells;
    for (int z=0;z<grid.height();++z) for (int x=0;x<grid.width();++x) {
        const Vec p=deck.lo+Vec{float(x)+0.5f,float(z)+0.5f}*nav_cell;
        if (grid.clear(p,p)) cells.push_back(p);
    }
    if (cells.empty()) throw std::runtime_error("no open cells");
    constexpr std::size_t queries=4096;
    std::size_t reached=0,expanded=0,raw=0,smoothed=0;
    std::uint32_t seed=7;
    const auto point=[&] {
        seed=1664525u*seed+1013904223u;
        return cells[seed%cells.size()];
    };
    const auto start=std::chrono::steady_clock::now();
    for (std::size_t i=0;i<queries;++i) {
        const auto from=point();
        const auto to=point();
        const auto path=grid.find(from,to);
        if (!path) continue;
        ++reached;
        expanded+=path.expanded;
        raw+=path.raw_points;
        smoothed+=path.points.size();
    }
    const auto ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
    std::cout<<"map=relay07 gate=closed seed=7 queries="<<queries<<" found="<<reached
             <<" unreachable="<<queries-reached<<" expanded="<<expanded<<" raw="<<raw
             <<" smoothed="<<smoothed<<" elapsed_ms="<<std::fixed<<std::setprecision(3)<<ms<<'\n';
    return reached?0:1;
}
} // namespace

int main(int argc,char** argv) {
    try {
        const std::string_view mode=argc>1?argv[1]:"";
        if (mode=="--tactics-trace" || mode=="--tactics-bench" || mode=="--tactics-log")
            return front::tactics::cli(assets_folder(argv[0])/"front",argc,argv);
        if (mode=="--campaign" && argc==2) return front::verify_campaign(assets_folder(argv[0])/"front");
        if (mode=="--battle-trace" && argc==2) return front::field_trace();
        if ((mode=="--battle-bench" || mode=="--battle-stress") && argc<=4)
            return front::field_cli(mode=="--battle-stress",argc,argv);
        if (((mode=="--script" || mode=="--script-stress") && argc==2) ||
            (mode=="--script-profile" && argc==3 && fs::path(argv[2]).extension()==".json"))
            return script_demo(load_map(argv[0]),assets_folder(argv[0]),mode,argc==3?argv[2]:"");
        if (mode=="--crowd-bench" && argc<=4) return traffic_bench(load_map(argv[0]),argc,argv);
        if ((mode=="--crowd" || mode=="--crowd-stress") && argc==2)
            return traffic_trace(load_map(argv[0]),mode=="--crowd-stress");
        if (argc>2 || !(mode.empty() || mode=="--trace" || mode=="--bench" || mode=="--partner" || mode=="--local")) {
            std::cerr<<"Usage: SentinelAI [--battle-trace | --battle-bench [agents [ticks]] | --battle-stress [agents [ticks]] | "
                        "--trace | --bench | --partner | --local | --campaign | --script | --script-stress | "
                        "--script-profile file.json | --crowd | --crowd-stress | --crowd-bench [agents [ticks]] ]\n";
            return 2;
        }
        const auto map=load_map(argv[0]);
        if (mode=="--local") return local_probe(map);
        if (mode=="--partner") return partner_run(map);
        return mode=="--bench"?benchmark(map):drill(map,mode=="--trace");
    } catch (const std::exception& e) {
        std::cerr<<e.what()<<'\n';
        return 1;
    }
}
