#include "director.hpp"

#include <cmath>
#include <fstream>
#include <stdexcept>

namespace relay {
using namespace sentinel::script;
Script read_script(const std::filesystem::path& file,int period) {
    auto size=std::filesystem::file_size(file);
    if (size==0 || size>Program::max_bytes) throw std::invalid_argument("Lua file must contain 1..8192 bytes");
    std::ifstream input(file,std::ios::binary);
    std::string text(static_cast<std::size_t>(size),'\0');
    if (!input.read(text.data(),std::streamsize(text.size())) || input.peek()!=std::char_traits<char>::eof())
        throw std::runtime_error("incomplete script read");
    if (text.starts_with("\xef\xbb\xbf")) text.erase(0,3);
    return {std::move(text),period};
}
void ScriptWatch::follow(std::filesystem::path path,std::string active) {
    path_=std::move(path);
    seen_=std::move(active);
    pending_.reset();
}
std::optional<Script> ScriptWatch::poll(int period) {
    if (!active()) return {};
    Script next;
    try { next=read_script(path_,period); }
    catch (...) { pending_.reset(); throw; }
    if (next.source==seen_) { pending_.reset(); return {}; }
    if (!pending_ || *pending_!=next.source) { pending_=next.source; return {}; }
    pending_.reset();
    seen_=next.source;
    return next;
}
void validate_script(const Script& spec) {
    Director probe;
    if (!probe.install(spec,{})) throw std::invalid_argument(probe.error());
}

bool Director::evaluate(Version& version,Snapshot s,Effects& next,std::string& msg) const {
    const Input values[]={{"tick",double(s.tick)},{"period",double(version.spec.period)},
        {"powered",double(s.powered)},{"alert",s.alert},{"captures",double(s.captures)},
        {"repairs",double(s.repairs)},{"waves",double(ledger_.waves)},{"points",double(ledger_.points)},
        {"last",double(ledger_.last)}};
    Batch commands;
    if (!version.vm.run(values,commands,msg)) return false;
    Effects e;
    bool pace=false,award=false;
    for (const auto& cmd:commands.view()) {
        const auto [a,b]=cmd.args;
        if (cmd.key()=="pulse" && !e.pulse && cmd.arity==2 && a==std::floor(a) &&
            a>=1 && a<=3 && b>=1 && b<=24) {
            e.pulse=int(a);
            e.radius=float(b);
        } else if (cmd.key()=="award" && !award && cmd.arity==1 && a>=0 && a<=1000 && a==std::floor(a)) {
            award=true;
            e.award=int(a);
        } else if (cmd.key()=="order" && e.order<0 && cmd.arity==1 && a>=0 && a<=5 && a==std::floor(a)) {
            e.order=int(a);
        } else if (cmd.key()=="pace" && !pace && cmd.arity==2 && a>=0.25 && a<=2 && b>=0.25 && b<=2) {
            pace=true;
            e.player=float(a);
            e.guards=float(b);
        } else {
            msg="invalid or duplicate command: "+std::string(cmd.key());
            return false;
        }
    }
    next=e;
    return true;
}
bool Director::install(Script spec,Snapshot next) {
    try {
        if (spec.period<15 || spec.period>600) throw std::invalid_argument("period must be between 15 and 600");
        auto staged=std::make_unique<Version>(std::move(spec),sequence_+1);
        Effects ignored;
        if (!evaluate(*staged,next,ignored,error_)) { ++rejected_; return false; }
        previous_=std::move(current_);
        current_=std::move(staged);
        ++sequence_;
        error_.clear();
        return true;
    } catch (const std::exception& e) {
        error_=e.what();
        ++rejected_;
        return false;
    }
}

Effects Director::update(Snapshot frame) {
    while (current_) {
        Effects effects;
        if (evaluate(*current_,frame,effects,scratch_)) {
            ledger_.points+=unsigned(effects.award);
            if (effects.pulse) {
                ++ledger_.waves;
                ledger_.last=effects.pulse;
                ledger_.last_tick=frame.tick;
            }
            return effects;
        }
        ++faults_;
        error_="v"+std::to_string(current_->id)+" @ tick "+std::to_string(frame.tick)+" / "+scratch_;
        current_=std::move(previous_);
    }
    return {};
}
} // namespace relay
