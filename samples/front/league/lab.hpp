#pragma once
#include "match.hpp"

namespace front::league {
struct Lab {
    explicit Lab(const fs::path& root, const fs::path& custom={}, const fs::path& file={});
    std::vector<Policy> policies;
    Rules rules{4000002,0,9};
    int checkpoint=2;
    Script rival=Script::duelist;
    Replay log;
    std::vector<Results> scores;
    bool paused=false,recorded=false;
    std::size_t cursor{};
    float progress{},speed=1;
    std::string message;
    void simulate(bool measure);
    void seek(int index);
    void advance(float seconds);
    void save(const fs::path& folder);
    const Frame& frame() const {return log.at(cursor);}
    bool ended() const {return cursor+1==log.size() && progress>=1;}
};
} // namespace front::league
