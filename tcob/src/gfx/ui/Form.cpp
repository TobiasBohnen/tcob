// Copyright (c) 2026 Tobias Bohnen
//
// This software is released under the MIT License.
// https://opensource.org/licenses/MIT

#include "tcob/gfx/ui/Form.hpp"

#include <algorithm>
#include <cassert>
#include <chrono>
#include <limits>
#include <memory>
#include <ranges>
#include <utility>
#include <vector>

#include "tcob/core/Common.hpp"
#include "tcob/core/Interfaces.hpp"
#include "tcob/core/Point.hpp"
#include "tcob/core/Property.hpp"
#include "tcob/core/Rect.hpp"
#include "tcob/core/ServiceLocator.hpp"
#include "tcob/core/Size.hpp"
#include "tcob/core/Transform.hpp"
#include "tcob/core/Vector.hpp"
#include "tcob/core/input/Input.hpp"
#include "tcob/gfx/RenderTarget.hpp"
#include "tcob/gfx/drawables/Drawable.hpp"
#include "tcob/gfx/ui/Style.hpp"
#include "tcob/gfx/ui/UI.hpp"
#include "tcob/gfx/ui/WidgetPainter.hpp"
#include "tcob/gfx/ui/widgets/ModalDialog.hpp"
#include "tcob/gfx/ui/widgets/Tooltip.hpp"
#include "tcob/gfx/ui/widgets/Widget.hpp"
#include "tcob/gfx/ui/widgets/WidgetContainer.hpp"

namespace tcob::ui {

using namespace std::chrono_literals;

constexpr static i32 overlayLayer {0};
constexpr static i32 tooltipLayer {1};
constexpr static i32 toastLayer {2};
constexpr static i32 modalLayer {3};
constexpr static i32 firstUILayer {modalLayer + 1};

////////////////////////////////////////////////////////////

form_base::form_base(string name, rect_f const& bounds)
    : entity {update_mode::Normal}
    , Bounds {bounds}
    , _renderer {_canvas}
    , _painter {std::make_unique<widget_painter>(_canvas)}
    , _name {std::move(name)}
{
    Bounds.Changed.connect([this](auto const&) { on_bounds_changed(); });
    _renderer.set_bounds(*Bounds);

    Styles.Changed.connect([this](auto const&) { on_styles_changed(); });

    Shader.Changed.connect([this](auto const& value) { _renderer.set_shader(value); });
}

form_base::~form_base() = default;

auto form_base::name() const -> string const&
{
    return _name;
}

auto form_base::bounds() const -> rect_f
{
    return Bounds;
}

auto form_base::top_widget() const -> widget*
{
    return _topWidget;
}

auto form_base::find_widget_at(point_i pos) const -> widget*
{
    // check toasts
    for (auto const& toast : _toasts) {
        if (!toast->hit_test(pos)) { continue; }
        if (auto* retValue {toast->find_child_at(pos)}) {
            return retValue;
        }
        return toast.get();
    }

    // check widgets
    auto*      modal {active_modal()};
    auto const widgets {modal ? modal->widgets() : get_layout()->widgets()};
    for (auto const& widget : widgets) { // ZORDER
        if (!widget->hit_test(pos)) { continue; }
        if (auto* container {dynamic_cast<widget_container*>(widget.get())}) {
            if (auto* retValue {container->find_child_at(pos)}) {
                return retValue;
            }
        }
        return widget.get();
    }

    return modal && modal->hit_test(pos) ? modal : nullptr;
}

auto form_base::find_widget_by_name(string const& name) const -> widget*
{
    for (auto const& widget : containers()) {
        if (widget->name() == name) { return widget.get(); }
        if (auto* container {dynamic_cast<widget_container*>(widget.get())}) {
            if (auto* retValue {container->find_child_by_name(name)}) {
                return retValue;
            }
        }
    }
    return nullptr;
}

auto form_base::all_widgets() const -> std::vector<widget*>
{
    std::vector<widget*> retValue;

    auto const collectWidgets {[&retValue](this auto&& self, widget_container const& container) -> void {
        for (auto const& widget : container.widgets()) {
            retValue.push_back(widget.get());
            if (auto* c {dynamic_cast<widget_container*>(widget.get())}) {
                self(*c);
            }
        }
    }};

    if (auto* modal {active_modal()}) {
        retValue.push_back(modal);
        collectWidgets(*modal);
    } else {
        for (auto const& widget : containers()) {
            retValue.push_back(widget.get());
            if (auto* container {dynamic_cast<widget_container*>(widget.get())}) {
                collectWidgets(*container);
            }
        }
    }
    return retValue;
}

void form_base::queue_redraw()
{
    for (auto const& widget : containers()) {
        widget->set_redraw(true);
    }
    invalidate_layout();
}

void form_base::invalidate_layout()
{
    _layoutDirty = true;
}

void form_base::push_modal(modal_dialog& dlg)
{
    auto it {std::ranges::find(_modals, &dlg)};
    if (it != _modals.end()) { _modals.erase(it); }

    _modals.push_back(&dlg);
    focus_widget(dlg);
    _topWidget = nullptr; // TODO: mouse left
}

void form_base::pop_modal(modal_dialog const& dlg)
{
    auto it {std::ranges::find(_modals, &dlg)};
    if (it != _modals.end()) {
        _modals.erase(it);
        if (auto* m {active_modal()}) {
            focus_widget(*m);
        }
        _topWidget = nullptr; // TODO: mouse left
    }
}

auto form_base::active_modal() const -> modal_dialog*
{
    return _modals.empty() ? nullptr : _modals.back();
}

void form_base::change_cursor_mode(cursor_mode mode)
{
    _lastCursor = mode;
    if (!Cursor) { return; }

    string newMode;
    string fallbackMode;
    switch (mode) {
    case cursor_mode::Default: newMode = "default"; break;
    case cursor_mode::Move:    newMode = "move"; break;
    case cursor_mode::W_Resize:
        newMode      = "w-resize";
        fallbackMode = "ew-resize";
        break;
    case cursor_mode::E_Resize:
        newMode      = "e-resize";
        fallbackMode = "ew-resize";
        break;
    case cursor_mode::N_Resize:
        newMode      = "n-resize";
        fallbackMode = "ns-resize";
        break;
    case cursor_mode::S_Resize:
        newMode      = "s-resize";
        fallbackMode = "ns-resize";
        break;
    case cursor_mode::SE_Resize:
        newMode      = "se-resize";
        fallbackMode = "nwse-resize";
        break;
    case cursor_mode::NW_Resize:
        newMode      = "nw-resize";
        fallbackMode = "nwse-resize";
        break;
    case cursor_mode::NE_Resize:
        newMode      = "ne-resize";
        fallbackMode = "nesw-resize";
        break;
    case cursor_mode::SW_Resize:
        newMode      = "sw-resize";
        fallbackMode = "nesw-resize";
        break;
    case cursor_mode::Grab:     newMode = "grab"; break;
    case cursor_mode::Grabbing: newMode = "grabbing"; break;
    case cursor_mode::Text:     newMode = "text"; break;
    case cursor_mode::Cell:     newMode = "cell"; break;
    case cursor_mode::User1:    newMode = "user1"; break;
    case cursor_mode::User2:    newMode = "user2"; break;
    case cursor_mode::User3:    newMode = "user3"; break;
    case cursor_mode::User4:    newMode = "user4"; break;
    case cursor_mode::User5:    newMode = "user5"; break;
    }

    if (Cursor->ActiveMode == newMode) { return; }
    if (!Cursor->has_mode(fallbackMode)) { fallbackMode = "default"; }
    if (!Cursor->has_mode(newMode)) { newMode = fallbackMode; }
    Cursor->ActiveMode = newMode;

    size_f const off {Cursor->bounds().Size};
    TooltipOffset = vec_f {off.Width, off.Height};
}

auto form_base::last_mouse_position() const -> point_i
{
    return _mousePos;
}

void form_base::on_tick()
{
    change_cursor_mode(_lastCursor);
}

void form_base::on_update(milliseconds deltaTime)
{
    auto const& widgets {containers()};

    // tooltip
    handle_tooltip(deltaTime);

    // update styles
    if (_layoutDirty) {
        // layout
        apply_layout();

        // containers
        for (auto const& container : widgets) {
            container->prepare_redraw();
        }

        // tooltips
        std::erase_if(_tooltips, [](auto const& tooltip) { return tooltip.expired(); });
        for (auto const& tooltip : _tooltips) {
            tooltip.lock()->prepare_redraw();
        }

        // toasts
        for (auto const& toast : _toasts) {
            toast->prepare_redraw();
        }

        // modal
        if (auto* modal {active_modal()}) {
            modal->prepare_redraw();
        }

        // re-hover
        on_mouse_hover({.Position = _mousePos});

        _layoutDirty = false;
        _canvasDirty = true;
    }

    // update widgets
    for (auto const& container : widgets) {
        container->update(deltaTime);
    }

    // update toasts
    std::erase_if(_toasts, [this](auto const& toast) {
        if (!toast->_done) { return false; }
        if (toast->is_ancestor_of(_topWidget)) { _topWidget = nullptr; }
        if (toast->is_ancestor_of(_focusWidget)) { _focusWidget = nullptr; }
        return true;
    });
    for (auto const& toast : _toasts) {
        toast->update(deltaTime);
    }

    // update modal
    if (auto* modal {active_modal()}) {
        modal->update(deltaTime);
    }
}

auto form_base::can_draw() const -> bool
{
    return true;
}

void form_base::on_draw_to(gfx::render_target& target, transform const& xform)
{
    size_i const size {size_i {Bounds->Size}};

    auto const widgets {get_layout()->widgets()};
    auto const layerCount {static_cast<i32>(widgets.size())};

    // ui
    // redraw
    if (_canvasDirty) {
        i32 i {0};
        for (auto const& container : widgets | std::views::reverse) { // ZORDER
            if (container->needs_redraw()) {
                _canvas.begin_frame(size, 1.0f, firstUILayer + i);
                container->draw(*_painter);
                _canvas.end_frame();
            }
            ++i;
        }

        _canvas.begin_frame(size, 1.0f, overlayLayer);
        DrawOverlay(*_painter);
        _canvas.end_frame();

        _canvasDirty = false;
    }

    // render
    for (i32 j {0}; j < layerCount; ++j) {
        _renderer.queue_layer(firstUILayer + j);
    }

    // overlay
    _renderer.queue_layer(overlayLayer);

    // tooltip
    if (_isTooltipVisible && _topWidget && _topWidget->Tooltip) {
        auto ttBounds {*_topWidget->Tooltip->Bounds};
        ttBounds.Position = point_f {_mousePos} - vec_f {Bounds->Position.X, Bounds->Position.Y} + TooltipOffset;
        if (ttBounds.right() > Bounds->right()) { ttBounds.Position.X -= ttBounds.width() + TooltipOffset.X; }
        if (ttBounds.bottom() > Bounds->bottom()) { ttBounds.Position.Y -= ttBounds.height() + TooltipOffset.Y; }
        _topWidget->Tooltip->Bounds = ttBounds;

        _canvas.begin_frame(size, 1.0f, tooltipLayer);
        _topWidget->Tooltip->set_redraw(true);
        _topWidget->Tooltip->draw(*_painter);
        _canvas.end_frame();
        _renderer.queue_layer(tooltipLayer);
    }

    // toasts
    if (!_toasts.empty()) {
        _canvas.begin_frame(size, 1.0f, toastLayer);
        for (auto const& toast : _toasts) {
            toast->set_redraw(true);
            toast->draw(*_painter);
        }
        _canvas.end_frame();
        _renderer.queue_layer(toastLayer);
    }

    // modal
    if (auto* modal {active_modal()}) {
        if (modal->needs_redraw()) {
            _canvas.begin_frame(size, 1.0f, modalLayer);
            for (auto* m : _modals) {
                m->set_redraw(true);
                m->draw(*_painter);
            }
            _canvas.end_frame();
        }
        _renderer.queue_layer(modalLayer);
    }

    _renderer.render_to_target(target, xform);
}

auto form_base::focused_widget() const -> widget* { return _focusWidget; }

void form_base::focus_widget(widget& newFocus)
{
    if (&newFocus == _focusWidget) { return; }

    _currentTabIndex = -1;
    _injector.on_focus_lost(_focusWidget);

    _focusWidget = &newFocus;

    if (_focusWidget) {
        if (_focusWidget->is_inert()) {
            _focusWidget = nullptr;
            return;
        }

        auto* layout {get_layout()};
        if (layout->allows_move()) {
            layout->bring_to_front(*_focusWidget->top_level_widget());
        }

        _currentTabIndex = _focusWidget->TabStop->Index;
        _injector.on_focus_gained(_focusWidget);
    }
}

void form_base::clear_focus() { _focusWidget = nullptr; }

void form_base::on_key_down(input::keyboard::event const& ev)
{
    hide_tooltip();

    using namespace tcob::enum_ops;

    if (ev.KeyCode == Controls->TabKey) {
        handle_tab(ev);
    } else if (ev.KeyMods.is_down(Controls->CutCopyPasteMod) && ev.KeyCode == Controls->PasteKey) {
        input::keyboard::text_input_event tev;
        tev.Text = locate_service<input::system>().clipboard().get_text();
        if (!tev.Text.empty()) {
            _injector.on_text_input(_focusWidget, tev);
            ev.Handled = true;
        }
    } else if (!ev.Keyboard->is_key_down(Controls->ActivateKey) && _focusWidget) {
        handle_nav(ev);
    }

    if (!ev.Handled) {
        _injector.on_key_down(_focusWidget, ev);
    }
}

void form_base::on_key_up(input::keyboard::event const& ev)
{
    hide_tooltip();
    _injector.on_key_up(_focusWidget, ev);
}

void form_base::on_mouse_motion(input::mouse::motion_event const& ev)
{
    _mousePos = ev.Position;

    on_mouse_hover(ev);
    if (_isLButtonDown) { // TODO: add drag origin
        _injector.on_mouse_drag(_focusWidget, ev);
    }
}

void form_base::on_mouse_hover(input::mouse::motion_event const& ev)
{
    auto* newTop {find_widget_at(ev.Position)};

    if (newTop && newTop->is_inert()) { // inert top
        _injector.on_mouse_leave(_topWidget);
        _topWidget = nullptr;
        return;
    }

    if (newTop != _topWidget && !_isLButtonDown) {
        hide_tooltip();
        _injector.on_mouse_leave(_topWidget);
        _topWidget = newTop;
        _injector.on_mouse_enter(_topWidget);
        change_cursor_mode(_topWidget ? _topWidget->Cursor : cursor_mode::Default);
    } else {
        _injector.on_mouse_hover(_topWidget, ev);
    }
}

void form_base::on_mouse_button_down(input::mouse::button_event const& ev)
{
    hide_tooltip();

    if (_topWidget) {
        focus_widget(*_topWidget);
    } else {
        clear_focus();
    }

    if (!_focusWidget) { return; }
    _injector.on_mouse_button_down(_focusWidget, ev);

    if (ev.Button == Controls->PrimaryMouseButton) {
        _isLButtonDown = true;
    } else if (ev.Button == Controls->SecondaryMouseButton) {
        _isRButtonDown = true;
    }
}

void form_base::on_mouse_button_up(input::mouse::button_event const& ev)
{
    hide_tooltip();

    if (!_focusWidget) { return; }
    _injector.on_mouse_button_up(_focusWidget, ev);

    if (ev.Button == Controls->PrimaryMouseButton) {
        _isLButtonDown = false;

        if (_topWidget == _focusWidget) {
            _injector.on_click(_focusWidget);

            if (ev.Clicks == 1) {
                _clickPos = ev.Position;
            } else if (ev.Clicks == 2 && _clickPos.distance_to(ev.Position) <= 5) {
                _injector.on_double_click(_focusWidget);
            }

            ev.Handled = true;
        }

    } else if (ev.Button == Controls->SecondaryMouseButton) {
        _isRButtonDown = false;
    }
}

void form_base::on_mouse_wheel(input::mouse::wheel_event const& ev)
{
    hide_tooltip();

    if (_topWidget) {
        _injector.on_mouse_wheel(_topWidget, ev);
    } else if (_focusWidget) {
        _injector.on_mouse_wheel(_focusWidget, ev);
    }
}

void form_base::on_controller_axis_motion(input::controller::axis_event const& /*ev*/)
{
}

void form_base::on_controller_button_down(input::controller::button_event const& ev)
{
    hide_tooltip();
    if (!ev.Controller->is_button_pressed(Controls->ActivateButton) && _focusWidget) {
        if (ev.Button == Controls->NavLeftButton) {
            ev.Handled = focus_nav_target(_focusWidget->name(), direction::Left);
        } else if (ev.Button == Controls->NavRightButton) {
            ev.Handled = focus_nav_target(_focusWidget->name(), direction::Right);
        } else if (ev.Button == Controls->NavDownButton) {
            ev.Handled = focus_nav_target(_focusWidget->name(), direction::Down);
        } else if (ev.Button == Controls->NavUpButton) {
            ev.Handled = focus_nav_target(_focusWidget->name(), direction::Up);
        }
    } else {
        _injector.on_controller_button_down(_focusWidget, ev);
    }
}

void form_base::on_controller_button_up(input::controller::button_event const& ev)
{
    hide_tooltip();
    _injector.on_controller_button_up(_focusWidget, ev);
}

void form_base::on_bounds_changed()
{
    _renderer.set_bounds(*Bounds);

    queue_redraw();
    on_styles_changed();
}

void form_base::on_visibility_changed()
{
    _isLButtonDown = false;
    _isRButtonDown = false;

    if (!is_visible()) {
        clear_focus();
        if (_topWidget) {
            _injector.on_mouse_leave(_topWidget);
            _topWidget = nullptr;
        }
    }
}

void form_base::on_text_input(input::keyboard::text_input_event const& ev)
{
    _injector.on_text_input(_focusWidget, ev);
}

void form_base::handle_tab(input::keyboard::event const& ev)
{
    static auto const findNext {[](std::vector<widget*> const& vec, i32 currentTabIndex) -> widget* {
        widget* retValue {nullptr};
        i32     lowestHigherValue {std::numeric_limits<i32>::max()};
        for (auto* widget : vec) {
            if (widget->can_tab_stop(lowestHigherValue, currentTabIndex)) {
                lowestHigherValue = widget->TabStop->Index;
                retValue          = widget;
            }
        }
        return retValue;
    }};

    static auto const findPrev {[](std::vector<widget*> const& vec, i32 currentTabIndex) -> widget* {
        widget* retValue {nullptr};
        i32     highestLowerValue {std::numeric_limits<i32>::min()};
        for (auto* widget : vec) {
            if (widget->can_tab_stop(currentTabIndex, highestLowerValue)) {
                highestLowerValue = widget->TabStop->Index;
                retValue          = widget;
            }
        }
        return retValue;
    }};

    auto const vec {all_widgets()};

    ev.Handled = true;

    if (ev.KeyMods.is_down(Controls->TabMod)) {
        // shift tab
        widget* nextWidget {findPrev(vec, _currentTabIndex)};
        if (!nextWidget) {
            _currentTabIndex = std::numeric_limits<i32>::max();
            nextWidget       = findPrev(vec, _currentTabIndex);
        }
        if (nextWidget) { focus_widget(*nextWidget); }
    } else {
        // tab
        widget* nextWidget {findNext(vec, _currentTabIndex)};
        if (!nextWidget) {
            _currentTabIndex = -1;
            nextWidget       = findNext(vec, _currentTabIndex);
        }
        if (nextWidget) { focus_widget(*nextWidget); }
    }
}

void form_base::handle_nav(input::keyboard::event const& ev)
{
    if (Controls->NavLeftKeys.contains(ev.KeyCode)) {
        ev.Handled = focus_nav_target(_focusWidget->name(), direction::Left);
    } else if (Controls->NavRightKeys.contains(ev.KeyCode)) {
        ev.Handled = focus_nav_target(_focusWidget->name(), direction::Right);
    } else if (Controls->NavDownKeys.contains(ev.KeyCode)) {
        ev.Handled = focus_nav_target(_focusWidget->name(), direction::Down);
    } else if (Controls->NavUpKeys.contains(ev.KeyCode)) {
        ev.Handled = focus_nav_target(_focusWidget->name(), direction::Up);
    }
}

auto form_base::focus_nav_target(string const& widget, direction dir) -> bool
{
    if (!NavMap->contains(widget)) { return false; }

    string navTarget;
    switch (dir) {
    case direction::Left:  navTarget = NavMap->at(widget).Left; break;
    case direction::Right: navTarget = NavMap->at(widget).Right; break;
    case direction::Up:    navTarget = NavMap->at(widget).Up; break;
    case direction::Down:  navTarget = NavMap->at(widget).Down; break;
    case direction::None:  break;
    }

    if (!navTarget.empty()) {
        if (auto* target {find_widget_by_name(navTarget)}) {
            focus_widget(*target);
            return true;
        }
    }

    return false;
}

void form_base::on_styles_changed()
{
    _layoutDirty = true;
    for (auto const& container : containers()) {
        container->on_styles_changed();
    }

    for (auto const& tt : _tooltips) {
        if (tt.expired()) { continue; }
        auto tooltip {tt.lock()};

        widget_style_selectors const ttNewSelectors {
            .Class      = tooltip->Class,
            .Flags      = tooltip->flags(),
            .Attributes = tooltip->attributes(),
        };
        auto* style {dynamic_cast<widget_style*>(Styles->get(ttNewSelectors))};
        assert(style);
        tooltip->_transition.reset(style);
        tooltip->on_styles_changed();
    }

    for (auto const& tt : _toasts) {
        auto& toast {*tt};

        widget_style_selectors const ttNewSelectors {
            .Class      = toast.Class,
            .Flags      = toast.flags(),
            .Attributes = toast.attributes(),
        };
        auto* style {dynamic_cast<widget_style*>(Styles->get(ttNewSelectors))};
        assert(style);
        toast._transition.reset(style);
        toast.on_styles_changed();
    }
}

void form_base::handle_tooltip(milliseconds deltaTime)
{
    if (!_topWidget) { return; }

    _mouseOverTime += deltaTime;

    auto const shouldTooltip {[this] {
        if (_isTooltipVisible) { return false; }
        if (locate_service<input::system>().InputMode != input::mode::KeyboardMouse) { return false; }

        bool const hasTooltip {_topWidget && _topWidget->Tooltip};
        bool const isTopFocused {_topWidget && _topWidget->is_focused()};
        bool const isMouseButtonDown {_isLButtonDown || _isRButtonDown};

        if (hasTooltip && !isTopFocused && !isMouseButtonDown) {
            return _mouseOverTime > _topWidget->Tooltip->Delay;
        }

        return false;
    }};
    if (shouldTooltip()) {
        _topWidget->Tooltip->on_tooltip(_topWidget);
        _isTooltipVisible = true;
    }

    if (_isTooltipVisible) {
        _topWidget->Tooltip->update(deltaTime);
    }
}

void form_base::hide_tooltip()
{
    _mouseOverTime    = 0ms;
    _isTooltipVisible = false;
}
}
