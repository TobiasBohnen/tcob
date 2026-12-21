// Copyright (c) 2026 Tobias Bohnen
//
// This software is released under the MIT License.
// https://opensource.org/licenses/MIT

#pragma once
#include "tcob/tcob_config.hpp"

#include <utility>

#include "tcob/core/AngleUnits.hpp"
#include "tcob/core/Point.hpp"
#include "tcob/core/Property.hpp"
#include "tcob/core/Size.hpp"
#include "tcob/core/Transform.hpp"
#include "tcob/core/Vector.hpp"

namespace tcob::gfx {
////////////////////////////////////////////////////////////

//!@brief base class for transformable objects
class TCOB_API transformable {
public:
    transformable();
    virtual ~transformable() = default;

    prop<vec_f>                         Translation;
    prop<degree_f>                      Rotation;
    prop<size_f>                        Scale;
    prop<std::pair<degree_f, degree_f>> Skew;

    auto get_transform() const -> transform const&;

    void translate_by(vec_f offset);
    void rotate_by(degree_f angle);
    void scale_by(size_f factor);
    void skew_by(std::pair<degree_f, degree_f> factor);

    virtual void reset_transform();

protected:
    virtual auto pivot() const -> point_f = 0;
    virtual void on_transform_changed()   = 0;
    void         mark_transform_dirty();
    void         update_transform() const;

private:
    mutable class transform _transform {};
    mutable bool            _isDirty {true};
};

}
