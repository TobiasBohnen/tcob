// Copyright (c) 2026 Tobias Bohnen
//
// This software is released under the MIT License.
// https://opensource.org/licenses/MIT

#pragma once
#include "tcob/tcob_config.hpp"

#include <utility>

#include "tcob/core/AngleUnits.hpp"
#include "tcob/core/Point.hpp"
#include "tcob/core/Size.hpp"
#include "tcob/core/Vector.hpp"

namespace tcob {
////////////////////////////////////////////////////////////

class [[nodiscard]] TCOB_API transform final {
public:
    constexpr transform();

    mat3 Matrix {};

    auto constexpr as_matrix4 [[nodiscard]] () const -> mat4;

    auto constexpr as_inverted() const -> transform;

    void constexpr to_identity();

    void constexpr translate(point_f offset);
    void constexpr translate(vec_f offset);

    void rotate(radian_f angle);
    void rotate_at(radian_f angle, point_f center);

    void constexpr scale(size_f factors);
    void constexpr scale_at(size_f factors, point_f center);

    void skew(std::pair<radian_f, radian_f> skew);
    void skew_at(std::pair<radian_f, radian_f> skew, point_f center);

    void constexpr combine(transform const& xform);

    auto constexpr transform_point(point_f point) const -> point_f;

    static constexpr auto FromRows(f32 a00, f32 a01, f32 a02,
                                   f32 a10, f32 a11, f32 a12,
                                   f32 a20, f32 a21, f32 a22) -> transform;

    static transform const Identity;

private:
    constexpr transform(f32 a00, f32 a01, f32 a02,
                        f32 a10, f32 a11, f32 a12,
                        f32 a20, f32 a21, f32 a22);
};

auto constexpr operator==(transform const& left, transform const& right) -> bool;

auto constexpr operator*(transform const& left, point_f right) -> point_f;

auto constexpr operator*(transform const& left, transform const& right) -> transform;

auto constexpr operator*=(transform& left, transform const& right) -> transform&;

}

#include "Transform.inl"
