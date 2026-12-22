#pragma once
#include <algorithm>
#include <cstdint>
#include <limits>
#include <optional>
#include <stdexcept>
#include <utility>
#include <vector>

namespace sentinel {
// Fixed storage with a dense list of live indices. Object addresses survive
// unrelated removals. Tokens are meaningful only within their owner's lifetime.
template<class T>
class SlotPool {
    static constexpr std::uint32_t none=~std::uint32_t{0};
    struct Slot {
        std::optional<T> value;
        std::uint32_t generation=1, position{};
    };
public:
    struct Token {
        const SlotPool* owner{};
        std::uint32_t index=none,generation{};
        explicit operator bool() const {return owner!=nullptr;}
    };
    explicit SlotPool(std::size_t capacity) {
        if (!capacity || capacity>=none) throw std::invalid_argument("invalid pool capacity");
        slots_.resize(capacity);
        dense_.reserve(capacity);
        for (std::uint32_t i=0;i<capacity;++i) slots_[i].position=i+1;
        slots_.back().position=none;
    }
    SlotPool(const SlotPool&)=delete;
    SlotPool& operator=(const SlotPool&)=delete;
    template<class... Args> Token acquire(Args&&... args) {
        if (head_==none) {++dropped_;return {};}
        const auto index=head_;
        auto& slot=slots_[index];
        slot.value.emplace(std::forward<Args>(args)...);
        head_=slot.position;
        slot.position=static_cast<std::uint32_t>(dense_.size());
        dense_.push_back(index);
        peak_=std::max(peak_,dense_.size());
        return {this,index,slot.generation};
    }
    T* get(Token token) noexcept {
        if (token.owner!=this || token.index>=slots_.size()) return nullptr;
        auto& slot=slots_[token.index];
        if (slot.generation!=token.generation || !slot.value) return nullptr;
        return &*slot.value;
    }
    bool release(Token token) noexcept {
        if (!get(token)) return false;
        remove_at(slots_[token.index].position);
        return true;
    }
    // Callbacks must not make structural changes in this pool.
    template<class F> void erase_if(F&& erase) {
        for (std::size_t i=0;i<dense_.size();) {
            if (erase(*slots_[dense_[i]].value)) remove_at(i);
            else ++i;
        }
    }
    template<class F> void each(F&& fn) const {
        for (auto i:dense_) fn(*slots_[i].value);
    }
    std::size_t size() const {return dense_.size();}
    std::size_t capacity() const {return slots_.size();}
    std::size_t peak() const {return peak_;}
    std::uint64_t dropped() const {return dropped_;}
private:
    void remove_at(std::size_t i) noexcept {
        const auto index=dense_[i];
        auto& slot=slots_[index];
        slot.value.reset();
        dense_[i]=dense_.back();
        slots_[dense_[i]].position=static_cast<std::uint32_t>(i);
        dense_.pop_back();
        // Retire an exhausted generation instead of revalidating old tokens.
        if (slot.generation!=none) {
            ++slot.generation;
            slot.position=head_;
            head_=index;
        }
    }
    std::vector<Slot> slots_;
    std::vector<std::uint32_t> dense_;
    std::size_t peak_{};
    std::uint64_t dropped_{};
    std::uint32_t head_{};
};
} // namespace sentinel
