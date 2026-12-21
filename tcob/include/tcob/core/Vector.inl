// Copyright (c) 2026 Tobias Bohnen
//
// This software is released under the MIT License.
// https://opensource.org/licenses/MIT

#pragma once
#include "Vector.hpp"

#include <array>
#include <cmath>
#include <tuple>

#include "tcob/core/AngleUnits.hpp"
#include "tcob/core/Serialization.hpp"

namespace tcob {

template <Arithmetic T>
constexpr vec<T>::vec(T x, T y)
    : X {x}
    , Y {y}
{
}

template <Arithmetic T>
template <typename U>
constexpr vec<T>::vec(vec<U> const& v)
    : X {static_cast<T>(v.X)}
    , Y {static_cast<T>(v.Y)}
{
}

template <Arithmetic T>
auto constexpr vec<T>::to_array [[nodiscard]] () const -> std::array<T, 2>
{
    return {X, Y};
}

template <Arithmetic T>
template <Arithmetic U>
auto constexpr vec<T>::dot(vec<U> const& v) const -> f64
{
    return (static_cast<f64>(X) * static_cast<f64>(v.X)) + (static_cast<f64>(Y) * static_cast<f64>(v.Y));
}

template <Arithmetic T>
template <Arithmetic U>
auto constexpr vec<T>::cross(vec<U> const& v) const -> f64
{
    return (static_cast<f64>(X) * static_cast<f64>(v.Y)) - (static_cast<f64>(Y) * static_cast<f64>(v.X));
}

template <Arithmetic T>
auto constexpr vec<T>::length_squared() const -> f64
{
    return dot(*this);
}

template <Arithmetic T>
inline auto vec<T>::length() const -> f64
{
    return std::sqrt(length_squared());
}

template <Arithmetic T>
auto constexpr vec<T>::as_perpendicular() const -> vec<T>
{
    return {-Y, X};
}

template <Arithmetic T>
inline auto vec<T>::as_normalized() const -> vec<f64>
{
    auto const l {static_cast<f64>(length())};
    if (l != 0) { return {static_cast<f64>(X) / l, static_cast<f64>(Y) / l}; }

    return {static_cast<f64>(X), static_cast<f64>(Y)};
}

template <Arithmetic T>
template <Arithmetic U>
auto constexpr vec<T>::equals(vec<U> const& other, T tol) const -> bool
{
    f32 const dx {static_cast<f32>(other.X) - static_cast<f32>(X)};
    f32 const dy {static_cast<f32>(other.Y) - static_cast<f32>(Y)};
    return (dx * dx) + (dy * dy) <= tol * tol;
}

template <Arithmetic T>
auto constexpr vec<T>::Lerp(vec const& from, vec const& to, f64 step) -> vec<T>
{
    T const x {helper::lerp(from.X, to.X, step)};
    T const y {helper::lerp(from.Y, to.Y, step)};
    return {x, y};
}

template <Arithmetic T>
auto constexpr vec<T>::FromDirection(degree_d angle) -> vec<T>
{
    radian_d const rad {angle - degree_d {90}};
    return vec {vec_d {rad.cos(), rad.sin()}.as_normalized()};
}

template <Arithmetic T, Arithmetic R>
auto constexpr operator+=(vec<T>& left, vec<R> const& right) -> vec<T>&
{
    left.X += static_cast<T>(right.X);
    left.Y += static_cast<T>(right.Y);

    return left;
}

template <Arithmetic T, Arithmetic R>
auto constexpr operator+(vec<T> const& left, vec<R> const& right) -> vec<T>
{
    return {left.X + static_cast<T>(right.X), left.Y + static_cast<T>(right.Y)};
}

template <Arithmetic T>
auto constexpr operator-(vec<T> const& right) -> vec<T>
{
    return vec<T> {-right.X, -right.Y};
}

template <Arithmetic T, Arithmetic R>
auto constexpr operator-=(vec<T>& left, vec<R> const& right) -> vec<T>&
{
    left.X -= static_cast<T>(right.X);
    left.Y -= static_cast<T>(right.Y);

    return left;
}

template <Arithmetic T, Arithmetic R>
auto constexpr operator-(vec<T> const& left, vec<R> const& right) -> vec<T>
{
    return {left.X - static_cast<T>(right.X), left.Y - static_cast<T>(right.Y)};
}

template <Arithmetic T, Arithmetic R>
auto constexpr operator*(vec<T> const& left, vec<R> const& right) -> vec<T>
{
    return {left.X * static_cast<T>(right.X), left.Y * static_cast<T>(right.Y)};
}

template <Arithmetic T, Arithmetic R>
auto constexpr operator*(vec<T> const& left, R right) -> vec<T>
{
    return {left.X * static_cast<T>(right), left.Y * static_cast<T>(right)};
}

template <Arithmetic T, Arithmetic R>
auto constexpr operator*(R left, vec<T> const& right) -> vec<T>
{
    return right * left;
}

template <Arithmetic T, Arithmetic R>
auto constexpr operator*=(vec<T>& left, R right) -> vec<T>&
{
    left.X *= static_cast<T>(right);
    left.Y *= static_cast<T>(right);

    return left;
}

template <Arithmetic T, Arithmetic R>
auto constexpr operator*=(vec<T>& left, vec<R> const& right) -> vec<T>&
{
    left.X *= static_cast<T>(right.X);
    left.Y *= static_cast<T>(right.Y);

    return left;
}

template <Arithmetic T, Arithmetic R>
auto constexpr operator/(vec<T> const& left, vec<R> const& right) -> vec<T>
{
    return {left.X / static_cast<T>(right.X), left.Y / static_cast<T>(right.Y)};
}

template <Arithmetic T, Arithmetic R>
auto constexpr operator/(vec<T> const& left, R right) -> vec<T>
{
    return {left.X / static_cast<T>(right), left.Y / static_cast<T>(right)};
}

template <Arithmetic T, Arithmetic R>
auto constexpr operator/=(vec<T>& left, R right) -> vec<T>&
{
    left.X /= static_cast<T>(right);
    left.Y /= static_cast<T>(right);

    return left;
}

template <Arithmetic T, Arithmetic R>
auto constexpr operator/=(vec<T>& left, vec<R> const& right) -> vec<T>&
{
    left.X /= static_cast<T>(right.X);
    left.Y /= static_cast<T>(right.Y);

    return left;
}

template <Arithmetic T, Arithmetic R>
auto constexpr operator==(vec<T> const& left, vec<R> const& right) -> bool
{
    return (left.X == right.X) && (left.Y == right.Y);
}

template <Arithmetic T>
auto constexpr vec<T>::Members()
{
    return std::tuple {
        member<&vec<T>::X> {"x", "left"},
        member<&vec<T>::Y> {"y", "top"}};
}

}
