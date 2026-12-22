#include "dialogue.hpp"
#include <nlohmann/json.hpp>
#include <fstream>
#include <random>
#ifdef _WIN32
#include <windows.h>
#endif

namespace relay::npc {
namespace {
using Json=nlohmann::json;
bool valid(const Note& n) {
    return (n.tag=="note" || n.tag=="mission" || n.tag=="name") &&
        !n.text.empty() && n.text.size()<=128 &&
        std::none_of(n.text.begin(),n.text.end(),[](unsigned char c){return c<32;});
}
// Match ASCII station names and UTF-8 characters. Reward target matches
// above freshness; the operator's preferred name is always salient.
int affinity(std::string_view query,const Note& n) {
    int score=n.tag=="name"?32:n.tag=="note"?3:0;
    for (std::size_t i=0;i<query.size();) {
        const auto c=static_cast<unsigned char>(query[i]);
        const std::size_t count=c<128?1:c<224?2:c<240?3:4;
        if (n.text.find(query.substr(i,count))!=std::string::npos)
            score+=c>='A' && c<='C'?16:c>=128?2:0;
        i+=count;
    }
    return score;
}
}
Memory::Memory(fs::path file):file_(std::move(file)) {
    try {
        if (file_.empty() || !fs::exists(file_)) return;
        if (fs::file_size(file_)>32768) throw std::runtime_error("memory size");
        std::ifstream stream(file_,std::ios::binary);
        auto doc=Json::parse(stream);
        const auto& list=doc.at("notes");
        if (doc.at("version")!=1 || !list.is_array() || list.size()>capacity)
            throw std::runtime_error("memory format");
        for (const auto& row:list) {
            Note item{row.at("tag").get<std::string>(),row.at("text").get<std::string>()};
            if (!valid(item)) throw std::runtime_error("invalid note");
            records_.push_back(std::move(item));
        }
    } catch (const std::exception&) { records_.clear(); healthy_=false; }
}
bool Memory::put(Note note) {
    if (!valid(note) || !healthy_) return false;
    auto next=records_;
    std::erase_if(next,[&](const Note& old){ return old==note || (note.tag=="name" && old.tag=="name"); });
    if (next.size()>=capacity) {
        auto it=std::find_if(next.begin(),next.end(),[](const Note& n){return n.tag=="mission";});
        if (it==next.end()) it=std::find_if(next.begin(),next.end(),[](const Note& n){return n.tag!="name";});
        if (it==next.end()) return false;
        next.erase(it);
    }
    next.push_back(std::move(note));
    return store(std::move(next));
}
bool Memory::clear() { return store({}); }
bool Memory::store(std::vector<Note> next) {
    if (!file_.empty()) {
        fs::path temp;
        bool created=false;
        try {
            Json rows=Json::array();
            for (const auto& n:next) rows.push_back({{"tag",n.tag},{"text",n.text}});
            const auto bytes=Json{{"version",1},{"notes",rows}}.dump(2);
            if (!file_.parent_path().empty()) fs::create_directories(file_.parent_path());
            temp=file_;
            temp+=".part-"+std::to_string(std::random_device{}());
            if (fs::exists(temp)) return false;
            std::ofstream out(temp,std::ios::binary);
            if (!out) throw std::runtime_error("cannot open memory file");
            created=true;
            out<<bytes;
            out.close();
            if (!out) throw std::runtime_error("cannot write memory");
#ifdef _WIN32
            if (!MoveFileExW(temp.c_str(),file_.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH))
                throw std::runtime_error("cannot replace memory");
#else
            fs::rename(temp,file_);
#endif
        } catch (const std::exception&) {
            std::error_code ignored;
            if (created) fs::remove(temp,ignored);
            healthy_=false;
            return false;
        }
    }
    records_=std::move(next);
    healthy_=true;
    return true;
}
std::vector<Note> Memory::recall(std::string_view query,std::size_t limit) const {
    std::vector<Note> result(records_.rbegin(),records_.rend());
    std::stable_sort(result.begin(),result.end(),[&](const Note& a,const Note& b){
        return affinity(query,a)>affinity(query,b);
    });
    if (result.size()>limit) result.resize(limit);
    return result;
}
} // namespace relay::npc
