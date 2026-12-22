#include "session.hpp"
#include <chrono>
#include <iostream>
#include <thread>

namespace {
using namespace front::duo;
using front::Result;
using Clock=std::chrono::steady_clock;
void pace(Clock::time_point& next) {
    using namespace std::chrono;
    next+=nanoseconds(16666667);
    auto now=Clock::now();
    if (now>next+milliseconds(200)) next=now;
    std::this_thread::sleep_until(next);
}
int host(Endpoint address) {
    Map map;
    HostSocket transport(map,address);
    auto& server=transport.server();
    unsigned previous=0,empty=0,done=0;
    std::cout<<"listening udp="<<transport.endpoint().port<<" tick_hz=60 snapshot_hz=20 capacity=2"<<std::endl;
    auto next=Clock::now();
    while (true) {
        transport.step();
        auto& state=server.state();
        if (server.mask()!=previous || server.time()%300==0) {
            previous=server.mask();
            std::cout<<"ready_mask="<<previous<<" tick="<<state.tick<<" boss="<<state.guards[0].hp
                     <<" skipped="<<server.skipped()<<std::endl;
        }
        if (state.result!=Result::running && ++done>=150) break;
        if (server.occupied()) empty=0;
        else if (++empty>=10800) break;
        pace(next);
    }
    std::cout<<summary(server.state())<<std::endl;
    return server.state().result==Result::running?3:0;
}
int bot(Endpoint address,unsigned mode) {
    Map map;
    PlayerSocket socket(map,address,mode);
    auto& c=socket.client();
    auto next=Clock::now();
    for (unsigned ticks=0;ticks<60*200;++ticks) {
        socket.step({},true);
        if (c.status()==Status::offline || c.status()==Status::full) {
            std::cerr<<(c.status()==Status::full?"room full":"server timeout")<<'\n';return 3;
        }
        if (c.status()==Status::finished) {
            auto& m=c.metrics();
            std::cout<<"slot="<<c.slot()+1<<" profile="<<mode<<" snapshots="<<m.accepted
                     <<" stale="<<m.stale<<" replays="<<m.replays<<" corrections="<<m.corrections
                     <<" peak_error_m="<<m.peak_error<<" peak_pending="<<m.peak_pending
                     <<" up_drop="<<socket.link.up.counters().dropped<<" down_drop="<<socket.link.down.counters().dropped
                     <<" rtt_ms="<<m.rtt<<'\n';
            std::cout<<summary(c.latest().state)<<std::endl;return 0;
        }
        pace(next);
    }
    std::cerr<<"match timeout\n";return 3;
}
}
int main(int argc,char** argv) {
    try {
        std::string_view cmd=argc>1?argv[1]:"";
        if (argc==2 && cmd=="--trace") {std::cout<<trace();return 0;}
        if (argc==1 || (cmd=="--host" && argc==2)) return host({0x7f000001,43090});
        if (cmd=="--host" && argc==4) return host(net::endpoint(argv[2],argv[3]));
        if (cmd=="--bot" && (argc==4 || argc==5)) {
            std::string_view mode=argc==5?argv[4]:"0";
            if (mode=="0" || mode=="1" || mode=="2")
                return bot(net::endpoint(argv[2],argv[3]),unsigned(mode[0]-'0'));
        }
        std::cerr<<"SentinelServer --host [bindIPv4 port] | --bot IPv4 port [0|1|2] | --trace\n";
        return 2;
    } catch (const std::exception& e) {std::cerr<<e.what()<<'\n';return 1;}
}
