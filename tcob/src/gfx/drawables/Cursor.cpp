// Copyright (c) 2026 Tobias Bohnen
//
// This software is released under the MIT License.
// https://opensource.org/licenses/MIT

#include "tcob/gfx/drawables/Cursor.hpp"

#include "tcob/core/Logger.hpp"
#include "tcob/core/Point.hpp"
#include "tcob/core/Rect.hpp"
#include "tcob/core/ServiceLocator.hpp"
#include "tcob/core/Transform.hpp"
#include "tcob/core/Vector.hpp"
#include "tcob/core/input/Input.hpp"
#include "tcob/gfx/Geometry.hpp"
#include "tcob/gfx/Gfx.hpp"
#include "tcob/gfx/RenderTarget.hpp"

namespace tcob::gfx {

cursor::cursor()
    : Position {{this,
                 [](void*) -> point_i { return locate_service<input::system>().mouse().get_position(); },
                 [](void*, point_i const& value) { locate_service<input::system>().mouse().set_position(value); }}}
{
    ActiveMode.Changed.connect([this](string const& name) {
        if (!_modes.contains(name)) {
            logger::Error("cursor: missing mode {}", name);
            return;
        }

        _currentMode = _modes[name];

        auto const& tex {Material->first_pass().Texture};
        _size = tex->info().Size;
    });

    geometry::set_color(_quad, colors::White);
}

void cursor::add_mode(string const& name, vec_i hotspot)
{
    _modes[name] = {hotspot};
}

auto cursor::has_mode(string const& name) const -> bool
{
    return _modes.contains(name);
}

auto cursor::bounds() const -> rect_i
{
    return rect_i {{*Position - _currentMode.Hotspot}, _size};
}

void cursor::on_update(milliseconds /* deltaTime */)
{
    geometry::set_position(_quad, rect_f {bounds()});
}

auto cursor::can_draw() const -> bool
{
    return !(*Material).is_expired();
}

void cursor::on_draw_to(render_target& target, transform const& xform)
{
    for (isize i {0}; i < Material->pass_count(); ++i) {
        auto const& pass {Material->get_pass(i)};

        auto const& region {pass.Texture->regions()[ActiveMode]};
        geometry::set_texcoords(_quad, region);
        _renderer.set_geometry({.Vertices = _quad, .Indices = QuadIndicies, .Type = primitive_type::Triangles}, &pass);
        _renderer.render_to_target(target, xform);
    }
}

}
