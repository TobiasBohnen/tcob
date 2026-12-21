// Copyright (c) 2026 Tobias Bohnen
//
// This software is released under the MIT License.
// https://opensource.org/licenses/MIT

#pragma once
#include "Rect.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <tuple>
#include <utility>

#include "tcob/core/AngleUnits.hpp"
#include "tcob/core/Point.hpp"
#include "tcob/core/Serialization.hpp"
#include "tcob/core/Size.hpp"
#include "tcob/core/Vector.hpp"

namespace tcob {

template <Arithmetic T>
constexpr rect<T>::rect(point<T> p, size<T> s)
    : Position {p}
    , Size(s)
{
}

template <Arithmetic T>
constexpr rect<T>::rect(T left, T top, T width, T height)
    : rect {{left, top}, {width, height}}
{
}

template <Arithmetic T>
template <Arithmetic U>
constexpr rect<T>::rect(rect<U> const& p)
    : rect {static_cast<point<T>>(p.Position), static_cast<size<T>>(p.Size)}
{
}

template <Arithmetic T>
auto constexpr rect<T>::to_array [[nodiscard]] () const -> std::array<T, 4>
{
    return {Position.X, Position.Y, Size.Width, Size.Height};
}

template <Arithmetic T>
auto constexpr rect<T>::FromLTRB(T left, T top, T right, T bottom) -> rect
{
    return {left, top, right - left, bottom - top};
}

template <Arithmetic T>
auto constexpr rect<T>::find_edge(degree_f angle) const -> point_f
{
    point_f const c {center()};
    vec_f const   dir {vec_f::FromDirection(degree_d {angle})};
    f32 const     hw {Size.Width / 2.0f};
    f32 const     hh {Size.Height / 2.0f};

    // clip ray to rect half-extents
    f32 const tx {dir.X != 0 ? hw / std::abs(dir.X) : std::numeric_limits<f32>::max()};
    f32 const ty {dir.Y != 0 ? hh / std::abs(dir.Y) : std::numeric_limits<f32>::max()};
    f32 const t {std::min(tx, ty)};

    return {c.X + (dir.X * t), c.Y + (dir.Y * t)};
}

template <Arithmetic T>
auto constexpr rect<T>::as_centered_at(point<T> const& center) const -> rect
{
    T const halfW {Size.Width / T {2}};
    T const halfH {Size.Height / T {2}};
    return {{center.X - halfW, center.Y - halfH}, Size};
}

template <Arithmetic T>
auto constexpr rect<T>::as_intersection_with(rect const& other) const -> rect
{
    T const x1 {std::max(Position.X, other.Position.X)};
    T const y1 {std::max(Position.Y, other.Position.Y)};
    T const x2 {std::min(right(), other.right())};
    T const y2 {std::min(bottom(), other.bottom())};

    T const width {std::max(T {0}, x2 - x1)};
    T const height {std::max(T {0}, y2 - y1)};

    return {x1, y1, width, height};
}

template <Arithmetic T>
auto constexpr rect<T>::as_union_with(rect const& other) const -> rect
{
    T const x1 {std::min(Position.X, other.Position.X)};
    T const y1 {std::min(Position.Y, other.Position.Y)};
    T const x2 {std::max(right(), other.right())};
    T const y2 {std::max(bottom(), other.bottom())};

    return {x1, y1, x2 - x1, y2 - y1};
}

template <Arithmetic T>
auto constexpr rect<T>::as_inset_by(point<T> const& inset) const -> rect
{
    T const x {Position.X + inset.X};
    T const y {Position.Y + inset.Y};
    T const w {Size.Width - (inset.X * 2)};
    T const h {Size.Height - (inset.Y * 2)};

    return {x, y, w, h};
}

template <Arithmetic T>
auto constexpr rect<T>::Lerp(rect const& from, rect const& to, f64 step) -> rect
{
    auto const pos {point<T>::Lerp(from.Position, to.Position, step)};
    auto const siz {size<T>::Lerp(from.Size, to.Size, step)};
    return {pos, siz};
}

template <Arithmetic T>
auto constexpr rect<T>::left() const -> T
{
    return Position.X;
}

template <Arithmetic T>
auto constexpr rect<T>::top() const -> T
{
    return Position.Y;
}

template <Arithmetic T>
auto constexpr rect<T>::top_left() const -> point<T>
{
    return Position;
}

template <Arithmetic T>
auto constexpr rect<T>::top_right() const -> point<T>
{
    return {Position.X + Size.Width, Position.Y};
}

template <Arithmetic T>
auto constexpr rect<T>::bottom() const -> T
{
    return Position.Y + Size.Height;
}

template <Arithmetic T>
auto constexpr rect<T>::right() const -> T
{
    return Position.X + Size.Width;
}

template <Arithmetic T>
auto constexpr rect<T>::bottom_left() const -> point<T>
{
    return {Position.X, Position.Y + Size.Height};
}

template <Arithmetic T>
auto constexpr rect<T>::bottom_right() const -> point<T>
{
    return {Position.X + Size.Width, Position.Y + Size.Height};
}

template <Arithmetic T>
auto constexpr rect<T>::width() const -> T
{
    return Size.Width;
}

template <Arithmetic T>
auto constexpr rect<T>::height() const -> T
{
    return Size.Height;
}

template <Arithmetic T>
auto constexpr rect<T>::center() const -> point<center_type>
{
    return {static_cast<center_type>(Position.X) + (static_cast<center_type>(Size.Width) / 2), static_cast<center_type>(Position.Y) + (static_cast<center_type>(Size.Height) / 2)};
}

template <Arithmetic T>
auto constexpr rect<T>::local_center() const -> point<center_type>
{
    return {static_cast<center_type>(Size.Width) / 2, static_cast<center_type>(Size.Height) / 2};
}

template <Arithmetic T>
template <Arithmetic U>
void constexpr rect<T>::move_by(vec<U> const& offset)
{
    Position += offset;
}

template <Arithmetic T>
template <Arithmetic U>
void constexpr rect<T>::resize_by(size<U> const& size)
{
    Size += size;
}

template <Arithmetic T>
template <Arithmetic U>
auto constexpr rect<T>::contains(point<U> const& other, bool includeEdges) const -> bool
{
    std::pair<T, T> const minMaxX {std::minmax(Position.X, Position.X + Size.Width)};
    std::pair<T, T> const minMaxY {std::minmax(Position.Y, Position.Y + Size.Height)};

    T const px {static_cast<T>(other.X)};
    T const py {static_cast<T>(other.Y)};

    if (includeEdges) {
        return px >= minMaxX.first && px <= minMaxX.second && py >= minMaxY.first && py <= minMaxY.second;
    }
    return px >= minMaxX.first && px < minMaxX.second && py >= minMaxY.first && py < minMaxY.second;
}

template <Arithmetic T>
template <Arithmetic U>
auto constexpr rect<T>::contains(rect<U> const& other, bool includeEdges) const -> bool
{
    if (*this == other) { return true; }

    std::pair<T, T> const minMaxX {std::minmax(Position.X, Position.X + Size.Width)};
    std::pair<T, T> const minMaxY {std::minmax(Position.Y, Position.Y + Size.Height)};

    T const oLeft {static_cast<T>(other.Position.X)};
    T const oRight {static_cast<T>(other.Position.X + other.Size.Width)};
    T const oTop {static_cast<T>(other.Position.Y)};
    T const oBottom {static_cast<T>(other.Position.Y + other.Size.Height)};

    std::pair<T, T> const oMinMaxX {std::minmax(oLeft, oRight)};
    std::pair<T, T> const oMinMaxY {std::minmax(oTop, oBottom)};

    if (includeEdges) {
        return oMinMaxX.first >= minMaxX.first && oMinMaxX.second <= minMaxX.second && oMinMaxY.first >= minMaxY.first && oMinMaxY.second <= minMaxY.second;
    }
    return oMinMaxX.first >= minMaxX.first && oMinMaxX.second < minMaxX.second && oMinMaxY.first >= minMaxY.first && oMinMaxY.second < minMaxY.second;
}

template <Arithmetic T>
template <Arithmetic U>
auto constexpr rect<T>::intersects(rect<U> const& other, bool includeEdges) const -> bool
{
    std::pair<T, T> const r1MinMaxX {std::minmax(Position.X, static_cast<T>(Position.X + Size.Width))};
    std::pair<T, T> const r2MinMaxX {std::minmax(static_cast<T>(other.Position.X), static_cast<T>(other.Position.X + other.Size.Width))};

    if (includeEdges) {
        if (std::max(r1MinMaxX.first, r2MinMaxX.first) <= std::min(r1MinMaxX.second, r2MinMaxX.second)) {
            std::pair<T, T> const r1MinMaxY {std::minmax(Position.Y, static_cast<T>(Position.Y + Size.Height))};
            std::pair<T, T> const r2MinMaxY {std::minmax(static_cast<T>(other.Position.Y), static_cast<T>(other.Position.Y + other.Size.Height))};
            return std::max(r1MinMaxY.first, r2MinMaxY.first) <= std::min(r1MinMaxY.second, r2MinMaxY.second);
        }
    } else {
        if (std::max(r1MinMaxX.first, r2MinMaxX.first) < std::min(r1MinMaxX.second, r2MinMaxX.second)) {
            std::pair<T, T> const r1MinMaxY {std::minmax(Position.Y, static_cast<T>(Position.Y + Size.Height))};
            std::pair<T, T> const r2MinMaxY {std::minmax(static_cast<T>(other.Position.Y), static_cast<T>(other.Position.Y + other.Size.Height))};
            return std::max(r1MinMaxY.first, r2MinMaxY.first) < std::min(r1MinMaxY.second, r2MinMaxY.second);
        }
    }

    return false;
}

template <Arithmetic T>
template <Arithmetic U>
auto constexpr rect<T>::equals(rect<U> const& other, f32 tol) const -> bool
{
    return Position.equals(other.Position, tol)
        && Size.equals(other.Size, tol);
}

template <Arithmetic T, Arithmetic R>
auto constexpr operator*(rect<T> const& left, R right) -> rect<T>
{
    return {left.Position.X * static_cast<T>(right), left.Position.Y * static_cast<T>(right),
            left.Size.Width * static_cast<T>(right), left.Size.Height * static_cast<T>(right)};
}

template <Arithmetic T, Arithmetic R>
auto constexpr operator*(R left, rect<T> const& right) -> rect<T>
{
    return right * left;
}

template <Arithmetic T, Arithmetic R>
auto constexpr operator*=(rect<T>& left, R right) -> rect<T>&
{
    left.Position *= static_cast<T>(right);
    left.Size *= static_cast<T>(right);

    return left;
}

template <Arithmetic T, Arithmetic R>
auto constexpr operator/(rect<T> const& left, R right) -> rect<T>
{
    return {left.Position.X / static_cast<T>(right), left.Position.Y / static_cast<T>(right),
            left.Size.Width / static_cast<T>(right), left.Size.Height / static_cast<T>(right)};
}

template <Arithmetic T, Arithmetic R>
auto constexpr operator/=(rect<T>& left, R right) -> rect<T>&
{
    left.Position /= static_cast<T>(right);
    left.Size /= static_cast<T>(right);

    return left;
}

template <Arithmetic T, Arithmetic R>
auto constexpr operator==(rect<T> const& left, rect<R> const& right) -> bool
{
    return (left.Position == right.Position) && (left.Size == right.Size);
}

template <Arithmetic T>
auto constexpr rect<T>::Members()
{
    return std::tuple {
        member_fn<[](rect<T> const& rect) { return rect.left(); }, [](rect<T>& rect, T const& val) { rect.Position.X = val; }> {"x", "left"},
        member_fn<[](rect<T> const& rect) { return rect.top(); }, [](rect<T>& rect, T const& val) { rect.Position.Y = val; }> {"y", "top"},
        member_fn<[](rect<T> const& rect) { return rect.width(); }, [](rect<T>& rect, T const& val) { rect.Size.Width = val; }> {"width", "w"},
        member_fn<[](rect<T> const& rect) { return rect.height(); }, [](rect<T>& rect, T const& val) { rect.Size.Height = val; }> {"height", "h"},
    };
}

}
