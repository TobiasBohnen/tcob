// Copyright (c) 2026 Tobias Bohnen
//
// This software is released under the MIT License.
// https://opensource.org/licenses/MIT

#include "tcob/core/procgen/Metaball.hpp"

#include <algorithm>
#include <vector>

#include "tcob/core/Point.hpp"
#include "tcob/core/Size.hpp"
#include "tcob/core/Vector.hpp"

namespace tcob::procgen {
////////////////////////////////////////////////////////////

metaball::metaball(size_i gridSize)
    : _gridSize {gridSize}
{
}

auto metaball::operator()(point_f p) const -> f32
{
    return calculate_field(p.X, p.Y);
}

void metaball::on_update(milliseconds deltaTime)
{
    if (!Balls->empty()) {
        f32 const dt {static_cast<f32>(deltaTime.count() / 1000.0)};

        Balls.mutate([&](std::vector<ball>& balls) {
            for (auto& b : balls) {
                if (b.Velocity == vec_f::Zero) { continue; }

                _dirty = true;
                b.Position += b.Velocity * dt;

                // Bounce off bounds
                if (b.Position.X - b.Radius < 0 || b.Position.X + b.Radius >= static_cast<f32>(_gridSize.Width)) {
                    b.Velocity.X *= -1.0f;
                    b.Position.X = std::clamp(b.Position.X, b.Radius, static_cast<f32>(_gridSize.Width) - b.Radius);
                }
                if (b.Position.Y - b.Radius < 0 || b.Position.Y + b.Radius >= static_cast<f32>(_gridSize.Height)) {
                    b.Velocity.Y *= -1.0f;
                    b.Position.Y = std::clamp(b.Position.Y, b.Radius, static_cast<f32>(_gridSize.Height) - b.Radius);
                }
            }
        });
    }
}

auto metaball::calculate_field(f32 x, f32 y) const -> f32
{
    f32 sum {0.0f};

    for (auto const& ball : *Balls) {
        f32 const dx {x - ball.Position.X};
        f32 const dy {y - ball.Position.Y};
        f32 const distSq {(dx * dx) + (dy * dy)};

        if (distSq > 0.0f) {
            sum += (ball.Radius * ball.Radius) / distSq;
        }
    }

    return sum;
}

auto metaball::is_dirty() const -> bool { return _dirty; }
void metaball::mark_clean() { _dirty = false; }

}