// Copyright (c) 2026 Tobias Bohnen
//
// This software is released under the MIT License.
// https://opensource.org/licenses/MIT

#include "tcob/gfx/Transformable.hpp"

#include <utility>

#include "tcob/core/AngleUnits.hpp"
#include "tcob/core/Point.hpp"
#include "tcob/core/Size.hpp"
#include "tcob/core/Transform.hpp"
#include "tcob/core/Vector.hpp"

namespace tcob::gfx {

transformable::transformable()
{
    Translation.Changed.connect([this](auto const&) { mark_transform_dirty(); });
    Rotation.Changed.connect([this](auto const&) { mark_transform_dirty(); });
    Scale.Changed.connect([this](auto const&) { mark_transform_dirty(); });
    Scale(size_f::One);
    Skew.Changed.connect([this](auto const&) { mark_transform_dirty(); });
}

auto transformable::get_transform() const -> transform const&
{
    update_transform();
    return _transform;
}

void transformable::translate_by(vec_f offset)
{
    Translation = *Translation + offset;
}

void transformable::rotate_by(degree_f angle)
{
    Rotation += angle;
}

void transformable::scale_by(size_f factor)
{
    Scale *= factor;
}

void transformable::skew_by(std::pair<degree_f, degree_f> factor)
{
    Skew = {Skew->first + factor.first, Skew->second + factor.second};
}

void transformable::mark_transform_dirty()
{
    if (_isDirty) { return; }

    _isDirty = true;
    on_transform_changed();
}

void transformable::update_transform() const
{
    if (!_isDirty) { return; }
    _isDirty = false;

    point_f const p {pivot()};
    _transform.to_identity();

    if (Scale != size_f::One) { _transform.scale_at(Scale, p); }
    if (Rotation != degree_f {0}) { _transform.rotate_at(*Rotation, p); }
    if (Skew->first != 0 || Skew->second != 0) { _transform.skew_at(*Skew, p); }
    if (Translation != vec_f::Zero) { _transform.translate(Translation); }
}

void transformable::reset_transform()
{
    _transform.to_identity();
    Rotation    = degree_f {0};
    Scale       = size_f::One;
    Translation = vec_f::Zero;
    Skew        = {degree_f {0.0f}, degree_f {0.0f}};
    mark_transform_dirty();
}

}
