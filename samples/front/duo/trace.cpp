#include "session.hpp"
#include <iomanip>
#include <sstream>
#include <stdexcept>

namespace front::duo {
namespace {
Bytes canonical(const State& s) {
    Snapshot snapshot;
    snapshot.nonce=1;snapshot.session=1;
    snapshot.state=s;
    return encode(snapshot);
}
void run(std::ostream& out,const Map& map,unsigned mode,unsigned seed) {
    constexpr Endpoint host{0x7f000001,43090};
    Server server(map,seed);
    Client a(map,host,111),b(map,host,222);
    std::array<Client*,2> clients{&a,&b};
    std::array<Link,2> links{Link(seed+53,mode),Link(seed+721,mode)};
    std::uint64_t hash=14695981039346656037ull;
    unsigned samples{};
    for (unsigned i=0;i<deadline+600;++i) {
        for (unsigned k=0;k<2;++k) {
            auto& link=links[k];auto& c=*clients[k];
            link.deliver(c);
            auto packet=c.step({},true);
            link.send(c.time(),std::move(packet));
            while (auto p=link.up.pop(c.time())) {
                p->peer={0x7f000001,std::uint16_t(30000+k)};
                server.accept(*p);
            }
        }
        for (auto p:server.step()) {
            unsigned k=p.peer.port-30000;
            p.peer=host;
            links.at(k).receive(clients.at(k)->time(),std::move(p));
        }
        if (server.state().tick!=samples) {
            samples=server.state().tick;
            const auto packet=canonical(server.state());
            for (auto byte:packet) hash=(hash^byte)*1099511628211ull;
            auto decoded=snapshot(packet);
            if (!decoded || encode(*decoded)!=packet) throw std::runtime_error("unstable snapshot encoding");
        }
        if (a.status()==Status::finished && b.status()==Status::finished) break;
    }
    auto& s=server.state();
    auto snapshot=canonical(s);
    bool identical=s.result!=Result::running && a.slot()!=b.slot() &&
        snapshot==canonical(a.display()) && snapshot==canonical(b.display());
    unsigned long long packets=0,drops=0,bytes=0;
    for (auto& link:links) for (auto c:{link.up.counters(),link.down.counters()}) {
        packets+=c.offered;drops+=c.dropped;bytes+=c.bytes;
    }
    auto& x=a.metrics();auto& y=b.metrics();
    out<<mode<<','<<seed<<','<<(s.result==Result::won?"won":s.result==Result::lost?"lost":"timeout")<<','
       <<s.tick<<','<<s.pilots[0].damage<<','<<s.pilots[1].damage<<','<<s.combos<<','<<s.rewinds<<','<<s.oldest
       <<','<<snapshot.size()<<','<<packets<<','<<drops<<','<<bytes<<','<<server.skipped()<<','
       <<x.accepted+y.accepted<<','<<x.stale+y.stale<<','<<x.interpolated+y.interpolated<<','
       <<x.replays+y.replays<<','<<x.corrections+y.corrections<<','<<std::max(x.peak_pending,y.peak_pending)
       <<','<<std::hex<<hash<<std::dec<<','<<(identical?"yes":"no")<<'\n';
    if (!identical) throw std::runtime_error("clients diverged from authoritative result");
}
}
std::string summary(const State& s) {
    std::uint64_t hash=14695981039346656037ull;
    for (auto byte:canonical(s)) hash=(hash^byte)*1099511628211ull;
    std::ostringstream out;
    out<<"result="<<(s.result==Result::won?"won":s.result==Result::lost?"lost":"interrupted")
       <<" ticks="<<s.tick<<" p1_damage="<<s.pilots[0].damage<<" p2_damage="<<s.pilots[1].damage
       <<" combos="<<s.combos<<" rewinds="<<s.rewinds<<" max_age="<<s.oldest
       <<" state_hash="<<std::hex<<hash;
    return out.str();
}
std::string trace() {
    Map map;
    std::ostringstream out;
    out<<"profile,seed,result,ticks,p1_damage,p2_damage,combos,rewinds,max_rewind_ticks,snapshot_bytes,"
         "offered,dropped,payload_bytes,skipped_inputs,accepted,stale,interpolated,replayed,corrections,"
         "max_pending,hash,converged\n";
    for (unsigned mode=0;mode<profiles.size();++mode)
        for (unsigned seed:{710u,711u,712u,713u,714u}) run(out,map,mode,seed);
    return out.str();
}
} // namespace front::duo
