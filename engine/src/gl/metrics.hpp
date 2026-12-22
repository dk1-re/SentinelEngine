#pragma once
#include "program.hpp"
#include "sentinel/render/gl.hpp"
#include <algorithm>
#include <cmath>

namespace sentinel::gfx::detail {
struct Timers {
    static constexpr unsigned capacity=12;
    struct Record { GLuint stamps[4]{}; std::uint64_t ordinal{}; };
    std::array<Record,capacity> records{};
    unsigned head{},count{};
    bool enabled{};
    std::uint64_t serial{};
    Timers() {
        for (auto& record:records) glGenQueries(4,record.stamps);
    }
    ~Timers() {
        for (auto& record:records) glDeleteQueries(4,record.stamps);
    }
    Record* begin() {
        ++serial;
        if (!enabled || count==capacity) return nullptr;
        auto& r=records[(head+count)%capacity];
        r.ordinal=serial;
        glQueryCounter(r.stamps[0],GL_TIMESTAMP);
        return &r;
    }
    void boundary(Record* rec,unsigned stage) {
        if (!rec) return;
        glQueryCounter(rec->stamps[stage],GL_TIMESTAMP);
        if (stage==3) ++count;
    }
    std::vector<GpuTimes> collect(bool wait) {
        std::vector<GpuTimes> result;
        while (count) {
            auto& rec=records[head];
            if (!wait) {
                GLint ready=0;
                glGetQueryObjectiv(rec.stamps[3],GL_QUERY_RESULT_AVAILABLE,&ready);
                if (!ready) break;
            }
            GLuint64 stamp[4]{};
            for (int i=0;i<4;++i) glGetQueryObjectui64v(rec.stamps[i],GL_QUERY_RESULT,&stamp[i]);
            head=(head+1)%capacity;
            --count;
            if (!std::is_sorted(stamp,stamp+4) || stamp[3]==stamp[0]) continue;
            auto& row=result.emplace_back();
            row.frame=rec.ordinal;
            for (int i=0;i<3;++i) row.milliseconds[i]=double(stamp[i+1]-stamp[i])*1.e-6;
        }
        return result;
    }
};
} // namespace sentinel::gfx::detail
