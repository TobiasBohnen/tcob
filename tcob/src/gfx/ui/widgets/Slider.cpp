// Copyright (c) 2026 Tobias Bohnen
//
// This software is released under the MIT License.
// https://opensource.org/licenses/MIT

#include "tcob/gfx/ui/widgets/Slider.hpp"

#include <algorithm>
#include <cstdlib>
#include <utility>

#include "tcob/core/Common.hpp"
#include "tcob/core/Point.hpp"
#include "tcob/core/Rect.hpp"
#include "tcob/core/Vector.hpp"
#include "tcob/core/input/Input.hpp"
#include "tcob/gfx/ui/Form.hpp"
#include "tcob/gfx/ui/Style.hpp"
#include "tcob/gfx/ui/UI.hpp"
#include "tcob/gfx/ui/WidgetPainter.hpp"
#include "tcob/gfx/ui/component/StyleElements.hpp"
#include "tcob/gfx/ui/widgets/Widget.hpp"

namespace tcob::ui {

void slider::style::Transition(style& target, style const& from, style const& to, f64 step)
{
    widget_style::Transition(target, from, to, step);

    target.Bar.lerp(from.Bar, to.Bar, step);
}

slider::slider(init const& wi)
    : widget {wi}
    , Min {{[this](f32 val) -> f32 { return std::min(val, *Max); }}}
    , Max {{[this](f32 val) -> f32 { return std::max(val, *Min); }}}
    , Value {{[this](f32 val) -> f32 { return std::clamp(val, *Min, *Max); }}}
{
    _tween.Changed.connect([this] { queue_redraw(); });

    Min.Changed.connect([this](auto val) {
        Value = std::max(val, *Value);
        on_value_changed(*Value); // moves the thumb
        queue_redraw();
    });
    Min(0);
    Max.Changed.connect([this](auto val) {
        Value = std::min(val, *Value);
        on_value_changed(*Value); // moves the thumb
        queue_redraw();
    });
    Max(100);
    Step.Changed.connect([this](auto) { queue_redraw(); });
    Step(1);
    Value.Changed.connect([this](auto val) { on_value_changed(val); });
    Value(*Min);

    Class("slider");
}

void slider::on_draw(widget_painter& painter)
{
    // TODO: draw background
    prepare_style(_style);

    rect_f const rect {content_bounds()};

    scoped_scissor const guard {painter, this};

    auto const orien {bounds_orientation()};
    auto const pos {bar_element::position::CenterOrMiddle};

    f32 const tweenValue {_tween.current_value()};

    // bar
    _barRectCache.Bar = painter.draw_bar(
        _style.Bar,
        rect,
        {.Orientation = orien,
         .Position    = pos,
         .Stops       = {0.0f, tweenValue, 1.0f},
         .StopPattern = {bar_element::type::Low, bar_element::type::High}});

    // thumb
    auto const  thumbFlags {!_overThumb ? widget_flags {.Disabled = !is_enabled()} : flags()};
    thumb_style thumbStyle {};
    prepare_sub_style(thumbStyle, 0, _style.ThumbClass, thumbFlags);

    _barRectCache.Thumb = painter.draw_thumb(
        thumbStyle.Thumb,
        rect,
        {.Orientation      = orien,
         .RelativePosition = orien == orientation::Vertical ? 1.0f - tweenValue : tweenValue});

    if (orien == orientation::Vertical) {
        _barRectCache.Thumb.Size.Width -= thumbStyle.Thumb.Border.Size.calc(_barRectCache.Thumb.width());
    } else if (orien == orientation::Horizontal) {
        _barRectCache.Thumb.Size.Height -= thumbStyle.Thumb.Border.Size.calc(_barRectCache.Thumb.height());
    }
}

void slider::on_mouse_leave()
{
    if (_overThumb) {
        _overThumb = false;
        queue_redraw();
    }
}

void slider::on_mouse_hover(input::mouse::motion_event const& ev)
{
    bool const overThumb {_barRectCache.Thumb.contains(screen_to_local(*this, ev.Position))};
    if (overThumb != _overThumb) {
        _overThumb = overThumb;
        ev.Handled = true;
    }
}

void slider::on_mouse_drag(input::mouse::motion_event const& ev)
{
    if (_isDragging || _overThumb) {
        calculate_value(screen_to_content(*this, ev.Position));
        _isDragging = true;
        ev.Handled  = true;
    }
}

void slider::on_mouse_button_up(input::mouse::button_event const& ev)
{
    if (ev.Button != controls().PrimaryMouseButton) { return; }

    _dragOffset = vec_i::Zero;
    _isDragging = false;

    if (_overThumb && !hit_test(ev.Position)) {
        _overThumb = false;
        ev.Handled = true;
    }
}

void slider::on_mouse_button_down(input::mouse::button_event const& ev)
{
    _isDragging = false;

    if (ev.Button != controls().PrimaryMouseButton) { return; }

    if (!_overThumb) {
        calculate_value(screen_to_content(*this, ev.Position));
    } else {
        _dragOffset = vec_i {screen_to_local(*this, ev.Position) - _barRectCache.Thumb.center()};
        _isDragging = true;
    }
    ev.Handled = true;
}

void slider::on_mouse_wheel(input::mouse::wheel_event const& ev)
{
    if (!is_focused()) { return; }

    if (ev.Scroll.Y > 0) {
        Value += *Step;
    } else if (ev.Scroll.Y < 0) {
        Value -= *Step;
    } else if (ev.Scroll.X > 0) {
        Value += *Step;
    } else if (ev.Scroll.X < 0) {
        Value -= *Step;
    }

    ev.Handled = true;
}

void slider::on_key_down(input::keyboard::event const& ev)
{
    auto const& controls {form().Controls};
    if (ev.Keyboard->is_key_down(controls->ActivateKey)) {
        if (controls->NavLeftKeys.contains(ev.KeyCode)) {
            ev.Handled = handle_dir_input(direction::Left);
        } else if (controls->NavRightKeys.contains(ev.KeyCode)) {
            ev.Handled = handle_dir_input(direction::Right);
        } else if (controls->NavDownKeys.contains(ev.KeyCode)) {
            ev.Handled = handle_dir_input(direction::Down);
        } else if (controls->NavUpKeys.contains(ev.KeyCode)) {
            ev.Handled = handle_dir_input(direction::Up);
        }
    }
}

void slider::on_controller_button_down(input::controller::button_event const& ev)
{
    auto const& controls {form().Controls};
    if (ev.Controller->is_button_pressed(controls->ActivateButton)) {
        if (ev.Button == controls->NavLeftButton) {
            ev.Handled = handle_dir_input(direction::Left);
        } else if (ev.Button == controls->NavRightButton) {
            ev.Handled = handle_dir_input(direction::Right);
        } else if (ev.Button == controls->NavDownButton) {
            ev.Handled = handle_dir_input(direction::Down);
        } else if (ev.Button == controls->NavUpButton) {
            ev.Handled = handle_dir_input(direction::Up);
        }
    }
}

void slider::on_update(milliseconds deltaTime)
{
    _tween.update(deltaTime);
}

void slider::on_value_changed(f32 newVal)
{
    f32 const newFrac {Max != Min ? (newVal - *Min) / (*Max - *Min) : 0.0f};
    if (_isDragging) {
        _tween.reset(newFrac);
    } else {
        _tween.start(newFrac, _style.Bar.Delay);
    }
}

void slider::calculate_value(point_f mp)
{
    rect_f const rect {_barRectCache.Bar};
    f32          frac {0.0f};

    switch (bounds_orientation()) {
    case orientation::Horizontal: {
        f32 const tw {_barRectCache.Thumb.width()};
        frac = (mp.X - static_cast<f32>(_dragOffset.X) - (tw / 2)) / (rect.width() - tw);
    } break;
    case orientation::Vertical: {
        f32 const th {_barRectCache.Thumb.height()};
        frac = 1.0f - ((mp.Y - static_cast<f32>(_dragOffset.Y) - (th / 2)) / (rect.height() - th));
    } break;
    }

    f32 const val {*Min + ((*Max - *Min) * frac)};
    Value = helper::round_to_multiple(val, *Step);

    if (!_overThumb) {
        _overThumb = true;
        queue_redraw();
    }
}

auto slider::attributes() const -> widget_attributes
{
    auto retValue {widget::attributes()};

    retValue["min"]   = *Min;
    retValue["max"]   = *Max;
    retValue["value"] = *Value;
    retValue["step"]  = *Step;

    return retValue;
}

auto slider::handle_dir_input(direction dir) -> bool
{
    switch (bounds_orientation()) {
    case orientation::Horizontal:
        switch (dir) {
        case direction::Left:  Value -= *Step; break;
        case direction::Right: Value += *Step; break;
        default:               return false;
        }
        break;
    case orientation::Vertical:
        switch (dir) {
        case direction::Down: Value -= *Step; break;
        case direction::Up:   Value += *Step; break;
        default:              return false;
        }
        break;
    }

    return true;
}

////////////////////////////////////////////////////////////

range_slider::range_slider(init const& wi)
    : widget {wi}
    , Min {{[this](f32 val) -> f32 { return std::min(val, *Max); }}}
    , Max {{[this](f32 val) -> f32 { return std::max(val, *Min); }}}
    , MinRange {{[this](f32 val) -> f32 { return std::min(val, *MaxRange); }}}
    , MaxRange {{[this](f32 val) -> f32 { return std::max(val, *MinRange); }}}
    , Values {{[this](std::pair<f32, f32> val) -> std::pair<f32, f32> {
        f32 first {std::clamp(val.first, *Min, *Max)};
        f32 second {std::clamp(val.second, *Min, *Max)};
        if (first > second) { std::swap(first, second); }

        if (!*Locked) {
            f32 const range {second - first};
            if (range < *MinRange) { return *Values; }
            if (range > *MaxRange) { return *Values; }
        }

        return {first, second};
    }}}
{
    _min.Tween.Changed.connect([this] { queue_redraw(); });
    _max.Tween.Changed.connect([this] { queue_redraw(); });

    Min.Changed.connect([this](auto val) {
        Values = {std::max(val, Values->first), std::max(val, Values->second)};
        on_value_changed(*Values); // moves the thumb
        queue_redraw();
    });
    Min(0);
    Max.Changed.connect([this](auto val) {
        Values = {std::min(val, Values->first), std::min(val, Values->second)};
        on_value_changed(*Values); // moves the thumb
        queue_redraw();
    });
    Max(100);

    MinRange.Changed.connect([this](auto) {
        auto [first, second] {*Values};
        f32 const range {second - first};

        if (range < *MinRange) {
            if (second + (*MinRange - range) <= *Max) {
                second += (*MinRange - range);
            } else {
                first = second - *MinRange;
            }
        }

        Values = {first, second};
        queue_redraw();
    });
    MinRange(0);
    MaxRange.Changed.connect([this](auto) {
        auto [first, second] {*Values};
        f32 const range {second - first};

        if (range > *MaxRange) {
            second = std::min(second, first + *MaxRange);
        }

        Values = {first, second};
        queue_redraw();
    });
    MaxRange(100);

    Step.Changed.connect([this](auto) { queue_redraw(); });
    Step(1);
    Values.Changed.connect([this](auto val) { on_value_changed(val); });
    Values({*Min, *Min});

    Locked.Changed.connect([this](auto locked) {
        if (locked) {
            Values = {Values->first, Values->first};
        } else {
            Values = {Values->first, std::min(Values->first + *MinRange, *Max)};
        }
        queue_redraw();
    });
    Locked(false);

    Class("range_slider");
}

void range_slider::on_draw(widget_painter& painter)
{
    // TODO: draw background
    prepare_style(_style);

    rect_f const rect {content_bounds()};

    scoped_scissor const guard {painter, this};

    auto const orien {bounds_orientation()};
    auto const pos {bar_element::position::CenterOrMiddle};

    // bar
    _barRectCache = painter.draw_bar(
        _style.Bar,
        rect,
        {.Orientation = orien,
         .Position    = pos,
         .Stops       = {0.0f, _min.Tween.current_value(), _max.Tween.current_value(), 1.0f},
         .StopPattern = {bar_element::type::Low, bar_element::type::High, bar_element::type::Low}});

    // thumb
    thumb_style thumbStyle {};

    auto const drawThumb {[&](thumb& thumb, i32 idx) {
        auto const thumbFlags {!thumb.IsOver ? widget_flags {.Disabled = !is_enabled()} : flags()};
        prepare_sub_style(thumbStyle, idx, _style.ThumbClass, thumbFlags);

        thumb.Rect = painter.draw_thumb(
            thumbStyle.Thumb,
            rect,
            {.Orientation      = orien,
             .RelativePosition = orien == orientation::Vertical
                 ? 1.0f - thumb.Tween.current_value()
                 : thumb.Tween.current_value()});
    }};

    if (*Locked) {
        drawThumb(_min, 0);
        _max.Rect = _min.Rect;
    } else if (_min.IsOver) {
        drawThumb(_max, 1);
        drawThumb(_min, 0);
    } else {
        drawThumb(_min, 0);
        drawThumb(_max, 1);
    }

    if (orien == orientation::Vertical) {
        _min.Rect.Size.Width -= thumbStyle.Thumb.Border.Size.calc(_min.Rect.width());
        _max.Rect.Size.Width -= thumbStyle.Thumb.Border.Size.calc(_max.Rect.width());
    } else if (orien == orientation::Horizontal) {
        _min.Rect.Size.Height -= thumbStyle.Thumb.Border.Size.calc(_min.Rect.height());
        _max.Rect.Size.Height -= thumbStyle.Thumb.Border.Size.calc(_max.Rect.height());
    }
}

void range_slider::on_mouse_leave()
{
    if (_min.IsOver || _max.IsOver) {
        _min.IsOver = false;
        _max.IsOver = false;
    }
}

void range_slider::on_mouse_hover(input::mouse::motion_event const& ev)
{
    auto const mp {screen_to_local(*this, ev.Position)};

    auto const hover {[&](thumb& thumb) {
        bool const overThumb {thumb.Rect.contains(mp)};
        if (overThumb != thumb.IsOver) {
            thumb.IsOver = overThumb;
            return true;
        }
        return false;
    }};

    if (*Locked) {
        ev.Handled = hover(_min);
    } else {
        bool const a {hover(_min)};
        bool const b {hover(_max)};
        ev.Handled = a || b;
    }
}

void range_slider::on_mouse_drag(input::mouse::motion_event const& ev)
{
    auto const mp {screen_to_content(*this, ev.Position)};

    if (!_min.IsDragging && !_max.IsDragging && _min.IsOver && _max.IsOver) {
        auto const orien {bounds_orientation()};
        bool const isMin {orien == orientation::Horizontal
                              ? ev.RelativeMotion.X < 0
                              : ev.RelativeMotion.Y > 0};
        (isMin ? _min : _max).IsDragging = true;
        _min.IsOver                      = isMin;
        _max.IsOver                      = !isMin;
    }

    if (_min.IsDragging) {
        calculate_value(true, mp);
        ev.Handled = true;
    } else if (_max.IsDragging) {
        calculate_value(false, mp);
        ev.Handled = true;
    }
}

void range_slider::on_mouse_button_up(input::mouse::button_event const& ev)
{
    _dragOffset = vec_i::Zero;

    _min.IsDragging = false;
    _max.IsDragging = false;

    auto const buttonUp {[&](thumb& thumb) {
        if (thumb.IsOver && !hit_test(ev.Position)) {
            thumb.IsOver = false;
            return true;
        }
        return false;
    }};

    ev.Handled = buttonUp(_min) || buttonUp(_max);
}

void range_slider::on_mouse_button_down(input::mouse::button_event const& ev)
{
    auto const mp {screen_to_local(*this, ev.Position)};

    _min.IsDragging = false;
    _max.IsDragging = false;

    if (ev.Button == controls().PrimaryMouseButton) {
        if (*Locked) {
            if (_min.IsOver) {
                _dragOffset = vec_i {mp - _min.Rect.center()};
            } else {
                calculate_value(true, screen_to_content(*this, ev.Position));
            }
            _min.IsDragging = true;
        } else {
            if (_min.IsOver && _max.IsOver) {
                _dragOffset = vec_i {mp - _min.Rect.center()};
            } else if (_min.IsOver) {
                _dragOffset     = vec_i {mp - _min.Rect.center()};
                _min.IsDragging = true;
            } else if (_max.IsOver) {
                _dragOffset     = vec_i {mp - _max.Rect.center()};
                _max.IsDragging = true;
            } else {
                f64 const distMin {mp.distance_to(_min.Rect.center())};
                f64 const distMax {mp.distance_to(_max.Rect.center())};

                bool toMin {distMin < distMax};
                if (std::abs(distMin - distMax) < 1.0) {
                    toMin = bounds_orientation() == orientation::Horizontal
                        ? mp.X < _min.Rect.center().X
                        : mp.Y > _min.Rect.center().Y;
                }
                (toMin ? _min : _max).IsDragging = true;
                calculate_value(toMin, screen_to_content(*this, ev.Position));
            }
        }

        ev.Handled = true;
    }
}

void range_slider::on_double_click()
{
    Locked = !*Locked;
}

void range_slider::on_update(milliseconds deltaTime)
{
    _min.Tween.update(deltaTime);
    _max.Tween.update(deltaTime);
}

void range_slider::on_value_changed(std::pair<f32, f32> newVal)
{
    auto const value {[&](thumb& thumb, f32 val) {
        f32 const newFrac0 {Max != Min ? (val - *Min) / (*Max - *Min) : 0.0f};
        if (thumb.IsDragging && thumb.IsOver) {
            thumb.Tween.reset(newFrac0);
        } else {
            thumb.Tween.start(newFrac0, _style.Bar.Delay);
        }
    }};

    value(_min, newVal.first);
    value(_max, newVal.second);
}

auto range_slider::attributes() const -> widget_attributes
{
    auto retValue {widget::attributes()};

    retValue["min"]       = *Min;
    retValue["max"]       = *Max;
    retValue["min_range"] = *MinRange;
    retValue["max_range"] = *MaxRange;
    retValue["min_value"] = Values->first;
    retValue["max_value"] = Values->second;
    retValue["step"]      = *Step;
    retValue["locked"]    = *Locked;

    return retValue;
}

void range_slider::calculate_value(bool isMin, point_f mp)
{
    auto& thumb {isMin ? _min : _max};

    rect_f const rect {_barRectCache};
    f32          frac {0.0f};

    switch (bounds_orientation()) {
    case orientation::Horizontal: {
        f32 const tw {thumb.Rect.width()};
        frac = (mp.X - static_cast<f32>(_dragOffset.X) - (tw / 2)) / (rect.width() - tw);
    } break;
    case orientation::Vertical: {
        f32 const th {thumb.Rect.height()};
        frac = 1.0f - ((mp.Y - static_cast<f32>(_dragOffset.Y) - (th / 2)) / (rect.height() - th));
    } break;
    }

    f32 const  val {*Min + ((*Max - *Min) * frac)};
    auto const round {[this](f32 v) { return helper::round_to_multiple(v, *Step); }};

    if (*Locked) {
        f32 const clamped {std::clamp(round(val), *Min, *Max)};
        Values = {clamped, clamped};
    } else {
        std::pair<f32, f32> newVal {isMin ? round(val) : Values->first,
                                    isMin ? Values->second : round(val)};

        f32 const range {newVal.second - newVal.first};
        if (range < *MinRange) {
            if (isMin) {
                newVal.first = newVal.second - *MinRange;
            } else {
                newVal.second = newVal.first + *MinRange;
            }
        } else if (range > *MaxRange) {
            if (isMin) {
                newVal.first = newVal.second - *MaxRange;
            } else {
                newVal.second = newVal.first + *MaxRange;
            }
        }

        Values = newVal;
    }

    if (!thumb.IsOver) {
        thumb.IsOver = true;
        queue_redraw();
    }
}

}
