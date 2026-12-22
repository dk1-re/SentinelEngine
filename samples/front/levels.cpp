#include "battle.hpp"
#include <nlohmann/json.hpp>
#include <fstream>
#include <random>
#include <iostream>
#include <algorithm>
#ifdef _WIN32
#include <Windows.h>
#endif
namespace front {
namespace {
using Json=nlohmann::json;
std::string read(const fs::path& path,std::size_t max_size) {
    const auto size=fs::file_size(path);
    if (size>max_size) throw std::invalid_argument("campaign file too large");
    std::string text(std::size_t(size),'\0');
    std::ifstream f(path,std::ios::binary);
    if (!f.read(text.data(),std::streamsize(size))) throw std::runtime_error("cannot read campaign file");
    return text;
}
void check(bool condition) {
    if (!condition) throw std::invalid_argument("invalid campaign data");
}
Json decode(std::string_view text) {
    check(text.size()<131072);
    return Json::parse(text,[](int depth,Json::parse_event_t,Json&){check(depth<12);return true;});
}
float scalar(const Json& n) {
    check(n.is_number() && std::abs(n.get<double>())<40);
    return n.get<float>();
}
Vec point(const Json& a,std::size_t offset=0) {
    return {scalar(a.at(offset)),scalar(a.at(offset+1))};
}
}
Space battlefield(const Level& level) {
    Space world({{-16,-12},{16,12}});
    std::vector<Collider> walls{
        {1,{{-14,-9},{-13,9}}},{2,{{13,-9},{14,9}}},
        {3,{{-13,-9},{13,-8}}},{4,{{-13,8},{13,9}}}};
    for (auto b:level.cover) walls.push_back({unsigned(walls.size()+1),b});
    world.rebuild(walls);
    return world;
}
Missions parse_levels(std::string_view text) {
    auto doc=decode(text);
    check(doc.at("version")==1 && doc.at("sectors").size()==3);
    Missions levels;
    constexpr std::array names{"clear","defend","overload"};
    constexpr std::array roles{"hunter","flanker","gunner","warden"};
    for (std::size_t i=0;i<3;++i) {
        auto& level=levels[i];
        const auto& raw=doc.at("sectors").at(i);
        check(raw.at("task")==names[i]);
        level.task=Objective(i);
        level.title=raw.at("title").get<std::string>();
        check(!level.title.empty() && level.title.size()<=60);
        level.start=point(raw.at("spawn"));
        if (level.task==Objective::defend) {
            const auto& seconds=raw.at("seconds");
            check(seconds.is_number_unsigned() && seconds>=10 && seconds<=180);
            level.duration=seconds.get<unsigned>()*60;
        }
        for (const auto& rect:raw.at("cover")) {
            check(rect.size()==4 && level.cover.size()<32);
            auto extent=point(rect,2);
            check(extent.x>=.5f && extent.z>=.5f);
            auto bounds=Box::around(point(rect),extent*.5f);
            check(arena.contains(bounds));
            for (auto old:level.cover) check(!old.touches(bounds));
            level.cover.push_back(bounds);
        }
        const auto world=battlefield(level);
        auto free=[&](Vec p){return arena.contains(Box::around(p,{.9f,.9f})) && world.overlaps(p,.9f).empty();};
        check(free(level.start) && (i!=1 || (free({}) && length(level.start)>1.8f)));
        sentinel::ai::NavGrid test(world,arena,.5f,.87f);
        int bosses=0;
        check(raw.at("waves").is_array());
        for (const auto& batch:raw.at("waves")) {
            check(batch.is_array() && !batch.empty() && batch.size()<=6 && level.waves.size()<4);
            auto& list=level.waves.emplace_back();
            for (const auto& row:batch) {
                const auto key=row.at(0).get<std::string>();
                const auto found=std::ranges::find(roles,key);
                check(found!=roles.end() && row.size()==3);
                const auto p=point(row,1);
                check(free(p) && (i!=1 || length(p)>1.8f) && length(level.start-p)>3 && bool(test.find(p,level.start)));
                for (auto prev:list) check(length(p-prev.at)>2);
                Role role=Role(1+int(found-roles.begin()));
                if (role==Role::warden) ++bosses;
                list.push_back({role,p});
            }
        }
        check(!level.waves.empty() && bosses==(i==2?1:0));
    }
    return levels;
}

unsigned Record::unlocked() const {
    return best[0]?(best[1]?3u:2u):1u;
}
void Record::complete(unsigned sector,int points) {
    if (sector>=unlocked() || points<=0 || points>999999) throw std::invalid_argument("bad sector result");
    best[sector]=std::max(best[sector],points);
}
Record read_save(const fs::path& name) {
    if (!fs::exists(name)) return {};
    const auto doc=decode(read(name,4096));
    check(doc.at("format")=="sentinel.front" && doc.at("version")==1 && doc.at("best").size()==3);
    Record rec;
    for (unsigned i=0;i<3;++i) {
        const auto& n=doc.at("best").at(i);
        check(n.is_number_unsigned() && n<=999999);
        if (n!=0) rec.complete(i,n.get<int>());
    }
    return rec;
}
void save(const fs::path& name,const Record& record) {
    Record checked;
    for (unsigned i=0;i<3;++i) if (record.best[i]) checked.complete(i,record.best[i]);
    if (!name.parent_path().empty()) fs::create_directories(name.parent_path());
    auto temp=name;
    temp+=".tmp-"+std::to_string(std::random_device{}());
    if (fs::exists(temp)) throw std::runtime_error("temporary save already exists");
    try {
        std::ofstream out(temp,std::ios::binary);
        out.exceptions(std::ios::badbit|std::ios::failbit);
        out<<Json{{"format","sentinel.front"},{"version",1},{"best",record.best}}.dump(2)<<"\n";
        out.close();
#ifdef _WIN32
        if (!MoveFileExW(temp.c_str(),name.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH))
            throw std::system_error(int(GetLastError()),std::system_category());
#else
        fs::rename(temp,name);
#endif
    } catch (...) {
        std::error_code ec;
        fs::remove(temp,ec);
        throw;
    }
}
int verify_campaign(const fs::path& folder) {
    auto model=sentinel::model::load_glb(read(folder/"kestrel.glb",16*1024*1024));
    for (auto name:action_names) (void)model.clip(name);
    std::cout<<"model=kestrel joints="<<model.bones.size()<<" clips="<<model.clips.size()
             <<" vertices="<<model.points.size()<<" triangles="<<model.indices.size()/3<<'\n';
    auto missions=parse_levels(read(folder/"sectors.json",131072));
    auto a=replay(missions);
    std::cout<<a;
    if (a!=replay(missions) || a.find("lost")!=a.npos) return 1;
    std::cout<<"campaign=complete\n";
    return 0;
}
} // namespace front
