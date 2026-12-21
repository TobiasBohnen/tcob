// Copyright (c) 2026 Tobias Bohnen
//
// This software is released under the MIT License.
// https://opensource.org/licenses/MIT

#include "tcob/gfx/ui/widgets/Widget.hpp"

#include <algorithm>
#include <cassert>
#include <limits>

#include "tcob/core/Point.hpp"
#include "tcob/core/Property.hpp"
#include "tcob/core/Rect.hpp"
#include "tcob/core/Size.hpp"
#include "tcob/core/Vector.hpp"
#include "tcob/core/input/Input.hpp"
#include "tcob/gfx/ui/Form.hpp"
#include "tcob/gfx/ui/Style.hpp"
#include "tcob/gfx/ui/StyleCollection.hpp"
#include "tcob/gfx/ui/UI.hpp"
#include "tcob/gfx/ui/WidgetPainter.hpp"
#include "tcob/gfx/ui/widgets/WidgetContainer.hpp"

namespace tcob::ui {

widget::widget(init const& wi)
    : Alpha {make_prop_fn<f32,
                          [](widget const& w) {
                              f32 retValue {w._alpha};
                              if (auto* wparent {w.parent()}) { retValue *= wparent->Alpha; }
                              return retValue;
                          },
                          [](widget& w, f32 value) { w._alpha = value; }>(this)}
    , Bounds {{[this](rect_f const& val) -> rect_f {
        return {val.Position,
                {std::clamp(val.width(), MinSize->Width, MaxSize->Width),
                 std::clamp(val.height(), MinSize->Height, MaxSize->Height)}};
    }}}
    , MinSize {{[this](size_f const& val) -> size_f { return {std::min(val.Width, MaxSize->Width),
                                                              std::min(val.Height, MaxSize->Height)}; }}}
    , MaxSize {{[this](size_f const& val) -> size_f { return {std::max(val.Width, MinSize->Width),
                                                              std::max(val.Height, MinSize->Height)}; }}}
    , _form {wi.Form}
    , _parent {wi.Parent}
    , _name {wi.Name}
{
    assert(_form);

    Class.Changed.connect([this](auto const&) { queue_redraw(); });
    RelativeSize.Changed.connect([this](auto const&) { queue_redraw(); });
    ZOrder.Changed.connect([this](auto const&) { queue_redraw(); });

    static i32 tabIndex {0};
    TabStop.mutate([&](tab_stop& tabStop) -> void { tabStop.Index = tabIndex++; });

    Bounds.Changed.connect([this](auto const&) { on_bounds_changed(); });
    MinSize.Changed.connect([this](auto const& val) { Bounds = {Bounds->Position,
                                                                {std::clamp(Bounds->width(), val.Width, MaxSize->Width),
                                                                 std::clamp(Bounds->height(), val.Height, MaxSize->Height)}}; });
    MinSize(size_f::Zero);
    MaxSize.Changed.connect([this](auto const& val) { Bounds = {Bounds->Position,
                                                                {std::clamp(Bounds->width(), MinSize->Width, val.Width),
                                                                 std::clamp(Bounds->height(), MinSize->Height, val.Height)}}; });
    MaxSize({std::numeric_limits<f32>::max(), std::numeric_limits<f32>::max()});

    TransitionStep(milliseconds {20});

    if (_parent) {
        _level = _parent->_level + 1;
    }
}

void widget::on_bounds_changed()
{
    queue_redraw();
}

void widget::show()
{
    if (!_visible) {
        _visible = true;
        queue_redraw();
    }
}

void widget::hide()
{
    if (_visible) {
        _visible = false;
        queue_redraw();
    }
}

auto widget::is_visible() const -> bool
{
    return _visible && Alpha > 0.01f && Bounds->width() > 0 && Bounds->height() > 0
        && (_parent ? _parent->is_visible()
                    : _form->is_visible());
}

void widget::focus()
{
    _form->focus_widget(*this);
}

auto widget::is_focused() const -> bool
{
    return _flags.Focus;
}

void widget::enable()
{
    if (_flags.Disabled) {
        _flags.Disabled = false;
        queue_redraw();
    }
}

void widget::disable()
{
    if (!_flags.Disabled) {
        _flags.Disabled = true;
        queue_redraw();
    }
}

auto widget::is_enabled() const -> bool
{
    return !_flags.Disabled && (_parent ? _parent->is_enabled() : true);
}

void widget::draw(widget_painter& painter)
{
    if (!needs_redraw()) { return; }
    set_redraw(false);

    if (!is_visible()) { return; }

    painter.begin(Alpha);
    on_draw(painter);
    painter.end();
}

void widget::update(milliseconds deltaTime)
{
    if (_transition.update(deltaTime)) {
        queue_redraw();
    }

    // item transitions
    for (auto& [_, v] : _subStyleTransitions) {
        if (v.update(deltaTime)) {
            queue_redraw();
        }
    }

    on_update(deltaTime);
}

auto widget::hit_test(point_i pos) const -> bool
{
    return is_visible()
        && is_enabled()
        && hit_test_bounds().contains(pos);
}

auto widget::current_style() const -> widget_style const*
{
    if (!_currentStyle) {
        widget_style_selectors const newSelectors {
            .Class      = Class,
            .Flags      = {},
            .Attributes = attributes(),
        };

        return dynamic_cast<widget_style*>(_form->Styles->get(newSelectors));
    }

    return _currentStyle;
}

auto widget::hit_test_bounds() const -> rect_f
{
    rect_f retValue {local_to_screen(*this, Bounds->Position), Bounds->Size};
    offset_content(retValue, true);

    if (_parent) {
        rect_f const cb {_parent->content_bounds()};
        rect_f const bounds {local_to_screen(*_parent, cb.Position), cb.Size};
        retValue = retValue.as_intersection_with(bounds);
    }
    retValue = retValue.as_intersection_with(_form->Bounds);

    return retValue;
}

auto widget::form_offset() const -> vec_f
{
    vec_f retValue {vec_f::Zero};
    if (_parent) {
        auto const cb {_parent->content_bounds().Position};
        retValue += vec_f {cb.X, cb.Y}
            + _parent->form_offset()
            - _parent->scroll_offset();
    }
    return retValue;
}

auto widget::content_bounds() const -> rect_f
{
    rect_f retValue {*Bounds};
    offset_content(retValue, false);
    return retValue;
}

void widget::offset_content(rect_f& bounds, bool isHitTest) const
{
    if (!_currentStyle) { return; }

    bounds -= _currentStyle->Margin;
    if (!isHitTest) {
        bounds -= _currentStyle->Padding;
        bounds -= _currentStyle->Border.thickness();
    } else {
        bounds += _currentStyle->Border.thickness();
    }
}

auto widget::can_tab_stop(i32 high, i32 low) const -> bool
{
    return TabStop->Enabled && is_enabled() && is_visible() && !is_inert() && TabStop->Index < high && TabStop->Index > low;
}

void widget::on_styles_changed()
{
    widget_style_selectors const newSelectors {
        .Class      = Class,
        .Flags      = flags(),
        .Attributes = attributes(),
    };

    auto* style {dynamic_cast<widget_style*>(_form->Styles->get(newSelectors))};
    _transition.reset(style);
    _currentStyle = style;

    _lastSelectors = newSelectors;

    _subStyleTransitions.clear();
}

void widget::prepare_redraw()
{
    if (!needs_redraw()) { return; }

    widget_style_selectors const newSelectors {
        .Class      = Class,
        .Flags      = flags(),
        .Attributes = attributes(),
    };

    if (_lastSelectors != newSelectors) {
        auto* style {dynamic_cast<widget_style*>(_form->Styles->get(newSelectors))};
        _transition.start(style, TransitionDuration, TransitionStep);
        _currentStyle = style;

        _lastSelectors = newSelectors;
    }

    on_prepare_redraw();
}

void widget::queue_redraw()
{
    _form->invalidate_layout();
    if (needs_redraw()) { return; }

    auto* tlw {top_level_widget()};
    tlw->set_redraw(true);
}

void widget::set_redraw(bool val)
{
    _redraw = val;
}

auto widget::needs_redraw() const -> bool
{
    return _redraw;
}

auto widget::parent() const -> widget_container*
{
    return _parent;
}

auto widget::form() const -> form_base&
{
    return *_form;
}

auto widget::is_top_level() const -> bool
{
    return _parent == nullptr;
}

auto widget::top_level_widget() -> widget*
{
    if (_parent == nullptr) { return this; }
    return _parent->top_level_widget();
}

auto widget::is_ancestor_of(widget const* w) const -> bool
{
    if (!w) { return false; }
    widget const* current {w->parent()};
    while (current) {
        if (current == this) { return true; }
        current = current->parent();
    }
    return false;
}

auto widget::name() const -> string const&
{
    return _name;
}

void widget::do_key_down(input::keyboard::event const& ev)
{
    on_key_down(ev);

    if (!ev.Handled) {
        if (ev.KeyCode == controls().ActivateKey) {
            activate();
            ev.Handled = true;
        }
    }

    if (ev.Handled) { queue_redraw(); }

    KeyDown({.Sender = this, .Event = ev});
}

void widget::do_key_up(input::keyboard::event const& ev)
{
    on_key_up(ev);

    if (!ev.Handled) {
        if (ev.KeyCode == controls().ActivateKey) {
            deactivate();
            do_click();
            ev.Handled = true;
        }
    }

    if (ev.Handled) { queue_redraw(); }

    KeyUp({.Sender = this, .Event = ev});
}

void widget::do_text_input(input::keyboard::text_input_event const& ev)
{
    on_text_input(ev);
}

void widget::do_mouse_enter()
{
    _flags.Hover = true;

    // bubble up hover state
    auto* parent {_parent};
    while (parent) {
        parent->_flags.Hover = true;
        parent               = parent->_parent;
    }

    queue_redraw();

    on_mouse_enter();
    MouseEnter({.Sender = this});
}

void widget::do_mouse_leave()
{
    _flags.Hover = false;

    // bubble up hover state
    auto* parent {_parent};
    while (parent) {
        parent->_flags.Hover = false;
        parent               = parent->_parent;
    }

    queue_redraw();

    on_mouse_leave();
    MouseLeave({.Sender = this});
}

void widget::do_mouse_hover(input::mouse::motion_event const& ev)
{
    on_mouse_hover(ev);

    if (ev.Handled) { queue_redraw(); }

    MouseHover({.Sender           = this,
                .RelativePosition = ev.Position - point_i {hit_test_bounds().Position},
                .Event            = ev});
}

void widget::do_mouse_drag(input::mouse::motion_event const& ev)
{
    on_mouse_drag(ev);

    if (ev.Handled) { queue_redraw(); }

    MouseDrag({.Sender           = this,
               .RelativePosition = ev.Position - point_i {hit_test_bounds().Position},
               .Event            = ev});
}

void widget::do_mouse_button_down(input::mouse::button_event const& ev)
{
    on_mouse_button_down(ev);

    if (ev.Button == controls().PrimaryMouseButton) {
        activate();
        ev.Handled = true;
    }

    if (ev.Handled) { queue_redraw(); }

    MouseButtonDown({.Sender           = this,
                     .RelativePosition = ev.Position - point_i {hit_test_bounds().Position},
                     .Event            = ev});
}

void widget::do_mouse_button_up(input::mouse::button_event const& ev)
{
    on_mouse_button_up(ev);

    if (ev.Button == controls().PrimaryMouseButton) {
        deactivate();
        ev.Handled = true;
    }

    if (ev.Handled) { queue_redraw(); }

    MouseButtonUp({.Sender           = this,
                   .RelativePosition = ev.Position - point_i {hit_test_bounds().Position},
                   .Event            = ev});
}

void widget::do_mouse_wheel(input::mouse::wheel_event const& ev)
{
    on_mouse_wheel(ev);

    if (ev.Handled) { queue_redraw(); }

    MouseWheel({.Sender = this, .Event = ev});
}

void widget::do_controller_button_down(input::controller::button_event const& ev)
{
    on_controller_button_down(ev);

    if (!ev.Handled) {
        if (ev.Button == controls().ActivateButton) {
            activate();
            ev.Handled = true;
        }
    }

    if (ev.Handled) { queue_redraw(); }

    ControllerButtonDown({.Sender = this, .Event = ev});
}

void widget::do_controller_button_up(input::controller::button_event const& ev)
{
    on_controller_button_up(ev);

    if (!ev.Handled) {
        if (ev.Button == controls().ActivateButton) {
            deactivate();
            do_click();
            ev.Handled = true;
        }
    }

    if (ev.Handled) { queue_redraw(); }

    ControllerButtonUp({.Sender = this, .Event = ev});
}

void widget::do_click()
{
    on_click();

    Click({.Sender = this});
}

void widget::do_double_click()
{
    on_double_click();

    DoubleClick({.Sender = this});
}

void widget::do_focus_gained()
{
    _flags.Focus = true;
    queue_redraw();

    on_focus_gained();

    FocusGained({.Sender = this});
}

void widget::do_focus_lost()
{
    _flags.Focus = false;
    queue_redraw();

    on_focus_lost();

    FocusLost({.Sender = this});
}

auto widget::attributes() const -> widget_attributes
{
    return {{"name", _name},
            {"orientation", bounds_orientation()},
            {"level", _level}};
}

auto widget::flags() -> widget_flags
{
    _flags.Disabled = !is_enabled();
    if (_flags.Disabled) {
        _flags.Active = false;
        _flags.Focus  = false;
        _flags.Hover  = false;
    }

    return _flags;
}

auto widget::bounds_orientation() const -> orientation
{
    return Bounds->width() >= Bounds->height() ? orientation::Horizontal : orientation::Vertical;
}

auto widget::is_inert() const -> bool
{
    return false;
}

void widget::activate()
{
    if (!_flags.Active) {
        _flags.Active = true;
        queue_redraw();
    }
}

void widget::deactivate()
{
    if (_flags.Active) {
        _flags.Active = false;
        queue_redraw();
    }
}

auto widget::styles() const -> style_collection const&
{
    return *_form->Styles;
}

void widget::reset_sub_style(isize idx, string const& styleClass, widget_flags flags)
{
    widget_style_selectors const selectors {
        .Class      = styleClass,
        .Flags      = flags,
        .Attributes = attributes(),
    };
    auto* subStyle {styles().get(selectors)};
    _subStyleTransitions[idx].reset(subStyle);
}

void widget::clear_sub_styles()
{
    _subStyleTransitions.clear();
}

auto widget::controls() const -> control_map const&
{
    return *_form->Controls;
}

}
