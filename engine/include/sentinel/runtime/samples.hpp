#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <cstddef>
#include <utility>

namespace sentinel {
template<std::size_t Capacity>
class Samples {
    static_assert(Capacity>0);
public:
    void push(double ms) {
        if (!(ms>=0 && ms<=std::numeric_limits<float>::max())) throw std::invalid_argument("invalid duration");
        data_[cursor_]=float(ms);
        cursor_=(cursor_+1)%Capacity;
        used_=std::min(used_+1,Capacity);
    }
    std::size_t size() const {return used_;}
    float operator[](std::size_t i) const {
        if (i>=used_) throw std::out_of_range("sample");
        return data_[(Capacity+cursor_-used_+i)%Capacity];
    }
    std::pair<float,float> summary() const {
        if (!used_) return {};
        auto values=data_;
        std::sort(values.begin(),values.begin()+used_);
        return {values[(used_-1)/2],values[(95*used_-1)/100]};
    }
private:
    std::array<float,Capacity> data_{};
    std::size_t cursor_{},used_{};
};
} // namespace sentinel
