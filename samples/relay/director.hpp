#pragma once
#include "sentinel/script/program.hpp"
#include <filesystem>
#include <optional>

namespace relay {
struct Script {
    std::string source;
    int period=120;
    bool operator==(const Script&) const = default;
};
Script read_script(const std::filesystem::path& file,int period=120);
void validate_script(const Script& spec);

// Only user-selected, bundled filenames are watched. Read twice before
// applying a change so that a partial save does not usually become active.
class ScriptWatch {
public:
    void follow(std::filesystem::path path,std::string active);
    void stop() { path_.clear(); pending_.reset(); }
    bool active() const { return !path_.empty(); }
    std::optional<Script> poll(int period);
private:
    std::filesystem::path path_;
    std::string seen_;
    std::optional<std::string> pending_;
};

struct Snapshot {
    std::uint64_t tick=1;
    int powered{};
    unsigned captures{},repairs{};
    float alert{};
};
struct Effects {
    float player=1,guards=1;
    int pulse{},award{},order=-1;
    float radius{};
};
struct Ledger {
    std::uint64_t waves{},points{},last_tick{};
    int last{};
};

// Two versions at most. On the first fault in an accepted revision, discard
// all of its proposed commands and try the retained revision for the same tick.
class Director {
    struct Version {
        Script spec;
        sentinel::script::Program vm;
        unsigned id;
        explicit Version(Script s,unsigned revision):spec(std::move(s)),vm(spec.source),id(revision) {}
    };
public:
    bool install(Script spec,Snapshot next);
    Effects update(Snapshot frame);
    const Ledger& ledger() const { return ledger_; }
    const std::string& error() const { return error_; }
    const Script* script() const { return current_?&current_->spec:nullptr; }
    unsigned version() const { return current_?current_->id:0; }
    unsigned rejected() const { return rejected_; }
    unsigned faults() const { return faults_; }
    sentinel::script::Heap memory() const { return current_?current_->vm.memory():sentinel::script::Heap{}; }
    std::size_t retained_bytes() const { return previous_?previous_->vm.memory().live:0; }
private:
    bool evaluate(Version& version,Snapshot frame,Effects& next,std::string& message) const;
    std::unique_ptr<Version> current_,previous_;
    Ledger ledger_;
    std::string error_,scratch_;
    unsigned sequence_{},rejected_{},faults_{};
};
} // namespace relay
