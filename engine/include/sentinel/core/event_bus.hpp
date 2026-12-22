#pragma once

#include "sentinel/core/batch_queue.hpp"

#include <algorithm>
#include <concepts>
#include <memory>
#include <typeindex>
#include <unordered_map>

namespace sentinel {

// The bus only has weak references. Dropping or moving over a Connection
// disconnects the listener without ever dereferencing a destroyed bus.
class Connection {
public:
    Connection() = default;
    Connection(Connection&&) noexcept = default;
    Connection& operator=(Connection&&) noexcept = default;
    void reset() noexcept { slot_.reset(); }

private:
    friend class EventBus;
    explicit Connection(std::shared_ptr<void> slot) : slot_(std::move(slot)) {}
    std::shared_ptr<void> slot_;
};

class EventBus {
    struct ChannelBase {
        virtual ~ChannelBase() = default;
    };

    template<class E>
    struct Channel final : ChannelBase {
        using Callback = std::function<void(const E&)>;
        std::vector<std::weak_ptr<Callback>> slots;

        void send(const E& event) {
            // A callback can add a listener or disconnect any later listener.
            // Retain no iterator across that call.
            const auto limit = slots.size();
            for (std::size_t i = 0; i < limit; ++i) {
                if (auto cb = slots[i].lock()) (*cb)(event);
            }
            std::erase_if(slots, [](const auto& slot) { return slot.expired(); });
        }
    };

public:
    EventBus() = default;
    EventBus(const EventBus&) = delete;
    EventBus& operator=(const EventBus&) = delete;

    template<class E, class F>
    [[nodiscard]] Connection subscribe(F&& fn) {
        static_assert(std::same_as<E, std::remove_cvref_t<E>>);
        auto listener = std::make_shared<typename Channel<E>::Callback>(std::forward<F>(fn));
        if (!*listener) throw std::invalid_argument("empty event handler");
        auto& channel = channels_[typeid(E)];
        if (!channel) channel = std::make_unique<Channel<E>>();
        auto& slots = static_cast<Channel<E>&>(*channel).slots;
        if (slots.size() == slots.capacity() && !sending_) {
            std::erase_if(slots, [](const auto& slot) { return slot.expired(); });
        }
        slots.emplace_back(listener);
        return Connection{std::move(listener)};
    }

    template<class E>
    void post(E event) {
        static_assert(std::same_as<E, std::remove_cvref_t<E>>);
        queue_.push([this, value = std::move(event)] {
            const auto it = channels_.find(typeid(E));
            if (it != channels_.end() && it->second) {
                static_cast<Channel<E>&>(*it->second).send(value);
            }
        });
    }

    std::size_t dispatch() {
        if (sending_) throw std::logic_error("recursive event dispatch");
        struct Guard {
            bool& flag;
            ~Guard() { flag = false; }
        } guard{sending_};
        sending_ = true;
        return queue_.drain();
    }

    void clear() noexcept { queue_.clear(); }
    [[nodiscard]] std::size_t pending() const noexcept { return queue_.size(); }

private:
    detail::BatchQueue<> queue_;
    std::unordered_map<std::type_index, std::unique_ptr<ChannelBase>> channels_;
    bool sending_{};
};

} // namespace sentinel
