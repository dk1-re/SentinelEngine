#include "editor/document.hpp"
#include "director.hpp"
#include <chrono>
#include <filesystem>
#include <iomanip>
#include <iostream>

namespace relay {
namespace fs=std::filesystem;
namespace {
void expect(bool ok,const char* message) {
    if (!ok) throw std::runtime_error(message);
}

int memory_benchmark(const Script& spec) {
    // Same source and inputs. The control version first copies the context
    // into a newly allocated Lua table every tick.
    Script control=spec;
    control.source=R"(local _ENV = {
    tick=tick, period=period, powered=powered, alert=alert, captures=captures,
    repairs=repairs, waves=waves, points=points, last=last, emit=emit
}
)"+spec.source;
    Director a,b;
    expect(a.install(control,{}) && b.install(spec,{}),"script setup failed");
    auto run=[&](std::uint64_t step) {
        const Snapshot s{step,int((step/101)%4),0,0,step%2?0.4f:0.1f};
        const auto x=a.update(s), y=b.update(s);
        expect(x.pulse==y.pulse && x.radius==y.radius && x.order==y.order && x.player==y.player &&
               x.guards==y.guards && x.award==y.award && a.ledger().points==b.ledger().points,
               "script effects diverged");
    };
    constexpr std::uint64_t warm=256,count=100000;
    for (std::uint64_t i=1;i<=warm;++i) run(i);
    const auto ma=a.memory(),mb=b.memory();
    for (std::uint64_t i=1;i<=count;++i) run(i+warm);
    expect(!a.faults() && !b.faults(),"fault during allocation comparison");
    for (auto* engine:{&a,&b}) {
        auto h=engine->memory();
        const auto before=engine==&a?ma:mb;
        std::cout<<"context="<<(engine==&a?"new-table":"proxy")<<" warmup="<<warm<<" steps="<<count
            <<" allocations="<<h.allocations-before.allocations<<" before_bytes="<<before.live
            <<" live_bytes="<<h.live<<" peak_bytes="<<h.peak<<" denied="<<h.denied
            <<" points="<<engine->ledger().points<<'\n';
    }
    expect(b.memory().allocations-mb.allocations<a.memory().allocations-ma.allocations,
           "no allocation improvement");
    std::cout<<"effects=identical\n";
    return 0;
}
} // namespace

int script_demo(Map map,const fs::path& folder,std::string_view mode,const fs::path& trace) {
    const auto basic=read_script(folder/"mission.lua");
    if (mode=="--script-stress") return memory_benchmark(basic);
    auto fast=read_script(folder/"sprint.lua",60);
    Game game(std::move(map),false,{},true);
    expect(game.reload(basic),"could not load mission.lua");
    const auto& d=game.director();
    for (int i=1;i<=900;++i) {
        if (i==241) expect(game.reload(fast),"live update failed");
        if (i==341) expect(!game.reload({"emit('award', 999) while true do end"}),"timeout not rejected");
        if (i==491) {
            auto broken=fast;
            broken.source="if tick == 520 then emit('award', 999) emit('pace', 99, 1) end\n"+fast.source;
            expect(game.reload(broken),"staging failed");
        }
        if (i==621) expect(game.reload(basic),"unable to restore default");
        game.step({});
        if (i==1 || i==240 || i==241 || i==341 || i==491 || i==520 || i==621 || i==781 || i==900) {
            std::cout<<"tick="<<i<<" revision="<<d.version()<<" waves="<<d.ledger().waves
                <<" last="<<d.ledger().last<<" score="<<d.ledger().points<<" powered="<<game.progress().count()
                <<" rejects="<<d.rejected()<<" faults="<<d.faults()<<" investigations="
                <<game.telemetry().investigations<<'\n';
        }
        if (i==520) expect(d.version()==2 && d.faults()==1,"fallback failed");
    }
    expect(d.version()==4 && d.rejected()==1 && d.faults()==1 && game.progress().open() &&
           game.partner().repairs==3 && game.telemetry().investigations>0,"script scenario incomplete");
    if (mode=="--script-profile") {
        const auto& p=game.profile();
        studio::export_profile(trace,game);
        std::cout<<"window="<<p.size()<<" samples="<<p.width()*p.size()<<" buffer_bytes="<<p.bytes()<<'\n';
        std::cout<<std::fixed<<std::setprecision(3);
        for (std::size_t i=0;i<=p.width();++i) {
            auto q=p.summary(i);
            std::cout<<(i==p.width()?"tick":game.timings()[i].name)<<" median_us="<<q.median
                     <<" p95_us="<<q.p95<<" peak_us="<<q.peak<<'\n';
        }
    }
    std::cout<<"script=complete\n";
    return 0;
}
} // namespace relay
