#include "editor/document.hpp"
#include <fstream>
#include <random>
#include <gtest/gtest.h>

namespace {
using namespace studio;
using sentinel::script::Program;
using sentinel::script::Batch;
using sentinel::Profile;
using namespace std::chrono_literals;
const auto assets=fs::path{u8"" RELAY_TEST_MAP}.parent_path();
Document scene() { return read_document(assets/"pulse.json"); }
struct Files {
    fs::path dir=fs::current_path()/("script-"+std::to_string(std::random_device{}()));
    fs::path file=dir/fs::path(u8"联动 测试.lua");
    fs::path doc=dir/fs::path(u8"场景 文件.json");
    Files() {
        if (!fs::create_directory(dir)) throw std::runtime_error("cannot create scratch");
    }
    ~Files() {
        std::error_code ec;
        fs::remove(file,ec);
        fs::remove(doc,ec);
        fs::remove(dir,ec);
    }
};

TEST(LuaVM, RealBytecodeExecutesAgainstReusableReadOnlyContext) {
    Program p("local n = tick * 2 if n >= 6 then emit('count', n, 1.25) end");
    Batch out;
    std::string error;
    sentinel::script::Input values[]={{"tick",3}};
    ASSERT_TRUE(p.run(values,out,error))<<error;
    ASSERT_EQ(out.size,1u);
    EXPECT_EQ(out.items[0].key(),"count");
    EXPECT_EQ(out.items[0].arity,2);
    EXPECT_EQ(out.items[0].args[0],6);
    EXPECT_EQ(out.items[0].args[1],1.25);
    values[0].value=1;
    ASSERT_TRUE(p.run(values,out,error));
    EXPECT_EQ(out.size,0u);
}

TEST(LuaVM, RejectsBadSourceAndCompiledChunks) {
    EXPECT_THROW((void)Program{""},std::invalid_argument);
    EXPECT_THROW((void)Program{"if end"},std::invalid_argument);
    EXPECT_THROW((void)Program{"\x1bLua"},std::invalid_argument);
    EXPECT_THROW((void)Program{std::string(8193,' ')},std::invalid_argument);
    EXPECT_THROW((void)Program{std::string("a\0b",3)},std::invalid_argument);
}

TEST(LuaVM, NoHostLibrariesGlobalWritesOrStaleEnvironment) {
    Batch batch;
    std::string error;
    for (auto s:{"return os","return io","return package","return debug","return load",
                 "return require","return _G","tick = 9","new_global = 3"}) {
        Program p(s);
        EXPECT_FALSE(p.run({},batch,error))<<s;
        EXPECT_FALSE(error.empty());
    }
    Program p("emit('test',1) _ENV = {}");
    for (int i=0;i<3;++i) {
        ASSERT_TRUE(p.run({},batch,error))<<error;
        EXPECT_EQ(batch.size,1u);
    }
}

TEST(LuaVM, InstructionLimitInterruptsAndRestoresStack) {
    Program p("emit('start', 1) if tick == 2 then while true do end end");
    Batch batch;
    std::string error;
    sentinel::script::Input state[]={{"tick",2}};
    ASSERT_FALSE(p.run(state,batch,error));
    EXPECT_NE(error.find("instruction limit"),error.npos);
    EXPECT_EQ(batch.size,0u);
    state[0].value=3;
    ASSERT_TRUE(p.run(state,batch,error));
    EXPECT_TRUE(error.empty());
    EXPECT_EQ(batch.size,1u);
}

TEST(LuaVM, AllocationCapRejectsGrowingStringsAndLeavesHostUsable) {
    Program p("local s = '1234' for i=1,20 do s=s..s end");
    Batch batch;
    std::string error;
    EXPECT_FALSE(p.run({},batch,error));
    EXPECT_GT(p.memory().denied,0u);
    EXPECT_LE(p.memory().peak,Program::heap_limit);
    Program other("emit('alive',1)");
    EXPECT_TRUE(other.run({},batch,error));
}

TEST(LuaVM, BatchRejectsMalformedExcessiveAndNonFiniteOutputsAtomically) {
    for (auto s:{"emit('x')","emit('x',1,2,3)","emit('x',0/0)","emit('x',1/0)","emit('',1)",
                 "emit('x', '1')","emit(1,2)","emit('x\\0y',1)","for i=1,9 do emit('x',i) end"}) {
        Program p(std::string("emit('ok',1) ")+s);
        Batch out;
        std::string error;
        EXPECT_FALSE(p.run({},out,error))<<s;
        EXPECT_EQ(out.size,0u);
    }
}

TEST(LuaVM, RepeatedMissionUsesNoGrowingHeapAfterWarmup) {
    Director d;
    ASSERT_TRUE(d.install(read_script(assets/"mission.lua"),{}));
    for (unsigned i=1;i<=256;++i) d.update({i});
    const auto initial=d.memory();
    for (unsigned i=257;i<=10256;++i) d.update({i});
    EXPECT_EQ(d.faults(),0u);
    EXPECT_EQ(initial.live,d.memory().live);
    EXPECT_EQ(initial.allocations,d.memory().allocations);
}

TEST(LuaDirector, ValidatesEveryCommandBeforeApplyingAny) {
    Director d;
    for (auto s:{"emit('award',1001)","emit('order',6)","emit('pulse',1.5,6)",
                 "emit('pulse',4,6)","emit('pulse',1,0)","emit('pace',0.2,1)","emit('order',-1)",
                 "emit('award',1) emit('award',1)","emit('pulse',1,2) emit('bad',1)"}) {
        EXPECT_FALSE(d.install({s},{}))<<s;
        EXPECT_EQ(d.version(),0u);
        EXPECT_EQ(d.ledger().points,0u);
        EXPECT_EQ(d.ledger().waves,0u);
    }
    EXPECT_FALSE(d.install({"return",14},{}));
    EXPECT_FALSE(d.install({"return",601},{}));
    ASSERT_TRUE(d.install({"emit('pace',0.25,2) emit('order',5) emit('pulse',3,24) emit('award',1000)",15},{}));
    auto e=d.update({});
    EXPECT_FLOAT_EQ(e.player,0.25f);
    EXPECT_EQ(e.order,5);
    EXPECT_EQ(d.ledger().last,3);
    EXPECT_EQ(d.ledger().points,1000u);
}

TEST(LuaDirector, PreviewDoesNotCommitAndFailedReloadKeepsRevisionAndLedger) {
    Director d;
    ASSERT_TRUE(d.install({"emit('award',10) emit('pulse', 1, 5)"},{}));
    EXPECT_EQ(d.ledger().points,0u);
    d.update({});
    EXPECT_FALSE(d.install({"if tick == 2 then emit('order',22) end"},{2}));
    EXPECT_EQ(d.version(),1u);
    EXPECT_EQ(d.ledger().points,10u);
    d.update({2});
    EXPECT_EQ(d.ledger().points,20u);
    EXPECT_EQ(d.rejected(),1u);
    ASSERT_TRUE(d.install({"emit('award',waves) emit('pulse',last+1,3)"},{3}));
    EXPECT_GT(d.retained_bytes(),0u);
    EXPECT_TRUE(d.error().empty());
    d.update({3});
    EXPECT_EQ(d.ledger().points,22u);
    EXPECT_EQ(d.ledger().last,2);
}

TEST(LuaDirector, LateErrorFallsBackInSameTickWithoutPartialSideEffects) {
    Director d;
    ASSERT_TRUE(d.install({"emit('award', 2)"},{}));
    d.update({});
    ASSERT_TRUE(d.install({"if tick==3 then emit('award', 999) emit('unknown',1) end"},{2}));
    d.update({2});
    auto e=d.update({3});
    EXPECT_EQ(e.award,2);
    EXPECT_EQ(d.ledger().points,4u);
    EXPECT_EQ(d.version(),1u);
    EXPECT_EQ(d.faults(),1u);
    EXPECT_EQ(d.retained_bytes(),0u);
    EXPECT_NE(d.error().find("tick 3"),d.error().npos);
}

TEST(LuaDirector, NoFallbackDisablesFaultingCodeAndRestoresDefaults) {
    Director d;
    ASSERT_TRUE(d.install({"emit('pace', 2, 2) if tick == 4 then while true do end end"},{}));
    EXPECT_EQ(d.update({3}).player,2);
    EXPECT_EQ(d.update({4}).player,1);
    EXPECT_EQ(d.update({5}).guards,1);
    EXPECT_EQ(d.version(),0u);
    EXPECT_EQ(d.faults(),1u);
    EXPECT_FALSE(d.script());
    EXPECT_TRUE(d.install({"return"},{6}));
}

TEST(LuaDirector, PeriodicPulsesArePublishedBeforePerception) {
    auto doc=scene();
    Game g(doc.map);
    ASSERT_TRUE(g.reload({"if tick == 1 then emit('pulse',2,24) end emit('pace',2,1)"}));
    g.step({{1,0}});
    EXPECT_NEAR(g.pilot().at.x-doc.map.spawn.x,0.16f,0.0001f);
    ASSERT_TRUE(g.pulse());
    EXPECT_EQ(g.pulse()->at,doc.map.relays[1]);
    EXPECT_GT(g.telemetry().investigations,0u);
    EXPECT_EQ(g.director().ledger().last_tick,1u);
}

TEST(LuaDirector, RepeatedIdenticalOrderDoesNotRestartRepair) {
    Game g(scene().map);
    ASSERT_TRUE(g.reload({"emit('order', 4)"}));
    for (unsigned i=0;i<800;++i) g.step({});
    EXPECT_EQ(g.partner().repairs,3u);
    EXPECT_TRUE(g.progress().open());
    EXPECT_EQ(g.partner().plans,1u);
}

TEST(ScriptFiles, ExternalWatchDebouncesAndHandlesMissingOrPartialWrites) {
    Files temp;
    ScriptWatch w;
    w.follow(temp.file,"return");
    EXPECT_THROW((void)w.poll(120),std::exception);
    std::ofstream(temp.file)<<"return";
    EXPECT_FALSE(w.poll(120));
    std::ofstream(temp.file)<<"e";
    EXPECT_FALSE(w.poll(120));
    std::ofstream(temp.file)<<"\xef\xbb\xbf" "emit('award',5)";
    EXPECT_FALSE(w.poll(120));
    auto fresh=w.poll(120);
    ASSERT_TRUE(fresh);
    EXPECT_EQ(fresh->source,"emit('award',5)");
    EXPECT_FALSE(w.poll(120));
    std::ofstream(temp.file)<<std::string(8193,'x');
    EXPECT_THROW((void)w.poll(120),std::exception);
    w.stop();
    EXPECT_FALSE(w.active());
    EXPECT_FALSE(w.poll(120));
}

TEST(ScriptFiles, WatchedEditsSwitchBehaviourWithoutRestartingTheGame) {
    Files temp;
    ScriptWatch w;
    Game g(scene().map);
    Script live{"emit('award',2)"};
    ASSERT_TRUE(g.reload(live));
    w.follow(temp.file,live.source);
    g.step({});
    for (auto script:{"while true do end","emit('award',10)"}) {
        std::ofstream(temp.file)<<script;
        EXPECT_FALSE(w.poll(120));
        auto edited=w.poll(120);
        ASSERT_TRUE(edited);
        g.reload(*edited);
        g.step({});
    }
    EXPECT_EQ(g.stats().ticks,3u);
    EXPECT_EQ(g.director().rejected(),1u);
    EXPECT_EQ(g.director().ledger().points,14u);
}

TEST(ScriptFiles, V1UnchangedAndV2SelfContainedAcrossUnicodeSaveAndReplay) {
    auto old=read_document(assets/"watchtower.json");
    EXPECT_FALSE(old.script);
    EXPECT_NE(encode(old).find("\"version\": 1"),std::string::npos);
    auto doc=scene();
    ASSERT_TRUE(doc.script);
    doc.script->source+="\n-- 测试嵌入的中文注释\n";
    doc.script->period=99;
    Files temp;
    write_document(temp.doc,doc);
    auto copy=read_document(temp.doc);
    EXPECT_EQ(copy.script,doc.script);
    EXPECT_EQ(encode(copy),encode(doc));
    Session s(copy);
    s.play();
    s.step();
    EXPECT_EQ(s.game().director().ledger().points,50u);
    EXPECT_EQ(s.game().partner().goal,Goal::all);
    s.stop();
    EXPECT_FALSE(s.game().director().script());
    EXPECT_EQ(encode(s.document()),encode(doc));
}

TEST(ScriptFiles, FailedValidationCannotReplaceExistingFileOrChangeDocument) {
    Files temp;
    auto doc=scene();
    write_document(temp.doc,doc);
    auto before=encode(doc);
    doc.script->source="return io.open('abc')";
    EXPECT_THROW(write_document(temp.doc,doc),std::exception);
    EXPECT_EQ(encode(read_document(temp.doc)),before);
    Session s(scene());
    EXPECT_THROW(s.change("broken",[](Document& d){ d.script->period=14; }),std::exception);
    EXPECT_FALSE(s.dirty());
    EXPECT_FALSE(s.can_undo());
}

TEST(ScriptFiles, VersionLanguageAndPeriodAreStrictlyChecked) {
    for (const auto& [from,to]:std::array{std::pair{"\"version\": 2","\"version\": 1"},
              std::pair{"\"lua54\"","\"other\""},std::pair{"\"period\": 120","\"period\": 0.5"}}) {
        auto raw=encode(scene());
        const auto index=raw.find(from);
        ASSERT_NE(index,raw.npos);
        raw.replace(index,std::string_view(from).size(),to);
        EXPECT_THROW((void)decode(raw),std::exception);
    }
}

TEST(ScriptFiles, ScriptChangeUndoRedoKeepsGeometryAndSessionIsolated) {
    Session s(scene());
    auto rev=s.revision();
    s.change("disable",[](Document& d){d.script.reset();});
    EXPECT_FALSE(s.document().script);
    s.undo();
    EXPECT_TRUE(s.document().script);
    EXPECT_FALSE(s.dirty());
    s.redo();
    EXPECT_FALSE(s.document().script);
    EXPECT_EQ(rev,s.revision());
    s.play();
    ASSERT_TRUE(s.simulation()->reload({"emit('award',25)"}));
    s.step();
    EXPECT_EQ(s.game().director().ledger().points,25u);
    s.stop();
    EXPECT_FALSE(s.document().script);
    EXPECT_EQ(s.game().director().ledger().points,0u);
}

TEST(TickHistory, WrapAndUncommittedRowsPreservePublishedSampleWindow) {
    Profile h;
    h.prepare(2);
    auto bytes=h.bytes();
    for (std::size_t i=0;i<400;++i) {
        h.record(0,1us*i,2us);
        h.record(1,1us*i+3us,4us);
        h.commit();
    }
    EXPECT_EQ(h.size(),Profile::capacity);
    EXPECT_EQ(h.ticks(),400u);
    h.record(0,5000us,1us);
    EXPECT_EQ(h.row(0)[0].start,160us);
    EXPECT_EQ(h.row(239)[0].start,399us);
    EXPECT_EQ(h.micros(1,2),7);
    EXPECT_EQ(h.bytes(),bytes);
    EXPECT_THROW((void)h.row(240),std::out_of_range);
    EXPECT_THROW(h.record(2,0ns,1ns),std::out_of_range);
    EXPECT_THROW((void)h.summary(3),std::out_of_range);
}

TEST(TickHistory, NearestRankP95AndMedianUseOnlyRetainedRows) {
    Profile h;
    h.prepare(1);
    EXPECT_EQ(h.summary(0).median,0);
    for (int i=1;i<=20;++i) { h.record(0,0ns,i*1us); h.commit(); }
    EXPECT_DOUBLE_EQ(h.summary(0).median,10.5);
    EXPECT_DOUBLE_EQ(h.summary(0).p95,19);
    EXPECT_DOUBLE_EQ(h.summary(0).peak,20);
}

TEST(TickHistory, DisabledByDefaultAndExportsExactlyTheCompletedSteps) {
    auto doc=scene();
    Game g(doc.map);
    g.step({});
    EXPECT_EQ(g.profile().bytes(),0u);
    EXPECT_THROW((void)trace_json(g),std::invalid_argument);
    Game live(doc.map,false,{},true);
    ASSERT_TRUE(live.reload(*doc.script));
    for (int i=0;i<245;++i) live.step({});
    const auto& h=live.profile();
    EXPECT_EQ(h.size(),240u);
    EXPECT_EQ(h.width(),9u);
    EXPECT_EQ(live.timings()[0].name,"script");
    for (std::size_t i=0;i<h.size();++i) {
        const auto data=h.row(i);
        for (std::size_t j=1;j<data.size();++j)
            ASSERT_GE(data[j].start,data[j-1].start+data[j-1].duration);
    }
    auto text=trace_json(live);
    EXPECT_NE(text.find("\"name\":\"script\""),text.npos);
    EXPECT_NE(text.find("\"tick\":245}"),text.npos);
    EXPECT_EQ(text.find("\"tick\":5}"),text.npos);
    Files temp;
    export_profile(temp.doc,live);
    EXPECT_EQ(fs::file_size(temp.doc),text.size());
}
} // namespace
