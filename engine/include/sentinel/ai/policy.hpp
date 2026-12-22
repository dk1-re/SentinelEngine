#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <istream>
#include <locale>
#include <stdexcept>
#include <string>

namespace sentinel::ai {
// Fixed dimensions keep inference allocation-free and limit the weight file
// to a known topology. Invalid actions are excluded before normalization.
template<std::size_t Inputs,std::size_t Hidden,std::size_t Actions>
class MaskedPolicy {
public:
    using Observation=std::array<float,Inputs>;
    using Mask=std::array<int,Actions>;
    struct Prediction {
        std::array<float,Actions> probability{};
        std::size_t action{};
    };
    static MaskedPolicy read(std::istream& file) {
        file.imbue(std::locale::classic());
        std::string magic;
        unsigned version{},inputs{},hidden{},actions{};
        if (!(file>>magic>>version>>inputs>>hidden>>actions) || magic!="SE_POLICY" ||
            version!=1 || inputs!=Inputs || hidden!=Hidden || actions!=Actions)
            throw std::invalid_argument("policy header mismatch");
        MaskedPolicy p;
        auto read_values=[&](auto& values) {
            for (float& v:values)
                if (!(file>>v) || !std::isfinite(v) || std::abs(v)>100)
                    throw std::invalid_argument("invalid policy parameter");
        };
        read_values(p.first_);read_values(p.bias_);read_values(p.last_);read_values(p.offset_);
        file>>std::ws;
        if (!file.eof()) throw std::invalid_argument("trailing policy data");
        return p;
    }
    Prediction operator()(const Observation& obs,const Mask& mask) const {
        for (auto f:obs) if (!std::isfinite(f) || std::abs(f)>100)
            throw std::invalid_argument("invalid observation");
        auto h=bias_;
        for (std::size_t i=0;i<Hidden;++i) {
            for (std::size_t j=0;j<Inputs;++j) h[i]+=first_[i*Inputs+j]*obs[j];
            h[i]=std::tanh(h[i]);
        }
        Prediction out{};
        float best=-1e30f;
        for (std::size_t i=0;i<Actions;++i) {
            if (!mask[i]) continue;
            float v=offset_[i];
            for (std::size_t j=0;j<Hidden;++j) v+=last_[i*Hidden+j]*h[j];
            out.probability[i]=v;
            if (v>best) {best=v;out.action=i;}
        }
        float total=0;
        for (std::size_t i=0;i<Actions;++i) if (mask[i]) {
            auto& v=out.probability[i];
            v=std::exp(v-best);
            total+=v;
        }
        if (!(total>0)) throw std::invalid_argument("empty action mask");
        for (auto& value:out.probability) value/=total;
        return out;
    }
private:
    MaskedPolicy()=default;
    std::array<float,Hidden*Inputs> first_{};
    std::array<float,Hidden> bias_{};
    std::array<float,Actions*Hidden> last_{};
    std::array<float,Actions> offset_{};
};
} // namespace sentinel::ai
