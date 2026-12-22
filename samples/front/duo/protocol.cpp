#include "protocol.hpp"
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace front::duo {
namespace {
int component(float v) {
    if (!std::isfinite(v)) throw std::invalid_argument("invalid control");
    return int(std::round(std::clamp(v,-1.f,1.f)*127));
}
// Little-endian integers with an explicit schema. Never send C++ object bytes.
struct Writer {
    Bytes buf;
    void u8(unsigned v) {
        if (v>255) throw std::range_error("byte overflow");
        buf.push_back(std::uint8_t(v));
    }
    void u16(unsigned v){u8(v&255);u8(v>>8);}
    void u32(unsigned v){u16(v&65535);u16(v>>16);}
    void dir(Vec v){u8(unsigned(component(v.x)+127));u8(unsigned(component(v.z)+127));}
    void pos(Vec v){
        for (float c:{v.x,v.z}) {
            if (!std::isfinite(c) || std::abs(c)>32.f) throw std::range_error("outside map");
            u16(unsigned(32768+int(std::round(c*1000))));
        }
    }
    void header(Type type,unsigned nonce,unsigned session){
        u16(0x4553);u8(1);u8(unsigned(type));u32(nonce);u32(session);
    }
    void agent(const Agent& a) {
        u8(unsigned(a.role));pos(a.pos);dir(a.facing);pos(a.target);dir(a.lock);
        u16(unsigned(a.hp));u16(unsigned(a.maximum));
        u8(unsigned(a.cooldown));u8(unsigned(a.flash));u8(unsigned(a.windup));
        u8(unsigned(a.stun));u8(unsigned(a.muzzle));u8(unsigned(a.dash));
        u8(unsigned(a.intent));u8(unsigned(a.anim.current));u16(a.anim.elapsed);
        u8(unsigned(a.anim.previous));u16(a.anim.past);
        dir(a.velocity*(1.f/16));
    }
};
struct Invalid {};
void require(bool valid){if (!valid) throw Invalid{};}
struct Reader {
    std::span<const std::uint8_t> bytes;
    unsigned u8(unsigned max=255){
        require(!bytes.empty());
        auto x=bytes.front();bytes=bytes.subspan(1);require(x<=max);return x;
    }
    unsigned u16(unsigned max=65535){
        unsigned x=u8();x|=u8()<<8;require(x<=max);return x;
    }
    unsigned u32(){unsigned x=u16();return x|(u16()<<16);}
    Vec dir(){return {float(int(u8(254))-127)/127,float(int(u8(254))-127)/127};}
    Vec pos(){return {float(int(u16())-32768)/1000,float(int(u16())-32768)/1000};}
    Type header(unsigned& nonce,unsigned& session){
        require(bytes.size()<=net::mtu && u16()==0x4553 && u8()==1);
        auto type=Type(u8(unsigned(Type::full)));
        nonce=u32();session=u32();
        require(nonce && type>=Type::join);
        return type;
    }
    void agent(Agent& a,unsigned id,bool pilot) {
        a.id=id;a.role=Role(u8(unsigned(Role::warden)));
        require(pilot==(a.role==Role::pilot));
        // Preserve the quantized components. Normalization here can move a
        // component across a rounding boundary on a subsequent serialization.
        a.pos=pos();a.facing=dir();a.target=pos();a.lock=dir();
        require(std::abs(a.pos.x)<=13 && std::abs(a.pos.z)<=8);
        a.hp=int(u16());a.maximum=int(u16(2000));require(a.hp<=a.maximum);
        a.cooldown=int(u8());a.flash=int(u8());a.windup=int(u8(33));
        a.stun=int(u8());a.muzzle=int(u8(9));a.dash=int(u8(12));
        a.intent=Intent(u8(unsigned(Intent::defeat)));a.anim.current=Action(u8(unsigned(Action::down)));a.anim.elapsed=u16();
        a.anim.previous=Action(u8(unsigned(Action::down)));a.anim.past=u16();
        a.velocity=dir()*16;
        require(!a.windup || length(a.lock)>.9f);
    }
};
}
Vec quantize(Vec v) {
    v=unit(v);
    return {float(component(v.x))/127,float(component(v.z))/127};
}
Bytes encode(const Request& r) {
    Writer w;
    w.header(r.type,r.nonce,r.session);w.u32(r.time);
    if (r.type==Type::controls) {
        if (r.bundle.size()>redundancy) throw std::length_error("too many commands");
        w.u8(unsigned(r.bundle.size()));
        for (auto& c:r.bundle) {
            w.u32(c.sequence);w.u16(c.view);w.dir(c.input.move);w.dir(c.input.aim);
            w.u8(unsigned(c.input.fire)+2*unsigned(c.input.dash)+4*unsigned(c.input.pulse));
        }
    }
    return w.buf;
}
std::optional<Request> request(std::span<const std::uint8_t> bytes) {
    try {
        Reader d{bytes};
        Request r;
        r.type=d.header(r.nonce,r.session);r.time=d.u32();
        require(r.type<=Type::leave && (r.type==Type::join)==(r.session==0));
        if (r.type==Type::controls) {
            auto count=d.u8(redundancy);
            for (unsigned i=0;i<count;++i) {
                Command c;
                c.sequence=d.u32();c.view=d.u16(deadline);
                require(c.sequence && (r.bundle.empty() || c.sequence==r.bundle.back().sequence+1));
                c.input.move=d.dir();c.input.aim=d.dir();
                auto flags=d.u8(7);
                c.input.fire=(flags&1)!=0;c.input.dash=(flags&2)!=0;c.input.pulse=(flags&4)!=0;
                r.bundle.push_back(c);
            }
        }
        require(d.bytes.empty());return r;
    } catch (Invalid&) {return {};}
}
Bytes encode(const Snapshot& p) {
    Writer w;
    w.header(p.type,p.nonce,p.session);
    if (p.type==Type::full) return w.buf;
    w.u32(p.serial);w.u32(p.echo);w.u32(p.ack);w.u8(p.slot);w.u8(p.mask);
    auto& s=p.state;
    w.u16(s.tick);w.u16(s.combos);w.u16(s.rewinds);w.u8(s.oldest);
    w.u8(unsigned(s.result));w.u8(unsigned(s.reinforced));
    for (auto& pilot:s.pilots) {
        w.agent(pilot.body);w.dir(pilot.thrust);w.pos(pilot.center);
        w.u8(unsigned(pilot.dash));w.u16(unsigned(pilot.pulse));w.u8(unsigned(pilot.repair));
        w.u16(pilot.damage);w.u16(pilot.hits);w.u16(pilot.shots);
    }
    for (auto& a:s.guards) w.agent(a);
    return w.buf;
}
std::optional<Snapshot> snapshot(std::span<const std::uint8_t> bytes) {
    try {
        Reader d{bytes};
        Snapshot p;
        p.type=d.header(p.nonce,p.session);
        if (p.type==Type::full) {require(d.bytes.empty() && !p.session);return p;}
        require(p.type==Type::snapshot && p.session);
        p.serial=d.u32();p.echo=d.u32();p.ack=d.u32();p.slot=d.u8(1);p.mask=d.u8(3);
        auto& s=p.state;
        s.tick=d.u16(deadline);s.combos=d.u16();s.rewinds=d.u16();s.oldest=d.u8(max_age);
        s.result=Result(d.u8(unsigned(Result::lost)));s.reinforced=d.u8(1)!=0;
        for (unsigned i=0;i<2;++i) {
            auto& pilot=s.pilots[i];
            d.agent(pilot.body,i,true);pilot.thrust=d.dir();pilot.center=d.pos();
            pilot.dash=int(d.u8(dash_delay));pilot.pulse=int(d.u16(pulse_delay));pilot.repair=int(d.u8(repair_time));
            pilot.damage=d.u16();pilot.hits=d.u16();pilot.shots=d.u16();
            require(pilot.body.maximum && pilot.hits<=pilot.shots);
        }
        for (unsigned i=0;i<enemies;++i) d.agent(s.guards[i],i,false);
        require(d.bytes.empty() && s.guards[0].role==Role::warden && s.guards[0].maximum);
        return p;
    } catch (Invalid&) {return {};}
}
} // namespace front::duo
