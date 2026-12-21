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
#include <type_traits>

#include "tcob/core/AngleUnits.hpp"
#include "tcob/core/Common.hpp"
#include "tcob/core/Concepts.hpp"
#include "tcob/core/Point.hpp"
#include "tcob/core/Size.hpp"
#include "tcob/core/Vector.hpp"

namespace tcob {
////////////////////////////////////////////////////////////

template <Arithmetic T>
class [[nodiscard]] rect final {
    using center_type = std::conditional_t<std::is_same_v<T, f64>, f64, f32>;

public:
    using type = T;

    constexpr rect() = default;
    constexpr rect(point<T> p, size<T> s);
    constexpr rect(T left, T top, T width, T height);

    template <Arithmetic U>
    explicit constexpr rect(rect<U> const& p);

    auto constexpr to_array [[nodiscard]] () const -> std::array<T, 4>;

    auto constexpr left() const -> T;
    auto constexpr top() const -> T;
    auto constexpr top_left() const -> point<T>;
    auto constexpr top_right() const -> point<T>;
    auto constexpr bottom() const -> T;
    auto constexpr right() const -> T;
    auto constexpr bottom_left() const -> point<T>;
    auto constexpr bottom_right() const -> point<T>;

    auto constexpr width() const -> T;
    auto constexpr height() const -> T;

    auto constexpr center() const -> point<center_type>;
    auto constexpr local_center() const -> point<center_type>;

    template <Arithmetic U>
    void constexpr move_by(vec<U> const& offset);
    template <Arithmetic U>
    void constexpr resize_by(size<U> const& size);

    template <Arithmetic U>
    auto constexpr contains [[nodiscard]] (point<U> const& other, bool includeEdges = false) const -> bool;
    template <Arithmetic U>
    auto constexpr contains [[nodiscard]] (rect<U> const& other, bool includeEdges = false) const -> bool;
    template <Arithmetic U>
    auto constexpr intersects [[nodiscard]] (rect<U> const& other, bool includeEdges = false) const -> bool;

    template <Arithmetic U = T>
    auto constexpr equals(rect<U> const& other, f32 tol) const -> bool;

    auto constexpr find_edge(degree_f angle) const -> point_f;

    auto constexpr as_centered_at(point<T> const& center) const -> rect;
    auto constexpr as_intersection_with(rect const& other) const -> rect;
    auto constexpr as_union_with(rect const& other) const -> rect;
    auto constexpr as_inset_by(point<T> const& inset) const -> rect;

    static auto constexpr FromLTRB(T left, T top, T right, T bottom) -> rect;

    static auto constexpr Lerp(rect const& from, rect const& to, f64 step) -> rect;

    point<T> Position;
    size<T>  Size;

    static rect<T> const Zero;

    static auto constexpr Members();
};

using rect_i = rect<i32>;
using rect_u = rect<u32>;
using rect_f = rect<f32>;
using rect_d = rect<f64>;

template <Arithmetic T>
rect<T> const rect<T>::Zero = {0, 0, 0, 0};

template <Arithmetic T, Arithmetic R>
auto constexpr operator*(rect<T> const& left, R right) -> rect<T>;

template <Arithmetic T, Arithmetic R>
auto constexpr operator*(R left, rect<T> const& right) -> rect<T>;

template <Arithmetic T, Arithmetic R>
auto constexpr operator*=(rect<T>& left, R right) -> rect<T>&;

template <Arithmetic T, Arithmetic R>
auto constexpr operator/(rect<T> const& left, R right) -> rect<T>;

template <Arithmetic T, Arithmetic R>
auto constexpr operator/=(rect<T>& left, R right) -> rect<T>&;

template <Arithmetic T, Arithmetic R>
auto constexpr operator==(rect<T> const& left, rect<R> const& right) -> bool;

}

#include "Rect.inl"

template <tcob::Arithmetic T>
struct std::formatter<tcob::rect<T>> {
    auto constexpr parse(format_parse_context& ctx) { return ctx.begin(); }
    auto format(tcob::rect<T> const& val, format_context& ctx) const { return format_to(ctx.out(), "(x:{},y:{},w:{},h:{})", val.left(), val.top(), val.width(), val.height()); }
};

template <tcob::Arithmetic T>
struct std::hash<tcob::rect<T>> {
    auto operator()(tcob::rect<T> const& r) const noexcept -> std::size_t
    {
        std::size_t const h1 {std::hash<tcob::point<T>> {}(r.Position)};
        std::size_t const h2 {std::hash<tcob::size<T>> {}(r.Size)};
        return tcob::helper::hash_combine(h1, h2);
    }
};
