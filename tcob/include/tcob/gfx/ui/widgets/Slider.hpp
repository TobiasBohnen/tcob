// Copyright (c) 2026 Tobias Bohnen
//
// This software is released under the MIT License.
// https://opensource.org/licenses/MIT

#pragma once
#include "tcob/tcob_config.hpp"

#include <utility>

#include "tcob/core/Common.hpp"
#include "tcob/core/Point.hpp"
#include "tcob/core/Property.hpp"
#include "tcob/core/Rect.hpp"
#include "tcob/core/Vector.hpp"
#include "tcob/core/input/Input.hpp"
#include "tcob/gfx/ui/Style.hpp"
#include "tcob/gfx/ui/UI.hpp"
#include "tcob/gfx/ui/WidgetPainter.hpp"
#include "tcob/gfx/ui/component/Scrollbar.hpp"
#include "tcob/gfx/ui/component/StyleElements.hpp"
#include "tcob/gfx/ui/component/WidgetTweener.hpp"
#include "tcob/gfx/ui/widgets/Widget.hpp"

namespace tcob::ui {
////////////////////////////////////////////////////////////

class TCOB_API slider : public widget {
public:
    class TCOB_API style : public widget_style {
    public:
        utf8_string ThumbClass {"slider_thumb"};

        bar_element Bar;

        static void Transition(style& target, style const& from, style const& to, f64 step);
    };

    explicit slider(init const& wi);

    prop_chk<f32> Min;
    prop_chk<f32> Max;
    prop<f32>     Step;
    prop_chk<f32> Value;

protected:
    void on_draw(widget_painter& painter) override;

    void on_mouse_leave() override;
    void on_mouse_hover(input::mouse::motion_event const& ev) override;
    void on_mouse_drag(input::mouse::motion_event const& ev) override;
    void on_mouse_button_up(input::mouse::button_event const& ev) override;
    void on_mouse_button_down(input::mouse::button_event const& ev) override;
    void on_mouse_wheel(input::mouse::wheel_event const& ev) override;

    void on_key_down(input::keyboard::event const& ev) override;
    void on_controller_button_down(input::controller::button_event const& ev) override;

    void on_update(milliseconds deltaTime) override;

    void on_value_changed(f32 newVal);

    auto attributes() const -> widget_attributes override;

private:
    auto handle_dir_input(direction dir) -> bool;

    void calculate_value(point_f mp);

    bool             _overThumb {false};
    bool             _isDragging {false};
    vec_i            _dragOffset {vec_i::Zero};
    scrollbar::rects _barRectCache {};

    widget_tweener _tween;

    slider::style _style;
};

////////////////////////////////////////////////////////////

class TCOB_API range_slider : public widget {
public:
    class TCOB_API style : public slider::style {
    };

    explicit range_slider(init const& wi);

    prop_chk<f32>                 Min;
    prop_chk<f32>                 Max;
    prop_chk<f32>                 MinRange;
    prop_chk<f32>                 MaxRange;
    prop<f32>                     Step;
    prop_chk<std::pair<f32, f32>> Values;

    prop<bool> Locked;

protected:
    void on_draw(widget_painter& painter) override;

    void on_mouse_leave() override;
    void on_mouse_hover(input::mouse::motion_event const& ev) override;
    void on_mouse_drag(input::mouse::motion_event const& ev) override;
    void on_mouse_button_up(input::mouse::button_event const& ev) override;
    void on_mouse_button_down(input::mouse::button_event const& ev) override;

    void on_double_click() override;

    void on_update(milliseconds deltaTime) override;

    void on_value_changed(std::pair<f32, f32> newVal);

    auto attributes() const -> widget_attributes override;

private:
    struct thumb {
        bool           IsOver {false};
        bool           IsDragging {false};
        rect_f         Rect;
        widget_tweener Tween;
    };

    void calculate_value(bool isMin, point_f mp);

    thumb  _min;
    thumb  _max;
    vec_i  _dragOffset {vec_i::Zero};
    rect_f _barRectCache {};

    range_slider::style _style;
};

}
