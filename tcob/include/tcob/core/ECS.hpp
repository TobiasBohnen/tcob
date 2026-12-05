// Copyright (c) 2026 Tobias Bohnen
//
// This software is released under the MIT License.
// https://opensource.org/licenses/MIT

#pragma once
#include "tcob/tcob_config.hpp"

#include <array>
#include <cassert>
#include <functional>
#include <memory>
#include <utility>
#include <vector>

namespace tcob::ecs {

// entity = 20-bit index | 12-bit generation
using entity = u32;

constexpr u32    INDEX_BITS {20};
constexpr u32    INDEX_MASK {(1u << INDEX_BITS) - 1};
constexpr u32    GENERATION_MASK {(1u << (32 - INDEX_BITS)) - 1};
constexpr u32    NPOS {0xFFFFFFFFu};
constexpr entity NULL_ENTITY {0xFFFFFFFFu};

constexpr auto index_of(entity e) -> u32 { return e & INDEX_MASK; }
constexpr auto generation_of(entity e) -> u32 { return e >> INDEX_BITS; }
constexpr auto make_entity(u32 idx, u32 gen) -> entity { return (gen << INDEX_BITS) | idx; }

template <typename... Es>
struct exclude_t { };
template <typename... Es>
inline constexpr exclude_t<Es...> exclude {};

namespace detail {

    inline auto next_type_id() -> usize
    {
        static usize counter {0};
        return counter++;
    }

    template <typename T>
    auto type_id() -> usize
    {
        static usize const id {next_type_id()};
        return id;
    }

    class pool_base {
    public:
        virtual ~pool_base() = default;

        virtual void remove(u32 idx)                            = 0;
        virtual void clear()                                    = 0;
        virtual auto has(u32 idx) const -> bool                 = 0;
        virtual auto size() const -> usize                      = 0;
        virtual auto indices() const -> std::vector<u32> const& = 0;

        // A locked pool is being iterated: adding or removing components is a bug.
        void lock() { ++_locks; }
        void unlock() { --_locks; }

    protected:
        i32 _locks {0};
    };

    // Sparse set: sparse[entity index] -> position in dense arrays
    template <typename T>
    class component_pool final : public pool_base {
    public:
        template <typename... Args>
        auto emplace(u32 idx, Args&&... args) -> T&
        {
            assert(!has(idx) && "component already exists, use replace or emplace_or_replace");
            if (has(idx)) { return replace(idx, std::forward<Args>(args)...); }
            assert(_locks == 0 && "cannot add components of this type during each(), use defer()");
            if (idx >= _sparse.size()) { _sparse.resize(idx + 1, NPOS); }
            _sparse[idx] = static_cast<u32>(_dense.size());
            _dense.push_back(idx);
            _comps.push_back(T {std::forward<Args>(args)...});
            return _comps.back();
        }

        template <typename... Args>
        auto replace(u32 idx, Args&&... args) -> T&
        {
            assert(has(idx) && "component does not exist, use emplace or emplace_or_replace");
            T& c {_comps[_sparse[idx]]};
            c = T {std::forward<Args>(args)...};
            return c;
        }

        void remove(u32 idx) override
        {
            if (!has(idx)) { return; }
            assert(_locks == 0 && "cannot remove components of this type during each(), use defer()");
            u32 const pos {_sparse[idx]};
            u32 const last {_dense.back()};
            _dense[pos] = last;
            if (pos + 1 != _comps.size()) { _comps[pos] = std::move(_comps.back()); }
            _sparse[last] = pos;
            _sparse[idx]  = NPOS;
            _dense.pop_back();
            _comps.pop_back();
        }

        void clear() override
        {
            assert(_locks == 0 && "cannot clear during each(), use defer()");
            _sparse.clear();
            _dense.clear();
            _comps.clear();
        }

        auto has(u32 idx) const -> bool override
        {
            return idx < _sparse.size() && _sparse[idx] != NPOS;
        }

        auto get(u32 idx) -> T&
        {
            assert(has(idx));
            return _comps[_sparse[idx]];
        }

        auto get(u32 idx) const -> T const&
        {
            assert(has(idx));
            return _comps[_sparse[idx]];
        }

        auto try_get(u32 idx) -> T* { return has(idx) ? &_comps[_sparse[idx]] : nullptr; }
        auto try_get(u32 idx) const -> T const* { return has(idx) ? &_comps[_sparse[idx]] : nullptr; }

        auto size() const -> usize override { return _dense.size(); }
        auto indices() const -> std::vector<u32> const& override { return _dense; }

    private:
        std::vector<u32> _sparse;
        std::vector<u32> _dense;
        std::vector<T>   _comps;
    };

} // namespace detail

class registry {
public:
    auto create() -> entity
    {
        u32 idx {};
        if (!free_empty()) {
            idx = free_pop();
        } else {
            idx = static_cast<u32>(_generations.size());
            assert(idx < INDEX_MASK); // index_mask is reserved, it could produce null
            _generations.push_back(0);
        }
        return make_entity(idx, _generations[idx]);
    }

    auto alive(entity e) const -> bool
    {
        u32 const idx {index_of(e)};
        return e != NULL_ENTITY && idx < _generations.size() && _generations[idx] == generation_of(e);
    }

    auto entity_count() const -> usize { return _generations.size() - free_size(); }

    void destroy(entity e)
    {
        if (!alive(e)) { return; }
        u32 const idx {index_of(e)};
        for (auto& p : _pools) {
            if (p) { p->remove(idx); }
        }
        _generations[idx] = (_generations[idx] + 1) & GENERATION_MASK;
        free_push(idx);
    }

    void destroy_all()
    {
        assert(_depth == 0 && "cannot destroy all entities during each(), use defer()");
        for (auto& p : _pools) {
            if (p) { p->clear(); }
        }
        for (auto& g : _generations) { g = (g + 1) & GENERATION_MASK; }
        free_clear();
        for (usize i {0}; i < _generations.size(); ++i) {
            free_push(static_cast<u32>(i));
        }
        _deferred.clear();
        ++_epoch;
    }

    template <typename T, typename... Args>
    auto emplace(entity e, Args&&... args) -> T&
    {
        assert(alive(e));
        return pool<T>().emplace(index_of(e), std::forward<Args>(args)...);
    }

    template <typename T, typename... Args>
    auto replace(entity e, Args&&... args) -> T&
    {
        assert(alive(e));
        return pool<T>().replace(index_of(e), std::forward<Args>(args)...);
    }

    template <typename T, typename... Args>
    auto emplace_or_replace(entity e, Args&&... args) -> T&
    {
        assert(alive(e));
        auto&     p {pool<T>()};
        u32 const idx {index_of(e)};
        if (p.has(idx)) { return p.replace(idx, std::forward<Args>(args)...); }
        return p.emplace(idx, std::forward<Args>(args)...);
    }

    template <typename T, typename... Args>
    auto get_or_emplace(entity e, Args&&... args) -> T&
    {
        assert(alive(e));
        auto&     p {pool<T>()};
        u32 const idx {index_of(e)};
        if (T * c {p.try_get(idx)}) { return *c; }
        return p.emplace(idx, std::forward<Args>(args)...);
    }

    template <typename T>
    void remove(entity e)
    {
        if (alive(e)) {
            if (auto* p {try_pool<T>()}) { p->remove(index_of(e)); }
        }
    }

    template <typename T>
    auto has(entity e) const -> bool
    {
        auto const* p {try_pool<T>()};
        return p && alive(e) && p->has(index_of(e));
    }

    template <typename T>
    auto get(entity e) const -> T&
    {
        assert(alive(e));
        auto* p {try_pool<T>()};
        assert(p && "component pool does not exist");
        return p->get(index_of(e));
    }

    template <typename T>
    auto try_get(entity e) const -> T*
    {
        if (!alive(e)) { return nullptr; }
        auto* p {try_pool<T>()};
        return p ? p->try_get(index_of(e)) : nullptr;
    }

    template <typename T>
    auto component_count() const -> usize
    {
        auto const* p {try_pool<T>()};
        return p ? p->size() : 0;
    }

    template <typename T>
    void clear_components()
    {
        if (auto* p {try_pool<T>()}) { p->clear(); }
    }

    template <typename... Ts, typename... Es, typename F>
    void each(exclude_t<Es...>, F f)
    {
        static_assert(sizeof...(Ts) > 0, "each needs at least one component type");

        std::array<detail::pool_base*, sizeof...(Ts)> req_pools {try_pool<Ts>()...};
        detail::pool_base*                            base {nullptr};
        for (auto* p : req_pools) {
            if (!p || p->size() == 0) { return; }
            if (!base || p->size() < base->size()) { base = p; }
        }

        std::array<detail::pool_base*, sizeof...(Es)> exc_pools {try_pool<Es>()...};

        iteration_scope<sizeof...(Ts)> scope {*this, req_pools};

        each_impl<Ts...>(*base, req_pools, exc_pools, std::move(f), std::index_sequence_for<Ts...> {});
    }

    template <typename... Ts, typename F>
    void each(F f)
    {
        each<Ts...>(exclude<>, std::move(f));
    }

    template <typename F>
    void defer(F&& f)
    {
        if (_depth == 0) {
            f(*this);
        } else {
            _deferred.emplace_back(std::forward<F>(f));
        }
    }

    template <typename T, typename... Args>
    auto ctx_emplace(Args&&... args) -> T&
    {
        usize const id {detail::type_id<T>()};
        if (id >= _ctx.size()) { _ctx.resize(id + 1); }
        std::shared_ptr<T> p {new T {std::forward<Args>(args)...}};
        T&                 ref {*p};
        _ctx[id] = std::move(p);
        return ref;
    }

    template <typename T>
    auto ctx_get() const -> T&
    {
        T* p {ctx_try_get<T>()};
        assert(p && "context variable does not exist");
        return *p;
    }

    template <typename T>
    auto ctx_try_get() const -> T*
    {
        usize const id {detail::type_id<T>()};
        return id < _ctx.size() ? static_cast<T*>(_ctx[id].get()) : nullptr;
    }

    template <typename T>
    auto ctx_has() const -> bool
    {
        return ctx_try_get<T>() != nullptr;
    }

    template <typename T>
    void ctx_erase()
    {
        usize const id {detail::type_id<T>()};
        if (id < _ctx.size()) { _ctx[id].reset(); }
    }

private:
    template <typename... Ts, usize... Is, usize NReq, usize NExc, typename F>
    void each_impl(detail::pool_base& base, std::array<detail::pool_base*, NReq> const& req_pools, std::array<detail::pool_base*, NExc> const& exc_pools, F f, std::index_sequence<Is...>)
    {
        std::vector<u32> const& idxs {base.indices()};
        for (usize i {0}; i < idxs.size(); ++i) {
            u32 const idx {idxs[i]};
            bool      has_all {true};
            for (auto* p : req_pools) {
                if (!p->has(idx)) {
                    has_all = false;
                    break;
                }
            }
            if (!has_all) { continue; }

            bool hasAnyExcluded {false};
            for (auto* ep : exc_pools) {
                if (ep && ep->has(idx)) {
                    hasAnyExcluded = true;
                    break;
                }
            }
            if (hasAnyExcluded) { continue; }

            f(
                make_entity(idx, _generations[idx]),
                static_cast<detail::component_pool<Ts>*>(req_pools[Is])->get(idx)...);
        }
    }

    template <usize N>
    struct iteration_scope {
        registry&                         reg;
        std::array<detail::pool_base*, N> pools;

        iteration_scope(registry& r, std::array<detail::pool_base*, N> p)
            : reg {r}
            , pools {p}
        {
            ++reg._depth;
            for (auto* x : pools) { x->lock(); }
        }

        ~iteration_scope()
        {
            for (auto* x : pools) { x->unlock(); }
            if (--reg._depth == 0) { reg.flush(); }
        }
    };

    void flush()
    {
        if (_deferred.empty()) { return; }
        auto cmds {std::move(_deferred)};
        _deferred.clear();
        u32 const epoch {_epoch};
        for (auto& c : cmds) {
            if (_epoch != epoch) { break; } // destroy_all() cancels the remaining commands
            c(*this);
        }
    }

    auto free_empty() const -> bool { return _freeCount == 0; }
    auto free_size() const -> usize { return _freeCount; }

    void free_clear()
    {
        _freeHead  = 0;
        _freeCount = 0;
    }

    void free_push(u32 idx)
    {
        if (_freeCount == _free.size()) {
            usize const      new_cap {_free.empty() ? 64 : _free.size() * 2};
            std::vector<u32> next(new_cap);
            for (usize i {0}; i < _freeCount; ++i) {
                next[i] = _free[(_freeHead + i) % _free.size()];
            }
            _free     = std::move(next);
            _freeHead = 0;
        }
        usize const tail {(_freeHead + _freeCount) % _free.size()};
        _free[tail] = idx;
        ++_freeCount;
    }

    auto free_pop() -> u32
    {
        assert(_freeCount > 0);
        u32 const idx {_free[_freeHead]};
        _freeHead = (_freeHead + 1) % _free.size();
        --_freeCount;
        return idx;
    }

    template <typename T>
    auto try_pool() const -> detail::component_pool<T>*
    {
        usize const id {detail::type_id<T>()};
        if (id >= _pools.size() || !_pools[id]) { return nullptr; }
        return static_cast<detail::component_pool<T>*>(_pools[id].get());
    }

    template <typename T>
    auto pool() -> detail::component_pool<T>&
    {
        usize const id {detail::type_id<T>()};
        if (id >= _pools.size()) { _pools.resize(id + 1); }
        if (!_pools[id]) { _pools[id] = std::make_unique<detail::component_pool<T>>(); }
        return static_cast<detail::component_pool<T>&>(*_pools[id]);
    }

    std::vector<u32>                                _generations;
    std::vector<u32>                                _free;
    usize                                           _freeHead {0};
    usize                                           _freeCount {0};
    std::vector<std::unique_ptr<detail::pool_base>> _pools;
    std::vector<std::shared_ptr<void>>              _ctx;
    std::vector<std::function<void(registry&)>>     _deferred;
    u32                                             _epoch {0};
    i32                                             _depth {0};
};

} // namespace tcob::ecs
