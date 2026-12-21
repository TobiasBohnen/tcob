// Copyright (c) 2026 Tobias Bohnen
//
// This software is released under the MIT License.
// https://opensource.org/licenses/MIT

#pragma once
#include "tcob/tcob_config.hpp"

#include <array>
#include <cstddef>
#include <format>
#include <functional>

#include "tcob/core/AngleUnits.hpp"
#include "tcob/core/Common.hpp"
#include "tcob/core/Concepts.hpp"

namespace tcob {
////////////////////////////////////////////////////////////

template <Arithmetic T>
class [[nodiscard]] vec final {
public:
    using type = T;

    constexpr vec() = default;
    constexpr vec(T x, T y);

    template <typename U>
    explicit constexpr vec(vec<U> const& v);

    auto constexpr to_array [[nodiscard]] () const -> std::array<T, 2>;

    template <Arithmetic U = T>
    auto constexpr dot(vec<U> const& v) const -> f64;
    template <Arithmetic U = T>
    auto constexpr cross(vec<U> const& v) const -> f64;

    auto length() const -> f64;
    auto constexpr length_squared() const -> f64;

    auto constexpr as_perpendicular() const -> vec;
    auto as_normalized() const -> vec<f64>;

    template <Arithmetic U = T>
    auto constexpr equals(vec<U> const& other, T tol) const -> bool;

    static auto constexpr Lerp(vec const& from, vec const& to, f64 step) -> vec;
    static auto constexpr FromDirection(degree_d angle) -> vec;

    T X {0};
    T Y {0};

    static vec const Zero;
    static vec const One;

    static auto constexpr Members();
};

template <Arithmetic T>
vec<T> const vec<T>::Zero = {0, 0};

template <Arithmetic T>
vec<T> const vec<T>::One = {1, 1};

using vec_i = vec<i32>;
using vec_u = vec<u32>;
using vec_f = vec<f32>;
using vec_d = vec<f64>;

template <Arithmetic T, Arithmetic R>
auto constexpr operator+=(vec<T>& left, vec<R> const& right) -> vec<T>&;

template <Arithmetic T, Arithmetic R>
auto constexpr operator+(vec<T> const& left, vec<R> const& right) -> vec<T>;

template <Arithmetic T>
auto constexpr operator-(vec<T> const& right) -> vec<T>;

template <Arithmetic T, Arithmetic R>
auto constexpr operator-=(vec<T>& left, vec<R> const& right) -> vec<T>&;

template <Arithmetic T, Arithmetic R>
auto constexpr operator-(vec<T> const& left, vec<R> const& right) -> vec<T>;

template <Arithmetic T, Arithmetic R>
auto constexpr operator*(vec<T> const& left, vec<R> const& right) -> vec<T>;

template <Arithmetic T, Arithmetic R>
auto constexpr operator*(vec<T> const& left, R right) -> vec<T>;

template <Arithmetic T, Arithmetic R>
auto constexpr operator*(R left, vec<T> const& right) -> vec<T>;

template <Arithmetic T, Arithmetic R>
auto constexpr operator*=(vec<T>& left, R right) -> vec<T>&;

template <Arithmetic T, Arithmetic R>
auto constexpr operator*=(vec<T>& left, vec<R> const& right) -> vec<T>&;

template <Arithmetic T, Arithmetic R>
auto constexpr operator/(vec<T> const& left, vec<R> const& right) -> vec<T>;

template <Arithmetic T, Arithmetic R>
auto constexpr operator/(vec<T> const& left, R right) -> vec<T>;

template <Arithmetic T, Arithmetic R>
auto constexpr operator/=(vec<T>& left, R right) -> vec<T>&;

template <Arithmetic T, Arithmetic R>
auto constexpr operator/=(vec<T>& left, vec<R> const& right) -> vec<T>&;

template <Arithmetic T, Arithmetic R>
auto constexpr operator==(vec<T> const& left, vec<R> const& right) -> bool;

}

#include "Vector.inl"

template <tcob::Arithmetic T>
struct std::formatter<tcob::vec<T>> {
    auto constexpr parse(format_parse_context& ctx) { return ctx.begin(); }
    auto format(tcob::vec<T> val, format_context& ctx) const { return format_to(ctx.out(), "(x:{},y:{})", val.X, val.Y); }
};

template <tcob::Arithmetic T>
struct std::hash<tcob::vec<T>> {
    auto operator()(tcob::vec<T> const& s) const -> std::size_t
    {
        std::size_t const h1 {std::hash<T> {}(s.X)};
        std::size_t const h2 {std::hash<T> {}(s.Y)};
        return tcob::helper::hash_combine(h1, h2);
    }
};
