#include "editor/document.hpp"

#include <fstream>
#include <random>
#include <gtest/gtest.h>

namespace {
using namespace studio;
Document example() {
    std::ifstream file(fs::path{u8"" RELAY_TEST_MAP});
    if (!file) throw std::runtime_error("test sector missing");
    return Document{parse_map(std::string(std::istreambuf_iterator<char>(file),{}))};
}
const Drone& first(const Session& session) {
    const Drone* result{};
    session.game().entities().each<Drone>([&](sentinel::Entity,const Drone& d){
        if (d.id==1) result=&d;
    });
    if (!result) throw std::runtime_error("no guard");
    return *result;
}
struct Scratch {
    fs::path dir=fs::current_path()/("studio-test-"+std::to_string(std::random_device{}()));
    fs::path file=dir/fs::path(u8"中继站 测试.json");
    Scratch() {
        if (!fs::create_directory(dir)) throw std::runtime_error("cannot create scratch folder");
    }
    ~Scratch() {
        std::error_code ec;
        fs::remove(file,ec);
        fs::remove(dir,ec);
    }
};

TEST(SceneFile, RoundTripPreservesAllAuthoredComponentsAndCoordinates) {
    auto doc=example();
    auto& f=doc.map.flights[2];
    f.tuning={ai::Senses{8.2f,0.92f,0.6f,23,450,45},1.4f};
    doc.map.blocks[1].turns=2;
    doc.graph.get(2).at={-34.25f,54.5f};
    doc.graph.get(2).operation=int(Check::evidence);
    doc.graph.get(2).threshold=17;
    const auto bytes=encode(doc);
    auto copy=decode(bytes);
    EXPECT_EQ(encode(copy),bytes);
    EXPECT_FLOAT_EQ(copy.map.flights[2].tuning.sensor.range,8.2f);
    EXPECT_EQ(copy.graph.get(2).threshold,17);
    EXPECT_EQ(copy.map.blocks[1].turns,2u);
    EXPECT_EQ(copy.graph.get(2).at,doc.graph.get(2).at);
    EXPECT_EQ(copy.graph.rules().size(),5u);
    EXPECT_EQ(bytes.find("waypoint"),std::string::npos);
}

TEST(SceneFile, CorruptUnknownVersionAndDeepInputsAreRejected) {
    auto bytes=encode(example());
    EXPECT_THROW((void)decode("not json"),std::exception);
    auto replace=[&](std::string_view from,std::string_view to) {
        auto s=bytes;
        const auto p=s.find(from);
        ASSERT_NE(p,std::string::npos);
        s.replace(p,from.size(),to);
        EXPECT_THROW((void)decode(s),std::exception);
    };
    replace("\"version\": 1","\"version\": 2");
    replace("\"id\": 1,","\"id\": 1.5,");
    replace("\"confirmed\"","\"unknown\"");
    replace("\"speed\": 1.0","\"speed\": -1.0");
    replace("\"confirm\": 32","\"confirm\": 0");
    replace("\"range\": 5.","\"range\": 50.");
    EXPECT_THROW((void)decode(std::string(128,'[')+std::string(128,']')),std::invalid_argument);
    EXPECT_THROW((void)decode(std::string(2*1024*1024+1,' ')),std::invalid_argument);
}

TEST(SceneFile, UnicodePathAtomicReplaceAndRestart) {
    Scratch tmp;
    Session s(example());
    s.save(tmp.file);
    const auto before=encode(s.document());
    s.change("turn",[](Document& d){rotate_block(d.map.blocks.at(1),2);});
    s.save(tmp.file);
    EXPECT_FALSE(s.dirty());
    Session other(example());
    other.open(tmp.file);
    EXPECT_EQ(encode(s.document()),encode(other.document()));
    EXPECT_NE(before,encode(other.document()));
    EXPECT_EQ(other.path(),tmp.file);
    EXPECT_FALSE(other.can_undo());
    auto broken=example();
    broken.map.spawn={90,2};
    EXPECT_THROW(write_document(tmp.file,broken),std::invalid_argument);
    EXPECT_EQ(encode(read_document(tmp.file)),encode(other.document()));
}

TEST(SceneFile, FailedOpenAndFailedSaveLeaveStateAndHistoryIntact) {
    Scratch tmp;
    Session s(example());
    s.change("edit",[](Document& d){d.map.flights[0].tuning.speed=1.4f;});
    const auto bytes=encode(s.document());
    std::ofstream(tmp.file)<<"{";
    EXPECT_THROW(s.open(tmp.file),std::exception);
    EXPECT_THROW(s.save(tmp.dir/"missing"/"scene.json"),std::exception);
    EXPECT_EQ(encode(s.document()),bytes);
    EXPECT_TRUE(s.path().empty());
    EXPECT_TRUE(s.can_undo());
    EXPECT_TRUE(s.dirty());
}

TEST(Commands, WholeDragUndoesAsOneCommandAndMovesBothEndpoints) {
    Session s(example());
    const auto start=encode(s.document());
    for (float x:{-8.875f,-8.75f,-8.5f})
        s.change("move",[&](Document& d){move_to(d.map,{Object::guard,0},{x,-0.5f});},100);
    EXPECT_EQ(s.document().map.flights[0].to,(Vec{-2.5f,-0.5f}));
    const auto moved=encode(s.document());
    s.undo();
    EXPECT_EQ(encode(s.document()),start);
    EXPECT_FALSE(s.can_undo());
    EXPECT_TRUE(s.can_redo());
    EXPECT_FALSE(s.dirty());
    s.redo();
    EXPECT_EQ(encode(s.document()),moved);
    EXPECT_TRUE(s.dirty());
}

TEST(Commands, SavedRevisionSeparatesDragBurstsAndDivergenceClearsRedo) {
    Scratch tmp;
    Session s(example());
    const auto edit=[](Document& d){d.graph.get(1).at.x+=2;};
    s.change("first",edit,7);
    s.save(tmp.file);
    s.change("second",edit,7);
    EXPECT_TRUE(s.dirty());
    s.undo();
    EXPECT_FALSE(s.dirty());
    EXPECT_TRUE(s.can_redo());
    s.change("new",edit,8);
    EXPECT_FALSE(s.can_redo());
    s.undo();
    s.undo();
    EXPECT_TRUE(s.dirty());
}

TEST(Commands, InvalidEditsAreRejectedBeforePublication) {
    Session s(example());
    const auto bytes=encode(s.document());
    const auto revision=s.revision();
    EXPECT_THROW(s.change("block",[](Document& d){move_to(d.map,{Object::player,0},d.map.relays[0]);}),std::invalid_argument);
    EXPECT_THROW(s.change("bad",[](Document& d){d.graph.get(2).next=1;}),std::invalid_argument);
    EXPECT_THROW(s.change("bad",[](Document& d){d.map.flights.front().period=-1;}),std::invalid_argument);
    EXPECT_EQ(s.revision(),revision);
    EXPECT_FALSE(s.can_undo());
    EXPECT_EQ(encode(s.document()),bytes);
}

TEST(Commands, CreateAndDeleteWithUndoRestoresIdsAndMap) {
    Session s(example());
    Selection added{};
    s.change("insert",[&](Document& d){added=insert_guard(d.map,{-12.5f,2.0f});});
    ASSERT_EQ(added.index,4u);
    EXPECT_EQ(s.game().map().flights.size(),5u);
    s.change("delete",[&](Document& d){erase_object(d.map,added);});
    EXPECT_EQ(s.game().map().flights.size(),4u);
    s.undo();
    EXPECT_EQ(s.game().map().flights.size(),5u);
    s.undo();
    EXPECT_EQ(s.game().map().flights.size(),4u);
    EXPECT_THROW(s.change("delete player",[](Document& d){erase_object(d.map,{Object::player,0});}),std::invalid_argument);
}

TEST(Commands, TransformUpdatesPhysicsAndNavigationTogether) {
    Session s(example());
    Selection sel;
    s.change("add",[&](Document& d){sel=insert_block(d.map,{-12.4f,2.0f},Kind::crate);});
    const auto p=position(s.document().map,sel);
    s.change("scale",[&](Document& d){resize_block(d.map.blocks.at(sel.index),{2.2f,0.7f});});
    EXPECT_FALSE(s.game().space().overlaps(p+Vec{1,0},0.1f).empty());
    s.change("rotate",[&](Document& d){rotate_block(d.map.blocks.at(sel.index),1);});
    EXPECT_TRUE(s.game().space().overlaps(p+Vec{1,0},0.1f).empty());
    EXPECT_FALSE(s.game().grid().clear(p+Vec{0,1},p+Vec{0,1}));
    EXPECT_EQ(s.document().map.blocks.at(sel.index).turns,1u);
    s.undo();
    EXPECT_TRUE(s.game().grid().clear(p+Vec{0,1},p+Vec{0,1}));
}

TEST(Graph, RejectsCyclesDuplicateIdsAndInvalidPorts) {
    auto g=Graph::defaults();
    EXPECT_THROW(g.connect(2,1),std::invalid_argument);
    EXPECT_THROW(g.connect(3,2),std::invalid_argument);
    EXPECT_THROW(g.connect(1,3),std::invalid_argument);
    EXPECT_THROW(g.connect(2,500),std::invalid_argument);
    EXPECT_THROW(g.erase(1),std::invalid_argument);
    g.nodes.push_back(g.get(2));
    EXPECT_THROW(g.validate(),std::invalid_argument);
}

TEST(Graph, LooseNodesCanBeSavedButIncompleteLiveBranchesCannotPlay) {
    auto doc=example();
    const auto action=doc.graph.add(Type::action,{50,50});
    doc.graph.connect(2,action);
    doc.graph.connect(4,action);
    EXPECT_EQ(doc.graph.get(2).next,0);
    Session s(decode(encode(doc)));
    EXPECT_THROW(s.play(),std::invalid_argument);
    EXPECT_EQ(s.mode(),Mode::editing);
    s.change("fix",[](Document& d){d.graph.connect(2,3);});
    s.play();
    EXPECT_EQ(s.mode(),Mode::running);
}

TEST(Graph, ReorderingPriorityAndRewiringChangesActualGuardBehavior) {
    auto doc=example();
    const int c=doc.graph.add(Type::condition,{90,12});
    const int a=doc.graph.add(Type::action,{90,150});
    doc.graph.get(c).operation=int(Check::report);
    doc.graph.connect(1,c);
    doc.graph.connect(c,a);
    EXPECT_THROW((void)doc.graph.rules(),std::invalid_argument);
    for (int i=0;i<5;++i) doc.graph.prioritize(c,-1);
    doc.graph.arrange();
    EXPECT_EQ(doc.graph.branch(c),0);
    EXPECT_EQ(doc.graph.branch(a),0);
    Session custom(decode(encode(doc)));
    custom.play(true);
    custom.step();
    EXPECT_EQ(first(custom).intent.action,Action::scan);
    const auto& program=custom.game().behavior().program();
    EXPECT_EQ(first(custom).execution.status(program[0].children[0]),ai::Status::running);
    custom.stop();
    custom.change("detach",[&](Document& d){d.graph.detach(c);});
    custom.play(true);
    custom.step();
    EXPECT_EQ(first(custom).intent.action,Action::investigate);
}

TEST(Graph, EvidenceThresholdIsEvaluatedFromTheEditedRule) {
    auto doc=example();
    doc.map.flights={{{-14,0},{-14,0},0,60}};
    auto& node=doc.graph.get(2);
    node.operation=int(Check::evidence);
    node.threshold=3;
    doc.graph.get(3).operation=int(Task::scan);
    Session s(doc);
    s.step();
    EXPECT_EQ(first(s).intent.action,Action::patrol);
    s.step();
    s.step();
    EXPECT_EQ(first(s).intent.action,Action::scan);
    EXPECT_FALSE(first(s).memory.sight);
}
TEST(Graph, DeletedActionLeavesNoDanglingEdgeAndCanBeRestored) {
    Session s(example());
    s.change("remove",[](Document& d){d.graph.erase(3);});
    EXPECT_EQ(s.document().graph.get(2).next,0);
    EXPECT_THROW(s.play(),std::invalid_argument);
    s.undo();
    EXPECT_EQ(s.document().graph.get(2).next,3);
    EXPECT_NO_THROW(s.play());
}

TEST(Studio, EditingGraphKeepsBakedNavigationAndPreviewUntilGeometryChanges) {
    Session s(example());
    const auto initial=s.revision();
    s.change("graph",[](Document& doc){doc.graph.get(1).at={148,45};});
    EXPECT_EQ(s.revision(),initial);
    s.undo();
    EXPECT_EQ(s.revision(),initial);
    s.change("move",[](Document& doc){doc.map.spawn={-13,0};});
    EXPECT_GT(s.revision(),initial);
    EXPECT_EQ(s.game().pilot().at,(Vec{-13,0}));
}

TEST(Studio, WatchtowerFileProvidesAPlayableFiveGuardVariant) {
    const auto file=fs::path{u8"" RELAY_TEST_MAP}.parent_path()/"watchtower.json";
    Session s(read_document(file));
    ASSERT_EQ(s.document().map.flights.size(),5u);
    EXPECT_EQ(s.document().graph.rules().size(),6u);
    s.play(true);
    bool threshold=false;
    for (int i=0;i<801;++i) {
        s.step();
        const auto& d=first(s);
        if (d.memory.evidence>=10 && d.memory.evidence<36 && d.intent.action==Action::scan)
            threshold=true;
    }
    EXPECT_TRUE(threshold);
    EXPECT_EQ(s.game().telemetry().failed,0u);
}

TEST(Studio, PauseSingleStepResumeAndStopAreIsolated) {
    using namespace std::chrono_literals;
    Session s(example());
    const auto baseline=encode(s.document());
    s.play();
    s.advance(100ms,{{1,0}});
    EXPECT_EQ(s.game().stats().ticks,6u);
    s.pause();
    s.advance(100ms,{{1,0}});
    EXPECT_EQ(s.game().stats().ticks,6u);
    s.step();
    EXPECT_EQ(s.game().stats().ticks,7u);
    EXPECT_EQ(s.mode(),Mode::paused);
    EXPECT_THROW(s.change("delete",[](Document& d){d.map.flights.clear();}),std::logic_error);
    s.pause();
    s.advance(50ms,{});
    EXPECT_EQ(s.game().stats().ticks,10u);
    s.stop();
    EXPECT_EQ(s.game().stats().ticks,0u);
    EXPECT_EQ(s.game().pilot().at,s.document().map.spawn);
    EXPECT_EQ(encode(s.document()),baseline);
    EXPECT_FALSE(s.dirty());
}

TEST(Studio, EditingSensorAndSpeedAffectsEcsWithoutLeakingAcrossPlaySessions) {
    auto doc=example();
    doc.map.flights={{{-14,0},{-10,0},0,60}};
    Session s(doc);
    s.play();
    auto t=first(s).flight.tuning;
    t.sensor.range=1;
    t.speed=2;
    s.tune(1,t);
    s.step();
    EXPECT_FALSE(first(s).sees);
    const float x=first(s).at.x;
    s.stop();
    s.step();
    EXPECT_TRUE(first(s).sees);
    EXPECT_LT(first(s).at.x,x);
    EXPECT_FLOAT_EQ(first(s).flight.tuning.speed,1.0f);
    t.speed=0;
    EXPECT_THROW(s.tune(1,t),std::invalid_argument);
    EXPECT_FLOAT_EQ(first(s).flight.tuning.speed,1.0f);
}

TEST(Studio, DefaultEditedTreeReplaysLikeOriginalAndTimingsAreMeasured) {
    auto doc=example();
    Game original(doc.map);
    original.start_drill();
    Session s(decode(encode(doc)));
    s.play(true);
    for (int i=0;i<801;++i) {
        original.step({});
        s.step();
        ASSERT_EQ(original.pilot().at,s.game().pilot().at);
        ASSERT_EQ(original.telemetry().expansions,s.game().telemetry().expansions);
    }
    EXPECT_EQ(s.game().telemetry().plans,54u);
    EXPECT_GT(s.game().timings().size(),6u);
    for (const auto& timing:s.game().timings()) {
        EXPECT_EQ(timing.calls,801u);
        EXPECT_GT(timing.total.count(),0);
    }
}
} // namespace
