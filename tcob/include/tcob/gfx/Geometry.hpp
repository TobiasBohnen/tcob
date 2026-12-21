// Copyright (c) 2026 Tobias Bohnen
//
// This software is released under the MIT License.
// https://opensource.org/licenses/MIT

#pragma once
#include "tcob/tcob_config.hpp"

#include <array>
#include <span>
#include <unordered_map>
#include <vector>

#include "tcob/core/Color.hpp"
#include "tcob/core/Point.hpp"
#include "tcob/core/Rect.hpp"
#include "tcob/core/Transform.hpp"
#include "tcob/core/Vector.hpp"
#include "tcob/gfx/Gfx.hpp"

namespace tcob::gfx {
////////////////////////////////////////////////////////////

class TCOB_API vertex final {
public:
    point_f Position {};  // x, y
    color   Color {};     // r, g, b, a
    uv      TexCoords {}; // u, v, level

    auto operator==(vertex const& other) const -> bool = default;
};

using triangle = std::array<vertex, 3>;
using quad     = std::array<vertex, 4>;

////////////////////////////////////////////////////////////

struct geometry_view {
    std::span<vertex const> Vertices;
    std::span<u32 const>    Indices;
    primitive_type          Type {};
};

////////////////////////////////////////////////////////////

class TCOB_API geometry_store {
public:
    using vertex_map = std::unordered_map<isize, std::vector<vertex>>;
    using index_map  = std::unordered_map<isize, std::vector<u32>>;

    auto get_vertices(isize id) const -> std::span<vertex const>;
    auto get_indices(isize id) const -> std::span<u32 const>;

    void set(isize id, std::vector<vertex> const& verts, std::vector<u32> const& inds);
    void add(isize id, std::vector<vertex> const& verts, std::vector<u32> const& inds);

    void clear();

    [[nodiscard]] auto is_empty() const -> bool;

private:
    vertex_map _verts;
    index_map  _inds;
};

inline constexpr std::array<u32, 6> QuadIndicies {3, 1, 0, 3, 2, 1};

////////////////////////////////////////////////////////////

namespace geometry {
    TCOB_API void set_position(quad& q, rect_f const& rect);
    TCOB_API void set_position(quad& q, rect_f const& rect, transform const& xform);

    TCOB_API void set_color(quad& q, color c);
    TCOB_API void set_color(std::span<vertex> verts, color c);

    TCOB_API void set_texcoords(quad& q, texture_region const& region, bool flipHorizontally = false, bool flipVertically = false);
    TCOB_API void set_texcoords(quad& q, pass const& pass, string const& region, bool flipHorizontally = false, bool flipVertically = false);

    TCOB_API void scroll_texcoords(quad& q, vec_f offset);

    TCOB_API auto get_indices(usize quadCount) -> std::vector<u32>;
    TCOB_API auto flatten(std::span<quad const> quads) -> std::span<vertex const>;
}

}
