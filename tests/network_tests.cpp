#include "front/duo/session.hpp"
#include <gtest/gtest.h>
#include <algorithm>
#include <chrono>
#include <thread>

namespace front::duo {
namespace {
constexpr Endpoint host{0x7f000001,43090},p1{0x7f000001,41001},p2{0x7f000001,41002};
Request join(unsigned nonce=7){return {Type::join,nonce,0,1,{}};}
Snapshot message(const Map& map) {
    Snapshot p;
    p.nonce=7;p.session=23;p.serial=interval;p.mask=3;
    p.state=Raid(map).state();
    return p;
}
TEST(Transport,EndpointRequiresAddressAndValidPort) {
    EXPECT_EQ(net::endpoint("127.0.0.1","43090"),host);
    EXPECT_EQ(net::endpoint("10.1.0.9","1").ip,0x0a010009u);
    for (auto ip:{"","127.0.1","127.0.0.256","x.0.0.1","1.2.3.4.","224.0.0.1"})
        EXPECT_THROW(net::endpoint(ip,"4000"),std::invalid_argument);
    for (auto port:{"0","-1","65536","3400a",""})
        EXPECT_THROW(net::endpoint("127.0.0.1",port),std::invalid_argument);
}
TEST(Transport,RealLoopbackRetainsSenderAndBytes) {
    net::Udp a,b;
    ASSERT_NE(a.local(),b.local());
    EXPECT_FALSE(b.receive());
    EXPECT_FALSE(a.send(b.local(),{}));
    EXPECT_FALSE(a.send(b.local(),Bytes(net::mtu+1,1)));
    Bytes bytes(net::mtu,42);
    ASSERT_TRUE(a.send(b.local(),bytes));
    for (int i=0;i<200;++i) {
        if (auto packet=b.receive()) {
            EXPECT_EQ(packet->peer,a.local());EXPECT_EQ(packet->bytes,bytes);return;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    FAIL()<<"UDP loopback unavailable";
}
TEST(Transport,DelayJitterLossAndQueueLimit) {
    net::DelayLine q;
    q.push(4,{host,{1}},{3,0,0});
    q.push(4,{host,{2}},{1,0,0});
    q.push(4,{host,{3}},{0,0,100});
    ASSERT_FALSE(q.pop(4));
    auto first=q.pop(5),second=q.pop(7);
    ASSERT_TRUE(first && second);
    ASSERT_EQ(first->bytes[0],2);
    ASSERT_EQ(second->bytes[0],1);
    EXPECT_EQ(q.counters().delivered,2u);
    EXPECT_EQ(q.counters().dropped,1u);
    EXPECT_THROW(q.push(8,{host,{}},{1,2,0}),std::invalid_argument);
    for (int i=0;i<400;++i) q.push(10,{host,{1}},{2,0,0});
    EXPECT_EQ(q.size(),256u);EXPECT_EQ(q.counters().dropped,145u);
}
TEST(Transport,SeededDelayIsRepeatable) {
    net::DelayLine x(123),y(123);
    for (unsigned i=0;i<300;++i) {
        for (auto q:{&x,&y}) q->push(i,{p1,{std::uint8_t(i)}},profiles[2]);
        auto a=x.pop(i),b=y.pop(i);
        ASSERT_EQ(bool(a),bool(b));
        if (a) {
            EXPECT_EQ(a->bytes,b->bytes);
        }
    }
    EXPECT_GT(x.counters().dropped,5u);
    EXPECT_LT(x.counters().dropped,70u);
}
TEST(Wire,SnapshotIsBoundedAndRoundTrips) {
    Map map;
    auto p=message(map);
    p.state.pilots[0].body.pos={1.1234f,-2.6781f};
    auto bytes=encode(p);
    EXPECT_EQ(bytes.size(),355u);
    EXPECT_LE(bytes.size(),net::mtu);
    auto d=snapshot(bytes);
    ASSERT_TRUE(d);
    EXPECT_EQ(d->nonce,7u);
    EXPECT_EQ(d->state.guards[0].hp,1680);
    EXPECT_LT(length(d->state.pilots[0].body.pos-p.state.pilots[0].body.pos),.001f);
    EXPECT_EQ(encode(*d),bytes);
}
TEST(Wire,QuantizedDirectionsAreStableOnDecodeAndReencode) {
    Map map;
    auto p=message(map);
    for (int i=0;i<4096;++i) {
        // This heading rounds to (126,11). Renormalizing that pair before
        // writing it again would change the first component to 127.
        float angle=i==0?.08953539f:float(i)*.001534f;
        Vec v{std::cos(angle),std::sin(angle)};
        p.state.pilots[1].body.facing=v;
        p.state.pilots[0].thrust=v;
        p.state.guards[3].lock=v;
        const auto bytes=encode(p);
        const auto decoded=snapshot(bytes);
        ASSERT_TRUE(decoded);
        auto roundtrip=encode(*decoded);
        ASSERT_TRUE(bytes==roundtrip)<<"direction "<<i<<" first changed byte "
            <<std::mismatch(bytes.begin(),bytes.end(),roundtrip.begin()).first-bytes.begin();
    }
}
TEST(Wire,RejectsEveryTruncationAndTrailingData) {
    Map map;
    auto b=encode(message(map));
    auto h=encode(Request{Type::controls,2,9,3,{{1,0,{}},{2,1,{}}}});
    for (unsigned i=0;i<b.size();++i) EXPECT_FALSE(snapshot(std::span(b).first(i)));
    for (unsigned i=0;i<h.size();++i) EXPECT_FALSE(request(std::span(h).first(i)));
    EXPECT_FALSE(request(b));EXPECT_FALSE(snapshot(h));
    b.push_back(0);h.push_back(0);
    EXPECT_FALSE(snapshot(b));EXPECT_FALSE(request(h));
}
TEST(Wire,RejectsVersionUnknownCommandsAndBadControlFlags) {
    auto b=encode(join());b[2]=8;EXPECT_FALSE(request(b));
    b=encode(Request{Type::controls,7,1,4,{{1,2,{}},{3,3,{}}}});
    EXPECT_FALSE(request(b));
    b=encode(Request{Type::controls,7,1,5,{{9,0,{{1,0},{0,1},true,true,true}}}});
    ASSERT_EQ(b.back(),7);
    auto parsed=request(b);
    ASSERT_TRUE(parsed);
    EXPECT_TRUE(parsed->bundle[0].input.pulse);
    b.back()=8;EXPECT_FALSE(request(b));
    b.back()=0;b[16]=9;EXPECT_FALSE(request(b));
    EXPECT_THROW(encode(Request{Type::controls,7,1,5,std::vector<Command>(9)}),std::length_error);
}
TEST(Raid,PredictionMatchesServerAndRespectsWallsAndDashCooldown) {
    Map map;
    Raid game(map);
    auto player=game.state().pilots[0];
    Input input{{-1,0},{0,-1},false,true,true};
    for (int i=0;i<100;++i) {
        predict(player,map.world,input);
        game.step({Command{1,0,input},Command{}});
        EXPECT_EQ(game.state().pilots[0].body.pos,player.body.pos);
    }
    EXPECT_GE(player.body.pos.x,-12.521f);
    EXPECT_LT(player.body.pos.x,-11);
    EXPECT_EQ(player.dash,dash_delay-99);
    EXPECT_EQ(player.pulse,pulse_delay-99);
}
TEST(Raid,HistoryClampsBothEndsOfTheRewindWindow) {
    History h;
    State s;
    for (unsigned i=0;i<=100;++i) {s.tick=i;s.guards[2].pos.x=float(i);h.save(s);}
    EXPECT_EQ(h.frames.size(),max_age+1);
    EXPECT_EQ(h.rewind(0).poses[2].x,85.f);
    EXPECT_EQ(h.rewind(98).poses[2].x,98.f);
    EXPECT_EQ(h.rewind(120).poses[2].x,100.f);
}
TEST(Raid,RewindCanRecoverAHitAtTheDisplayedPose) {
    Map map;Raid game(map);
    std::deque<State> frames;
    for (int i=0;i<220;++i) {
        frames.push_back(game.state());
        if (frames.size()>max_age+1) frames.pop_front();
        auto pos=game.state().pilots[0].body.pos;
        for (auto& foe:frames.front().guards) {
            if (!foe.id || !foe.alive()) continue;
            auto v=unit(foe.pos-pos);
            for (float side:{-.48f,.48f}) {
                auto aim=foe.pos+Vec{-v.z,v.x}*side-pos;
                Raid now=game,past=game;
                now.step({Command{1,game.state().tick,{{},aim,true}},Command{}});
                past.step({Command{1,frames.front().tick,{{},aim,true}},Command{}});
                if (now.state().pilots[0].hits==0 && past.state().pilots[0].hits==1) {
                    EXPECT_EQ(past.state().rewinds,1u);
                    EXPECT_LE(past.state().oldest,max_age);
                    return;
                }
            }
        }
        game.step({});
    }
    FAIL()<<"no historical hit recovered";
}
TEST(Raid,RepairRequiresNinetyUninterruptedTicksAndLineOfSight) {
    Map map;Pilot p;Agent buddy;
    buddy.hp=100;buddy.pos={1,0};
    for(int i=0;i<repair_time-1;++i) repair(p,buddy,map.world);
    EXPECT_FALSE(p.body.alive());
    buddy.pos={4,0};repair(p,buddy,map.world);
    EXPECT_EQ(p.repair,0);
    p.body.pos={3.7f,2};buddy.pos={5.8f,2};
    repair(p,buddy,map.world);EXPECT_EQ(p.repair,0);
    buddy.pos={3.7f,1};
    for(int i=0;i<repair_time;++i) repair(p,buddy,map.world);
    EXPECT_EQ(p.body.hp,90);EXPECT_EQ(p.repair,0);
}
TEST(Raid,ShieldPreventsDirectBossDamage) {
    Map map;Raid game(map);
    auto& state=game.state();
    auto dir=state.guards[0].pos-state.pilots[0].body.pos;
    game.step({Command{1,0,{{},dir,true}},Command{}});
    EXPECT_TRUE(state.shield());
    EXPECT_EQ(state.pilots[0].shots,1u);
    EXPECT_EQ(state.pilots[0].damage,0u);
    EXPECT_EQ(state.guards[0].hp,state.guards[0].maximum);
}
TEST(Raid,CooperationBreaksShieldAndSpawnsReinforcements) {
    Map map;Raid raid(map);
    const auto& s=raid.state();
    for (unsigned i=1;i<deadline && s.result==Result::running;++i)
        raid.step({Command{i,s.tick,automatic(map,s,0)},Command{i,s.tick,automatic(map,s,1)}});
    EXPECT_EQ(s.result,Result::won);
    EXPECT_TRUE(s.reinforced);EXPECT_FALSE(s.shield());
    EXPECT_GT(s.combos,0u);
    EXPECT_EQ(s.pilots[0].damage+s.pilots[1].damage,3010u);
    auto end=s.tick;
    raid.step({});
    EXPECT_EQ(s.tick,end);
}
TEST(Raid,IdlePlayersLose) {
    Map map;Raid raid(map);
    for (unsigned i=0;i<deadline && raid.state().result==Result::running;++i) raid.step({});
    EXPECT_EQ(raid.state().result,Result::lost);
    EXPECT_FALSE(raid.state().pilots[0].body.alive());
    EXPECT_FALSE(raid.state().pilots[1].body.alive());
}
TEST(Synchronization,InterpolationKeepsDiscreteHealthAndAllowsNoExtrapolation) {
    State a,b;
    a.tick=10;b.tick=16;a.guards[0].pos={1,0};b.guards[0].pos={7,3};
    a.guards[0].hp=120;b.guards[0].hp=50;
    auto frame=interpolate(a,b,13);
    EXPECT_EQ(frame.guards[0].pos,(Vec{4,1.5f}));EXPECT_EQ(frame.guards[0].hp,120);
    EXPECT_EQ(interpolate(a,b,80).tick,16u);EXPECT_EQ(interpolate(a,b,3).tick,10u);
    b.guards[0].hp=0;
    EXPECT_EQ(interpolate(a,b,13).guards[0].pos,a.guards[0].pos);
}
TEST(Synchronization,ReconciliationRestoresThenReplaysOnlyUnacknowledgedMoves) {
    Map map;Client client(map,host,7);
    auto p=message(map);
    client.accept({host,encode(p)});
    Input input{{1,0},{1,0}};
    for (int i=0;i<4;++i) client.step(input);
    EXPECT_EQ(client.pending(),4u);
    p.serial+=interval;p.ack=2;p.state.tick=3;
    auto& me=p.state.pilots[0];
    me.body.pos={-1,5};
    client.accept({host,encode(p)});
    EXPECT_EQ(client.pending(),2u);
    EXPECT_EQ(client.metrics().replays,2u);
    EXPECT_EQ(client.metrics().corrections,1u);
    predict(me,map.world,input);predict(me,map.world,input);
    client.step();
    EXPECT_LT(length(client.display().pilots[0].body.pos-me.body.pos),.001f);
}
TEST(Synchronization,ClientDiscardsOldWrongPeerAndUnsentAcknowledgement) {
    Map map;Client c(map,host,7);
    auto p=message(map);
    c.accept({p1,encode(p)});EXPECT_EQ(c.status(),Status::joining);
    c.accept({host,encode(p)});c.accept({host,encode(p)});
    p.serial=6;p.ack=20;c.accept({host,encode(p)});
    p.ack=0;p.session++;c.accept({host,encode(p)});
    EXPECT_EQ(c.metrics().accepted,1u);EXPECT_EQ(c.metrics().stale,2u);
    for(unsigned i=0;i<timeout+70;++i) c.step();
    EXPECT_EQ(c.pending(),48u);EXPECT_EQ(c.status(),Status::offline);
}

struct Room:testing::Test {
    Map map;
    Server server{map,230};
    Request input[2]{};
    void SetUp() override {
        server.accept({p1,encode(join(7))});server.accept({p2,encode(join(8))});
        auto messages=tick();
        ASSERT_EQ(messages.size(),2u);
        for (auto& m:messages) {
            auto p=snapshot(m.bytes);ASSERT_TRUE(p);
            input[p->slot]={Type::controls,p->nonce,p->session,4,{}};
            server.accept({m.peer,encode(input[p->slot])});
        }
        ASSERT_EQ(server.mask(),3u);
    }
    auto tick(unsigned n=3)->std::vector<Datagram> {
        while(n-->1) server.step();
        return server.step();
    }
};
TEST_F(Room,RejectsThirdPilotAndUnrecognizedLeave) {
    server.accept({{p1.ip,42000},encode(join(19))});
    auto r=input[0];r.type=Type::leave;
    server.accept({p2,encode(r)});++r.session;
    server.accept({p1,encode(r)});
    auto a=server.step();ASSERT_EQ(a.size(),1u);
    auto full=snapshot(a.front().bytes);
    ASSERT_TRUE(full);EXPECT_EQ(full->type,Type::full);
    EXPECT_EQ(server.occupied(),2u);EXPECT_EQ(server.mask(),3u);
}
TEST_F(Room,DuplicateBundlesCannotIncreaseSpeedOrFireTwice) {
    for (unsigned i=1;i<=8;++i) input[0].bundle.push_back({i,0,{{1,0},{1,0},true}});
    auto start=server.state().pilots[0].body.pos;
    for (int i=0;i<32;++i) server.accept({p1,encode(input[0])});
    auto out=tick();
    EXPECT_LT(length(start-server.state().pilots[0].body.pos),.26f);
    EXPECT_EQ(server.state().pilots[0].shots,1u);
    auto snap=snapshot(out.at(0).bytes);
    ASSERT_TRUE(snap);EXPECT_EQ(snap->ack,3u);
    tick(5);
    auto at=server.state().pilots[0].body.pos;
    server.accept({p1,encode(input[0])});
    tick(10);
    EXPECT_EQ(server.state().pilots[0].body.pos,at);
    EXPECT_EQ(server.state().pilots[0].shots,1u);
}
TEST_F(Room,RecoversReorderedInputsAndRejectsFarFuture) {
    input[0].bundle={{1000,0,{{-1,0}}}};
    server.accept({p1,encode(input[0])});
    input[0].bundle={{2,0,{{-1,0}}}};
    server.accept({p1,encode(input[0])});
    auto start=server.state().pilots[0].body.pos;
    server.step();
    EXPECT_EQ(server.state().pilots[0].body.pos,start);
    input[0].bundle={{1,0,{{1,0}}}};
    server.accept({p1,encode(input[0])});
    server.step();
    EXPECT_GT(server.state().pilots[0].body.pos.x,start.x);
    tick(10);EXPECT_EQ(server.skipped(),0u);
    EXPECT_LT(length(server.state().pilots[0].body.pos-start),.001f);
}
TEST_F(Room,PermanentLossSkipsGapAfterTwoTicks) {
    input[0].bundle={{4,0,{{1,0}}}};
    server.accept({p1,encode(input[0])});
    tick(2);EXPECT_EQ(server.skipped(),0u);
    auto a=tick(1);
    auto snap=snapshot(a.at(0).bytes);
    ASSERT_TRUE(snap);EXPECT_EQ(snap->ack,4u);EXPECT_EQ(server.skipped(),3u);
}
TEST_F(Room,RetiresBacklogWithoutSpeedingUpMovement) {
    for (unsigned batch=0;batch<2;++batch) {
        input[0].bundle.clear();
        for (unsigned i=1;i<=8;++i) input[0].bundle.push_back({8*batch+i,0,{{1,0}}});
        server.accept({p1,encode(input[0])});
    }
    auto start=server.state().pilots[0].body.pos;
    server.step();
    EXPECT_EQ(server.skipped(),12u);
    EXPECT_LT(length(start-server.state().pilots[0].body.pos),.086f);
}
TEST_F(Room,TimeoutFreezesWorldUntilReplacementIsReady) {
    tick(100);server.accept({p1,encode(input[0])});tick(145);
    ASSERT_EQ(server.mask(),1u);
    auto frozen=server.state().tick;
    server.accept({p2,encode(join(12))});
    auto out=tick(4);
    ASSERT_EQ(out.size(),2u);
    auto p=snapshot(out[1].bytes);
    ASSERT_TRUE(p);
    server.accept({p2,encode(input[1])});
    EXPECT_EQ(server.mask(),1u);EXPECT_EQ(server.state().tick,frozen);
    auto ready=Request{Type::controls,p->nonce,p->session,7,{}};
    server.accept({p2,encode(ready)});tick();
    EXPECT_EQ(server.state().tick,frozen+3);
}
TEST(Synchronization,TwoRealUdpClientsFinishWithIdenticalServerState) {
    Map map;
    HostSocket host_socket(map,{});
    PlayerSocket left(map,host_socket.endpoint(),0),right(map,host_socket.endpoint(),0);
    auto& a=left.client();auto& b=right.client();
    for (unsigned i=0;i<deadline+300;++i) {
        left.step({},true);right.step({},true);host_socket.step();
        if (a.status()==Status::finished && b.status()==Status::finished) break;
        if (i%8==0) std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    EXPECT_NE(a.slot(),b.slot());
    ASSERT_EQ(a.status(),Status::finished);
    ASSERT_EQ(b.status(),Status::finished);
    EXPECT_GT(a.metrics().interpolated,0u);
    auto& truth=host_socket.server().state();
    EXPECT_EQ(truth.result,Result::won);
    auto wire=[](const State& s){Snapshot p;p.nonce=1;p.session=1;p.state=s;return encode(p);};
    EXPECT_EQ(wire(a.display()),wire(truth));EXPECT_EQ(wire(b.display()),wire(truth));
}
}
} // namespace front::duo
