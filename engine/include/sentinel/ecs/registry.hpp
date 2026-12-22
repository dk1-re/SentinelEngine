#pragma once

#include "sentinel/ecs/entity.hpp"
#include "sentinel/core/job_pool.hpp"

#include <algorithm>
#include <array>
#include <concepts>
#include <functional>
#include <memory>
#include <stdexcept>
#include <typeindex>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <vector>

namespace sentinel {

namespace detail {

struct PoolBase {
    std::vector<Entity> owners;
    std::vector<std::uint32_t> sparse;
    virtual ~PoolBase() = default;

    [[nodiscard]] bool contains(Entity e) const noexcept {
        return e.index < sparse.size() && sparse[e.index] != Entity::invalid
            && owners[sparse[e.index]] == e;
    }

    virtual void erase(Entity e) noexcept = 0;
};

template<class T>
concept Component = std::same_as<T, std::remove_cvref_t<T>> &&
    std::is_nothrow_move_constructible_v<T> && std::is_nothrow_move_assignable_v<T> &&
    std::is_nothrow_destructible_v<T> && !std::same_as<T, bool>;

template<Component T>
struct Pool final : PoolBase {
    std::vector<T> data;

    template<class... Args>
    T& emplace(Entity e, Args&&... args) {
        if (contains(e)) throw std::logic_error("duplicate component");
        if (e.index >= sparse.size()) {
            sparse.resize(static_cast<std::size_t>(e.index) + 1, Entity::invalid);
        }
        owners.push_back(e);
        try {
            data.emplace_back(std::forward<Args>(args)...);
        } catch (...) {
            owners.pop_back();
            throw;
        }
        sparse[e.index] = static_cast<std::uint32_t>(data.size() - 1);
        return data.back();
    }

    void erase(Entity e) noexcept override {
        if (!contains(e)) return;
        const auto pos = sparse[e.index];
        if (pos + 1 != owners.size()) {
            data[pos] = std::move(data.back());
            owners[pos] = owners.back();
            sparse[owners[pos].index] = pos;
        }
        data.pop_back();
        owners.pop_back();
        sparse[e.index] = Entity::invalid;
    }
};

} // namespace detail

// All structural operations run on the simulation thread. References are
// borrowed until the next structural change in that component's pool.
class Registry {
public:
    Registry();
    Registry(const Registry&) = delete;
    Registry& operator=(const Registry&) = delete;

    [[nodiscard]] Entity create();
    bool destroy(Entity e);
    [[nodiscard]] bool alive(Entity e) const noexcept;
    [[nodiscard]] std::size_t size() const noexcept { return live_; }

    template<detail::Component T, class... Args>
    T& emplace(Entity e, Args&&... args) {
        check_writable();
        if (!alive(e)) throw std::invalid_argument("inactive entity");
        auto* pool = find<T>();
        if (!pool) {
            auto fresh = std::make_unique<detail::Pool<T>>();
            pool = fresh.get();
            pools_.emplace(typeid(T), std::move(fresh));
        }
        return pool->emplace(e, std::forward<Args>(args)...);
    }

    template<detail::Component T>
    bool remove(Entity e) {
        check_writable();
        auto* pool = find<T>();
        if (!pool || !pool->contains(e)) return false;
        pool->erase(e);
        return true;
    }

    template<detail::Component T>
    [[nodiscard]] std::size_t count() const noexcept {
        const auto* pool = find<T>();
        return pool ? pool->owners.size() : 0;
    }

    template<detail::Component T>
    [[nodiscard]] const T* try_get(Entity e) const noexcept {
        const auto* pool = find<T>();
        return pool && pool->contains(e) ? &pool->data[pool->sparse[e.index]] : nullptr;
    }

    template<detail::Component T>
    [[nodiscard]] T* try_get(Entity e) noexcept {
        return const_cast<T*>(std::as_const(*this).try_get<T>(e));
    }

    template<detail::Component T>
    [[nodiscard]] bool has(Entity e) const noexcept { return try_get<T>(e) != nullptr; }

    template<detail::Component T>
    [[nodiscard]] const T& get(Entity e) const {
        if (const auto* value = try_get<T>(e)) return *value;
        throw std::out_of_range("component not found");
    }

    template<detail::Component T>
    [[nodiscard]] T& get(Entity e) {
        return const_cast<T&>(std::as_const(*this).get<T>(e));
    }

    template<detail::Component... Ts, class F>
    void each(F&& fn) {
        visit(std::forward<F>(fn), find<Ts>()...);
    }

    template<detail::Component... Ts, class F>
    void each(F&& fn) const {
        visit(std::forward<F>(fn), find<Ts>()...);
    }

    // Resolve pools on the owner thread. Jobs are allowed to write only their
    // own rows. The callback and any other shared data must be thread-safe.
    template<detail::Component... Ts, class F>
    void parallel_each(JobPool& jobs, std::size_t grain, F&& fn) {
        check_writable();
        if (!grain) throw std::invalid_argument("zero grain");
        static_assert(sizeof...(Ts)>0);
        auto dispatch=[&](auto*... pools) {
            if (!(... && (pools!=nullptr))) return;
            const std::array<const detail::PoolBase*,sizeof...(Ts)> all{pools...};
            auto* driver=*std::min_element(all.begin(),all.end(),
                [](auto* a, auto* b){return a->owners.size()<b->owners.size();});
            struct Lock {
                Registry& owner;
                ~Lock(){owner.parallel_=false;--owner.depth_;}
            } lock{*this};
            ++depth_;
            parallel_=true;
            jobs.distribute(driver->owners.size(),grain,[&](std::size_t begin,std::size_t end){
                for (std::size_t i=begin;i<end;++i) {
                    const auto e=driver->owners[i];
                    if ((... && pools->contains(e)))
                        std::invoke(fn,e,pools->data[pools->sparse[e.index]]...);
                }
            });
        };
        dispatch(find<Ts>()...);
    }

private:
    struct Slot {
        std::uint32_t generation{1};
        std::uint32_t next{Entity::invalid};
        bool used{};
    };

    template<detail::Component T>
    const detail::Pool<T>* find() const noexcept {
        const auto it = pools_.find(typeid(T));
        return it == pools_.end() ? nullptr : static_cast<const detail::Pool<T>*>(it->second.get());
    }

    template<detail::Component T>
    detail::Pool<T>* find() noexcept {
        return const_cast<detail::Pool<T>*>(std::as_const(*this).find<T>());
    }

    template<class F, class... Pools>
    void visit(F&& fn, Pools*... pools) const {
        if (parallel_) throw std::logic_error("nested query during parallel join");
        static_assert(sizeof...(pools) > 0, "query at least one component");
        if (!(... && (pools != nullptr))) return;
        // Resolve each type once, then drive the join from the sparsest pool.
        const std::array<const detail::PoolBase*, sizeof...(pools)> candidates{pools...};
        const auto* driver = *std::min_element(candidates.begin(), candidates.end(),
            [](auto* a, auto* b) { return a->owners.size() < b->owners.size(); });
        struct Guard {
            std::size_t& depth;
            ~Guard() { --depth; }
        } guard{depth_};
        ++depth_;
        for (const Entity e : driver->owners) {
            if ((... && pools->contains(e))) {
                std::invoke(fn, e, pools->data[pools->sparse[e.index]]...);
            }
        }
    }

    void check_writable() const;
    const std::uint64_t id_;
    std::vector<Slot> slots_;
    std::unordered_map<std::type_index, std::unique_ptr<detail::PoolBase>> pools_;
    std::uint32_t free_{Entity::invalid};
    std::size_t live_{};
    mutable std::size_t depth_{};
    bool parallel_{};
};

} // namespace sentinel
