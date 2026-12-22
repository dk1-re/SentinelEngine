#include "document.hpp"
#include <nlohmann/json.hpp>

#include <array>
#include <fstream>
#include <random>
#include <system_error>
#ifdef _WIN32
#include <Windows.h>
#endif

namespace studio {
namespace {
using Json=nlohmann::json;
constexpr std::size_t max_bytes=2*1024*1024;
constexpr std::array kinds{"plant","tower","cargo","crate","divider"};
constexpr std::array types{"selector","condition","action"};

template<class Names>
int named(const Json& value,const Names& names) {
    const auto key=value.get<std::string>();
    const auto p=std::find(names.begin(),names.end(),key);
    if (p==names.end()) throw std::invalid_argument("未知组件或行为名");
    return static_cast<int>(p-names.begin());
}
int integer(const Json& item) {
    if (!item.is_number_integer() || item.get<double>()<0 || item.get<double>()>100000)
        throw std::invalid_argument("编号或参数超出范围");
    return item.get<int>();
}
float scalar(const Json& item) {
    if (!item.is_number() || !(std::abs(item.get<double>())<=100000))
        throw std::invalid_argument("无效数值");
    return item.get<float>();
}
Vec vec(const Json& value) {
    if (!value.is_array() || value.size()!=2) throw std::invalid_argument("需要二维坐标");
    return {scalar(value.at(0)),scalar(value.at(1))};
}
Json xy(Vec p) { return Json::array({p.x,p.z}); }
const Json& list(const Json& parent,const char* key,std::size_t limit) {
    const auto& result=parent.at(key);
    if (!result.is_array() || result.size()>limit) throw std::invalid_argument("对象列表长度或类型错误");
    return result;
}
} // namespace

std::string encode(const Document& doc) {
    validate_map(doc.map);
    doc.graph.validate();
    Json j{{"format","sentinel.scene"},{"version",1},{"player",xy(doc.map.spawn)}};
    if (doc.script) {
        validate_script(*doc.script);
        j["version"]=2;
        j["script"]={{"language","lua54"},{"period",doc.script->period},{"source",doc.script->source}};
    }
    for (const auto p : doc.map.relays) j["relays"].push_back(xy(p));
    auto& blocks=j["blocks"]=Json::array();
    for (const auto& b : doc.map.blocks) {
        blocks.push_back({{"kind",kinds.at(std::size_t(b.kind))},{"min",xy(b.base.lo)},{"max",xy(b.base.hi)},
                          {"height",b.height},{"quarterTurns",b.turns}});
    }
    auto& guards=j["guards"]=Json::array();
    for (const auto& f : doc.map.flights) {
        const auto& s=f.tuning.sensor;
        guards.push_back({{"from",xy(f.from)},{"to",xy(f.to)},{"heading",f.heading},
                          {"period",f.period},{"speed",f.tuning.speed},
                          {"sensor",{{"range",s.range},{"halfAngle",s.half_angle},{"wallGain",s.wall_gain},
                           {"confirm",s.confirmation},{"retain",s.retain},{"recall",s.recall}}}});
    }
    for (const auto& n : doc.graph.nodes) {
        Json node{{"id",n.id},{"type",types.at(std::size_t(n.type))},{"xy",xy(n.at)}};
        if (n.type==Type::condition) {
            node["check"]=check_keys.at(n.operation);
            node["enabled"]=n.linked;
            node["threshold"]=n.threshold;
            node["next"]=n.next;
        } else if (n.type==Type::action) node["task"]=task_keys.at(n.operation);
        j["behavior"].push_back(std::move(node));
    }
    return j.dump(2)+"\n";
}

Document decode(std::string_view input) {
    if (input.size()>max_bytes) throw std::invalid_argument("场景文件超过 2 MiB");
    const auto j=Json::parse(input,[](int depth,Json::parse_event_t,Json&) {
        if (depth>16) throw std::invalid_argument("场景文件嵌套过深");
        return true;
    });
    const auto version=integer(j.at("version"));
    if (j.at("format")!="sentinel.scene" || (version!=1 && version!=2) ||
        (version==2)!=j.contains("script"))
        throw std::invalid_argument("无法识别的场景格式或版本");
    Document doc{};
    if (version==2) {
        const auto& s=j.at("script");
        if (s.at("language")!="lua54") throw std::invalid_argument("无法识别的脚本语言");
        doc.script=Script{s.at("source").get<std::string>(),integer(s.at("period"))};
        validate_script(*doc.script);
    }
    auto& m=doc.map;
    m.spawn=vec(j.at("player"));
    const auto& relays=list(j,"relays",3);
    for (std::size_t i=0;i<m.relays.size();++i) m.relays[i]=vec(relays.at(i));
    for (const auto& b : list(j,"blocks",128)) {
        m.blocks.push_back({Kind(named(b.at("kind"),kinds)),{vec(b.at("min")),vec(b.at("max"))},
                            scalar(b.at("height")),unsigned(integer(b.at("quarterTurns")))});
    }
    for (const auto& g : list(j,"guards",8)) {
        Flight f{vec(g.at("from")),vec(g.at("to")),scalar(g.at("heading")),scalar(g.at("period"))};
        f.tuning.speed=scalar(g.at("speed"));
        const auto& s=g.at("sensor");
        f.tuning.sensor={scalar(s.at("range")),scalar(s.at("halfAngle")),scalar(s.at("wallGain")),
                         unsigned(integer(s.at("confirm"))),unsigned(integer(s.at("retain"))),
                         unsigned(integer(s.at("recall")))};
        m.flights.push_back(f);
    }
    doc.graph.nodes.clear();
    for (const auto& node : list(j,"behavior",65)) {
        Node n{integer(node.at("id")),Type(named(node.at("type"),types)),vec(node.at("xy"))};
        if (n.type==Type::condition) {
            n.operation=named(node.at("check"),check_keys);
            n.linked=node.at("enabled").get<bool>();
            n.threshold=integer(node.at("threshold"));
            n.next=integer(node.at("next"));
        } else if (n.type==Type::action) n.operation=named(node.at("task"),task_keys);
        doc.graph.nodes.push_back(n);
    }
    doc.graph.validate();
    validate_map(m);
    return doc;
}

Document read_document(const fs::path& path) {
    const auto size=fs::file_size(path);
    if (size>max_bytes) throw std::invalid_argument("场景文件超过 2 MiB");
    std::ifstream file(path,std::ios::binary);
    std::string data(static_cast<std::size_t>(size),'\0');
    if (!file.read(data.data(),static_cast<std::streamsize>(size))) throw std::runtime_error("无法读取场景");
    return decode(data);
}
static void publish(const fs::path& path,const std::string& bytes) {
    // Write a complete sibling, close it, then replace. The current document
    // and the previous file remain usable on validation and I/O failures.
    auto temporary=path;
    temporary+=".tmp-"+std::to_string(std::random_device{}());
    if (fs::exists(temporary)) throw std::runtime_error("临时文件名冲突");
    try {
        std::ofstream file(temporary,std::ios::binary);
        file.exceptions(std::ios::failbit|std::ios::badbit);
        file<<bytes;
        file.close();
#ifdef _WIN32
        if (!MoveFileExW(temporary.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH))
            throw std::system_error(int(GetLastError()),std::system_category(),"场景保存失败");
#else
        fs::rename(temporary,path);
#endif
    } catch (...) {
        std::error_code ec;
        fs::remove(temporary,ec);
        throw;
    }
}
void write_document(const fs::path& path,const Document& doc) { publish(path,encode(doc)); }

std::string trace_json(const Game& game) {
    const auto& trace=game.profile();
    if (!trace.size()) throw std::invalid_argument("没有可导出的模拟步");
    const auto start=trace.row(0).front().start;
    Json events=Json::array();
    for (std::size_t i=0;i<trace.size();++i) {
        const auto row=trace.row(i);
        for (std::size_t j=0;j<row.size();++j) {
            const auto& interval=row[j];
            events.push_back({{"name",game.timings()[j].name},{"ph","X"},{"cat","simulation"},
                {"pid",1},{"tid",1},{"ts",double((interval.start-start).count())/1000},
                {"dur",double(interval.duration.count())/1000},
                {"args",{{"tick",trace.ticks()-trace.size()+i+1}}}});
        }
    }
    return Json{{"traceEvents",std::move(events)},{"displayTimeUnit","ms"}}.dump()+"\n";
}
void export_profile(const fs::path& path,const Game& game) { publish(path,trace_json(game)); }
} // namespace studio
