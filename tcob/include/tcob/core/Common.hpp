// Copyright (c) 2026 Tobias Bohnen
//
// This software is released under the MIT License.
// https://opensource.org/licenses/MIT

#pragma once
#include "tcob/tcob_config.hpp"

#include <algorithm>
#include <functional>
#include <type_traits>
#include <utility>
#include <variant>

#include "tcob/core/Concepts.hpp"

namespace tcob {
////////////////////////////////////////////////////////////

namespace helper {

    TCOB_API auto round_to_multiple(i32 num, i32 step) -> i32;
    TCOB_API auto round_to_multiple(u32 num, u32 step) -> u32;
    TCOB_API auto round_to_multiple(f32 num, f32 step) -> f32;
    TCOB_API auto round_up_to_multiple(i32 num, i32 step) -> i32;
    TCOB_API auto round_down_to_multiple(i32 num, i32 step) -> i32;

    TCOB_API auto extract_bits(u32 i, i32 offset, i32 count) -> u32;

    template <typename... Ts>
    auto constexpr hash_combine(usize seed, Ts... values) noexcept -> usize
    {
        constexpr usize magic {static_cast<usize>(0x9e3779b97f4a7c15ull)};
        ((seed ^= std::hash<Ts> {}(values) + magic + (seed << 6) + (seed >> 2)), ...);
        return seed;
    }

    auto erase_first(auto&& container, auto&& pred) -> bool
    {
        if (auto it {std::ranges::find_if(container, pred)}; it != container.end()) {
            container.erase(it);
            return true;
        }

        return false;
    }

    template <typename T>
    auto constexpr lerp(T const& from, T const& to, f64 step) -> T
    {
        if constexpr (Arithmetic<T>) {
            using C = std::conditional_t<std::is_same_v<T, f32>, f32, f64>;
            auto const a {static_cast<C>(from)};
            auto const b {static_cast<C>(to)};
            auto const s {static_cast<C>(step)};
            auto const d {b - a};
            return static_cast<T>(s < C {0.5} ? a + (s * d) : b - ((C {1} - s) * d));
        } else if constexpr (requires { T::Lerp(from, to, step); }) {
            return T::Lerp(from, to, step);
        } else if constexpr (Container<T>) {
            T target;
            target.resize(from.size());
            for (usize i {0}; i < from.size(); ++i) {
                if (i >= to.size()) {
                    target[i] = from[i];
                } else {
                    target[i] = helper::lerp(from[i], to[i], step);
                }
            }
            return target;
        } else {
            return (step < 0.5) ? from : to;
        }
    }

}

////////////////////////////////////////////////////////////

namespace enum_ops {

    template <Enum T>
    auto operator|(T lhs, T rhs) -> T
    {
        return static_cast<T>(static_cast<std::underlying_type_t<T>>(lhs) | static_cast<std::underlying_type_t<T>>(rhs));
    }

    template <Enum T>
    auto operator&(T lhs, T rhs) -> T
    {
        return static_cast<T>(static_cast<std::underlying_type_t<T>>(lhs) & static_cast<std::underlying_type_t<T>>(rhs));
    }

}

////////////////////////////////////////////////////////////

enum class direction : u8 {
    None,
    Left,
    Right,
    Up,
    Down
};

////////////////////////////////////////////////////////////

enum class playback_mode : u8 {
    Once,
    Looped,
    Reversed,
    ReversedLooped,
    Alternated,
    AlternatedLooped
};

////////////////////////////////////////////////////////////

enum class playback_state : u8 {
    Running,
    Paused,
    Stopped
};

////////////////////////////////////////////////////////////

template <typename... Ts>
struct overloaded : Ts... {
    using Ts::operator()...;
};

auto overloaded_visit(auto&& v, auto&&... handlers)
{
    return std::visit(overloaded {handlers...}, v);
}

template <typename T, typename... Args>
struct arg_list;
template <typename T, typename... Args>
struct arg_list<T(Args...)> { };

////////////////////////////////////////////////////////////

namespace detail {

    template <typename T, typename... Ts>
    struct first_element {
        using type = T;
    };

    template <typename... Ts>
    using first_element_t = first_element<Ts...>::type;

    template <typename T, typename... Ts>
    struct last_element {
        using type = last_element<Ts...>::type;
    };

    template <typename T>
    struct last_element<T> {
        using type = T;
    };

    template <typename... Ts>
    using last_element_t = last_element<Ts...>::type;

    ////////////////////////////////////////////////////////////

    template <typename T>
    struct member_pointer_traits;

    template <typename Class, typename Field>
    struct member_pointer_traits<Field Class::*> {
        using field_type = Field;
    };

    ////////////////////////////////////////////////////////////

    struct string_hash {
        using is_transparent = void;
        auto operator()(string_view sv) const noexcept -> usize { return std::hash<string_view> {}(sv); }
    };

    struct string_eq {
        using is_transparent = void;
        auto operator()(string_view a, string_view b) const noexcept -> bool { return a == b; }
    };

}

////////////////////////////////////////////////////////////

struct locale {
    string Language;
    string Country;
};

////////////////////////////////////////////////////////////

template <typename T>
using min_max = std::pair<T, T>;

}
