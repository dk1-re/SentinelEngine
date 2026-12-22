#pragma once
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <span>
#include <stdexcept>
#include <vector>

namespace sentinel {

// Fixed history with a staging row: if a system throws, even the oldest
// published row stays intact. Storage is sized once at schedule compilation.
class Profile {
public:
    using Stamp=std::chrono::nanoseconds;
    struct Interval { Stamp start{},duration{}; };
    struct Summary { double median{},p95{},peak{}; }; // microseconds
    static constexpr std::size_t capacity=240;
    void prepare(std::size_t systems) {
        cells_.resize(systems*(capacity+1));
        width_=systems;
        ticks_=0;
    }
    void record(std::size_t column,Stamp start,Stamp duration) {
        if (column>=width_) throw std::out_of_range("profile column");
        cells_[(ticks_%(capacity+1))*width_+column]={start,duration};
    }
    void commit() noexcept { ++ticks_; }
    std::size_t width() const { return width_; }
    std::size_t size() const { return std::min<std::uint64_t>(ticks_,capacity); }
    std::uint64_t ticks() const { return ticks_; }
    std::size_t bytes() const { return cells_.capacity()*sizeof(Interval); }
    std::span<const Interval> row(std::size_t i) const {
        if (i>=size()) throw std::out_of_range("profile row");
        const auto offset=((ticks_-size()+i)%(capacity+1))*width_;
        return std::span<const Interval>(cells_).subspan(offset,width_);
    }
    // The aggregate covers the span from the first system to the last flush.
    double micros(std::size_t i,std::size_t column) const {
        const auto r=row(i);
        if (column>width_ || r.empty()) throw std::out_of_range("profile column");
        const auto duration=column==width_ ? r.back().start+r.back().duration-r.front().start :
            r[column].duration;
        return double(duration.count())/1000.0;
    }
    Summary summary(std::size_t column) const {
        if (column>width_) throw std::out_of_range("profile column");
        std::array<double,capacity> samples{};
        const auto count=size();
        if (!count) return {};
        for (std::size_t i=0;i<count;++i) samples[i]=micros(i,column);
        std::sort(samples.begin(),samples.begin()+count);
        return {(samples[(count-1)/2]+samples[count/2])*0.5,samples[(count*95-1)/100],samples[count-1]};
    }
private:
    std::vector<Interval> cells_;
    std::uint64_t ticks_{};
    std::size_t width_{};
};
} // namespace sentinel
