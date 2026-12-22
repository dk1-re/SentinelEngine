#include "front/battle.hpp"
#include <gtest/gtest.h>
#include <algorithm>
#include <cstring>
#include <fstream>
#include <limits>
#include <random>

namespace {
using namespace front;
const auto folder=fs::path{u8"" RELAY_TEST_MAP}.parent_path()/"front";
constexpr auto invalid=std::numeric_limits<float>::quiet_NaN();
std::string read_asset(const char* file) {
    std::ifstream in(folder/file,std::ios::binary);
    if (!in) throw std::runtime_error("missing campaign fixture");
    return {std::istreambuf_iterator<char>{in},std::istreambuf_iterator<char>{}};
}
const model::Model& kestrel() {
    static const auto loaded=model::load_glb(read_asset("kestrel.glb"));
    return loaded;
}
const Missions& campaign() {
    static const auto loaded=parse_levels(read_asset("sectors.json"));
    return loaded;
}
std::string change(std::string bytes,std::string_view old,std::string_view replacement) {
    const auto p=bytes.find(old);
    if (p==bytes.npos) throw std::runtime_error("fixture changed");
    bytes.replace(p,old.size(),replacement);
    return bytes;
}

TEST(Walker, ImportsSkinMaterialsTopologyAndNamedActions) {
    const auto& m=kestrel();
    ASSERT_EQ(m.bones.size(),15u);
    EXPECT_EQ(m.bones[2].parent,1);
    EXPECT_EQ(m.materials.size(),8u);
    EXPECT_EQ(m.points.size(),3720u);
    EXPECT_EQ(m.indices.size(),6408u);
    EXPECT_EQ(m.clips.size(),5u);
    for (auto name:action_names) EXPECT_GT(m.clips.at(m.clip(name)).length,0);
    EXPECT_THROW((void)m.clip("absent"),std::invalid_argument);
    EXPECT_TRUE(std::ranges::any_of(m.points,[](auto& p){return p.weights[1]>0;}));
}

TEST(Walker, InverseBindRestoresEveryPointAndNormal) {
    const auto& m=kestrel();
    model::Pose rest;
    rest.fill(glm::quat(1,0,0,0));
    const auto palette=m.palette(rest);
    for (auto& v:m.points) {
        auto out=m.skin(v,palette);
        ASSERT_LT(glm::length(v.position-out.position),.0001f);
        ASSERT_LT(glm::length(v.normal-out.normal),.0001f);
    }
}

TEST(Walker, CancellingNormalWeightsStayFinite) {
    model::Point v;
    v.normal={1,0,0};
    v.joints={0,1};
    v.weights={.5f,.5f};
    model::Palette p;
    p.fill(glm::mat4(1));
    p[1]=glm::mat4_cast(glm::quat(0,0,1,0));
    const auto skinned=model::Model::skin(v,p);
    EXPECT_NEAR(glm::length(skinned.normal),1,.0001f);
}

TEST(Walker, QuaternionInterpolationTakesShortestArcAndClampsEnds) {
    const auto q=glm::angleAxis(1.f,glm::vec3(0,1,0));
    model::Track tr{0,{0,2},{{1,0,0,0},-q}};
    EXPECT_FLOAT_EQ(tr.sample(-1).w,1);
    EXPECT_NEAR(tr.sample(1).w,std::cos(.25f),.0001f);
    EXPECT_NEAR(tr.sample(1).y,std::sin(.25f),.0001f);
    EXPECT_NEAR(glm::dot(tr.sample(3),-q),1,.0001f);
    EXPECT_THROW((void)tr.sample(invalid),std::invalid_argument);
}

TEST(Walker, FallenPoseHoldsLastFrameAndIdleLoops) {
    const auto& m=kestrel();
    auto down=m.clip("down");
    auto t=m.clips[down].length;
    EXPECT_GT(m.sample(down,t*2,false)[0].x,.69f);
    EXPECT_NEAR(m.sample(down,t*2)[0].x,0,.0001f);
    auto idle=m.clip("idle");
    EXPECT_NEAR(glm::dot(m.sample(idle,.3f)[1],m.sample(idle,3.3f)[1]),1,.0001f);
    EXPECT_THROW((void)m.sample(down,-1),std::invalid_argument);
    EXPECT_THROW((void)m.sample(down,invalid),std::invalid_argument);
}

TEST(Walker, StateChangeCrossfadesThenFollowsTheTargetClip) {
    const auto& m=kestrel();
    Animation a;
    for (int i=0;i<45;++i) a.set(Action::idle);
    auto before=a.pose(m)[1];
    a.set(Action::down);
    EXPECT_EQ(a.previous,Action::idle);
    EXPECT_EQ(a.past,45u);
    const auto first=a.pose(m)[1];
    EXPECT_GT(first.y,0);
    EXPECT_LT(first.y,before.y);
    for (int i=0;i<4;++i) a.set(Action::down);
    const auto target=m.sample(m.clip("down"),4*step_time,false);
    EXPECT_NEAR(glm::dot(a.pose(m)[0],target[0]),1,.0001f);
    EXPECT_THROW((void)model::blend(target,target,1.1f,1),std::invalid_argument);
}

TEST(Walker, RejectsBrokenFramingAndUnsupportedEncodings) {
    const auto raw=read_asset("kestrel.glb");
    EXPECT_THROW((void)model::load_glb("glTF"),std::invalid_argument);
    EXPECT_THROW((void)model::load_glb(raw.substr(0,raw.size()-1)),std::invalid_argument);
    for (auto [old,edit]:std::initializer_list<std::pair<std::string_view,std::string_view>>{
            {"glTF","GLTF"},{"JSON","XXXX"},{"\"2.0\"","\"1.0\""},{"LINEAR","CUBICS"},
            {"\"count\":624","\"count\":924"},{"\"joints\":[0,1","\"joints\":[0,0"},
            {"\"children\":[1,3","\"children\":[1,1"},{"\"componentType\":5126","\"componentType\":5123"}}) {
        ASSERT_EQ(old.size(),edit.size());
        EXPECT_THROW((void)model::load_glb(change(raw,old,edit)),std::invalid_argument)<<old;
    }
}

TEST(Walker, RejectsNonfinitePositionBadJointWeightsAndOutOfRangeIndex) {
    const auto raw=read_asset("kestrel.glb");
    std::uint32_t size{};
    std::memcpy(&size,raw.data()+12,sizeof(size));
    // First primitive in the bundled asset uses five tightly packed arrays.
    auto corrupt=[&](std::size_t offset,auto value) {
        auto bytes=raw;
        const auto first=28u+size+offset;
        ASSERT_LE(first+sizeof(value),bytes.size());
        std::memcpy(bytes.data()+first,&value,sizeof(value));
        EXPECT_THROW((void)model::load_glb(bytes),std::invalid_argument)<<offset;
    };
    corrupt(0,invalid);
    corrupt(14976,std::uint16_t{64});
    corrupt(19968,-.25f);
    corrupt(29952,std::uint16_t{624});
}

TEST(Sectors, ReadsThreeDifferentObjectivesWithWaves) {
    const auto& levels=campaign();
    EXPECT_EQ(levels[0].waves.size(),2u);
    EXPECT_EQ(levels[1].duration,1800u);
    EXPECT_EQ(levels[1].task,Objective::defend);
    EXPECT_EQ(levels[2].waves.at(0).at(0).role,Role::warden);
}

TEST(Sectors, RejectsUnknownRolesImpossibleSpawnsAndBrokenObjectives) {
    const auto raw=read_asset("sectors.json");
    for (auto [old,edit]:std::initializer_list<std::pair<std::string_view,std::string_view>>{
            {"\"version\": 1","\"version\": 2"},{"hunter","sentinel"},{"[-1,5.1]","[-7,2.1]"},
            {"[0,2.4]","[0,0]"},{"\"seconds\":30","\"seconds\":0"},{"warden","gunner"},
            {"\"gunner\",0,-6.4","\"gunner\",-10,-5"}}) {
        EXPECT_THROW((void)parse_levels(change(raw,old,edit)),std::invalid_argument)<<old;
    }
}

Level duel(Vec foe={5,0}) {
    Level l;
    l.waves={{{Role::hunter,foe}}};
    return l;
}

TEST(Combat, RejectsNonfiniteControlsBeforeSimulation) {
    Battle b(duel());
    const auto hash=b.checksum();
    EXPECT_THROW(b.step({{invalid,0}}),std::invalid_argument);
    EXPECT_THROW(b.step({{},{0,invalid}}),std::invalid_argument);
    EXPECT_EQ(b.checksum(),hash);
    EXPECT_EQ(b.tick(),0u);
}

TEST(Combat, DashIsDirectionalAndCooldownPreventsRetrigger) {
    Battle b(duel());
    for (int i=0;i<12;++i) b.step({{0,1},{1,0},false,true});
    EXPECT_EQ(b.hero().anim.current,Action::dash);
    EXPECT_NEAR(b.hero().pos.z,3.1f,.001f);
    EXPECT_EQ(b.dash(),dash_delay-11);
    b.step({{},{},false,true});
    EXPECT_EQ(b.stats().dodges,1);
    EXPECT_EQ(b.hero().dash,0);
}

TEST(Combat, CoverStopsShotsAndPulseWhileHunterReplans) {
    auto l=duel({4,0});
    l.cover.push_back(Box::around({2,0},{.5f,2}));
    Battle b(l);
    b.step({{},{1,0},true,false,true});
    for (int i=0;i<13;++i) b.step({});
    EXPECT_TRUE(b.shots().empty());
    EXPECT_EQ(b.stats().blocked,1);
    EXPECT_GT(b.stats().plans,0);
    EXPECT_EQ(b.agents()[0].hp,65);
    EXPECT_EQ(b.agents()[0].stun,0);
}

TEST(Combat, DisabledGuardCannotFinishAQueuedAttack) {
    Battle b(duel());
    for (int i=0;i<40 && !b.agents()[0].windup;++i) b.step({});
    ASSERT_EQ(b.agents()[0].windup,23);
    for (int i=0;i<32;++i) b.step({{},{},false,false,true});
    EXPECT_EQ(b.agents()[0].intent,Intent::stunned);
    EXPECT_EQ(b.agents()[0].hp,33);
    EXPECT_EQ(b.stats().volleys,0);
    EXPECT_EQ(b.stats().pulses,1);
    EXPECT_EQ(b.pulse(),pulse_delay-31);
}

TEST(Combat, TelegraphKeepsLockedAimWhenPlayerMoves) {
    Battle b(duel());
    for (int i=0;i<32;++i) b.step({});
    ASSERT_EQ(b.agents()[0].intent,Intent::aim);
    auto aim=b.agents()[0].lock;
    for (int i=0;i<23;++i) b.step({{0,1}});
    ASSERT_EQ(b.shots().size(),1u);
    EXPECT_GT(b.hero().pos.z,1.9f);
    EXPECT_NEAR(dot(unit(b.shots()[0].velocity),aim),1,.0001f);
}

TEST(Combat, ShieldEndsWhenLastEscortDies) {
    auto l=duel({0,3});
    l.task=Objective::overload;
    l.waves[0].push_back({Role::warden,{3,0}});
    Battle b(l);
    ASSERT_TRUE(b.shield());
    b.step({{},{1,0},true,false,true});
    for (int i=0;i<9;++i) b.step({});
    EXPECT_EQ(b.agents()[1].hp,560);
    EXPECT_EQ(b.stats().blocked,1);
    for (int i=0;i<22;++i) b.step({{},{0,1},true});
    EXPECT_FALSE(b.shield());
    EXPECT_EQ(b.stats().kills,1);
    for (int i=0;i<26;++i) b.step({{},b.agents()[1].pos,true});
    EXPECT_LT(b.agents()[1].hp,560);
}

TEST(Combat, CoreBlocksPilotAndFailsIfLeftUndefended) {
    auto l=duel({-5,0});
    l.task=Objective::defend;
    l.duration=4000;
    l.start={0,2.4f};
    Battle b(l);
    for (int i=0;i<40;++i) b.step({{0,-1}});
    EXPECT_NEAR(length(b.hero().pos),1.2f,.001f);
    for (int i=0;i<3000 && b.result()==Result::running;++i) b.step({});
    EXPECT_EQ(b.result(),Result::lost);
    EXPECT_EQ(b.core(),0);
    EXPECT_TRUE(b.hero().alive());
    EXPECT_EQ(b.hero().hp+b.stats().received,150);
}

TEST(Combat, DefeatFreezesTheScene) {
    Battle b(duel());
    for (int i=0;i<2500 && b.result()==Result::running;++i) b.step({});
    ASSERT_EQ(b.result(),Result::lost);
    EXPECT_EQ(b.hero().anim.current,Action::down);
    const auto hash=b.checksum();
    b.step({{1,0},{0,1},true,true,true});
    EXPECT_EQ(b.checksum(),hash);
}

TEST(Combat, ParticlePoolIsBoundedBouncesAndRecycles) {
    Battle b(campaign()[0]);
    bool bounced=false;
    for (int i=0;i<700 && b.result()==Result::running;++i) {
        b.step(b.automatic());
        ASSERT_LE(b.sparks().size(),Battle::capacity);
        for (const auto& p:b.sparks()) {
            ASSERT_TRUE(p.life>0 && p.life<=p.total);
            ASSERT_GE(p.pos.y,.04f);
            if (p.pos.y==.04f && p.velocity.y>0) bounced=true;
        }
    }
    EXPECT_TRUE(bounced);
    EXPECT_GT(b.stats().emitted,int(Battle::capacity));
}

TEST(Combat, InputReplayReproducesEveryStepOfTheCampaign) {
    for (const auto& l:campaign()) {
        SCOPED_TRACE(l.title);
        Battle original(l),copy(l);
        for (int i=0;i<7200 && original.result()==Result::running;++i) {
            const auto input=original.automatic();
            original.step(input);
            copy.step(input);
            ASSERT_EQ(original.checksum(),copy.checksum())<<i;
            ASSERT_TRUE(arena.contains(Box::around(original.hero().pos,{.46f,.46f})));
        }
        ASSERT_EQ(original.result(),Result::won);
        EXPECT_EQ(original.stats().waves,int(l.waves.size()));
        EXPECT_GT(original.stats().plans,0);
        EXPECT_GT(original.stats().flanks,0);
        EXPECT_GT(original.stats().volleys,0);
        EXPECT_GT(original.stats().dodges,0);
        if (l.task==Objective::defend) {
            EXPECT_EQ(original.tick(),l.duration);
            EXPECT_GT(original.core(),0);
        } else {
            EXPECT_EQ(original.alive(),0);
        }
    }
}

struct Slot {
    fs::path dir=fs::current_path()/("ember-"+std::to_string(std::random_device{}()));
    fs::path path=dir/fs::path(u8"战役 进度.json");
    Slot() {
        if (!fs::create_directory(dir)) throw std::runtime_error("cannot create save fixture");
    }
    ~Slot() {
        std::error_code ec;
        fs::remove(path,ec);
        fs::remove(dir,ec);
    }
};

TEST(Progress, UnlocksInOrderAndKeepsBestScore) {
    Record r;
    EXPECT_EQ(r.unlocked(),1u);
    EXPECT_THROW(r.complete(1,500),std::invalid_argument);
    EXPECT_THROW(r.complete(0,0),std::invalid_argument);
    r.complete(0,500);
    r.complete(0,220);
    EXPECT_EQ(r.best[0],500);
    EXPECT_EQ(r.unlocked(),2u);
    r.complete(1,410);
    r.complete(2,420);
    EXPECT_EQ(r.unlocked(),3u);
    EXPECT_THROW(r.complete(3,1),std::invalid_argument);
}

TEST(Progress, ReplacesExistingSlotAndProtectsItAgainstInvalidWrites) {
    Slot f;
    Record r;
    EXPECT_EQ(read_save(f.path),r);
    r.complete(0,460);
    save(f.path,r);
    EXPECT_EQ(read_save(f.path),r);
    r.complete(1,905);
    save(f.path,r);
    Record gap;
    gap.best[2]=300;
    EXPECT_THROW(save(f.path,gap),std::invalid_argument);
    EXPECT_EQ(read_save(f.path),r);
    EXPECT_EQ(std::distance(fs::directory_iterator(f.dir),fs::directory_iterator{}),1);
}

TEST(Progress, CorruptOversizedOrSkippedLevelIsRejected) {
    Slot f;
    for (auto text:{R"({"format":"sentinel.front","version":1,"best":[0,10,0]})",
                    R"({"format":"sentinel.front","version":1,"best":[-1,0,0]})",
                    R"({"format":"sentinel.front","version":2,"best":[1,0,0]})","{"}) {
        std::ofstream(f.path)<<text;
        EXPECT_THROW((void)read_save(f.path),std::exception);
    }
    std::ofstream(f.path)<<std::string(4097,'x');
    EXPECT_THROW((void)read_save(f.path),std::invalid_argument);
}
} // namespace
