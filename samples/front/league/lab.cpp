#include "lab.hpp"
#include <chrono>
#include <fstream>
namespace front::league {
Lab::Lab(const fs::path& root,const fs::path& custom,const fs::path& file) {
    if (!file.empty()) {
        log=replay_file(file);recorded=true;
        rules=log.front().state.rules;
        return;
    }
    for (auto name:{"initial.policy","middle.policy","final.policy"}) policies.push_back(load(root/name));
    if (!custom.empty()) {policies.push_back(load(custom));checkpoint=3;}
    simulate(true);
}
void Lab::simulate(bool measure) {
    if (recorded) return;
    const Controller target{nullptr,rival};
    log=play(rules,{&policies.at(checkpoint)},target);
    if (measure) {
        scores.clear();
        Rules test{4000000+10000u*unsigned(std::min(3,rules.map)),rules.map,rules.goal};
        for (auto& actor:policies) scores.push_back(series({&actor},target,test,128));
    }
    cursor=0;progress=0;paused=false;message.clear();
}
void Lab::seek(int index) {
    cursor=std::size_t(std::clamp(index,0,int(log.size())-1));
    paused=true;
    // Park on the impact frame so a shot remains visible during inspection.
    progress=cursor?.68f:0;
}
void Lab::advance(float seconds) {
    if (paused || ended()) return;
    progress+=seconds*speed/.64f;
    while (progress>=1 && cursor+1<log.size()) {++cursor;progress-=1;}
    if (progress>=1) {progress=1;paused=true;}
}
void Lab::save(const fs::path& folder) {
    fs::create_directories(folder);
    auto stamp=std::chrono::system_clock::now().time_since_epoch().count();
    auto name="duel-"+std::to_string(rules.seed)+"-"+std::to_string(stamp)+".duel";
    auto path=folder/name;
    if (fs::exists(path)) throw std::runtime_error("replay exists");
    std::ofstream stream(path);
    write(stream,log);
    stream.close();
    if (!stream || replay_file(path).back().state!=log.back().state)
        throw std::runtime_error("replay verification failed");
    message="已保存并校验    userdata/replays/"+name;
}
} // namespace front::league
