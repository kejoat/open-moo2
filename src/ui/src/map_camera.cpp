// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/map_camera.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <utility>

#include "openmoo2/core/log.hpp"
#include "openmoo2/sim/galaxy.hpp"

namespace openmoo2::ui {
namespace {

// Window size, pixels to galaxy units, the scale in use.
render::Size window_size(const MapLayout& layout) noexcept {
    const render::ClipRect a = layout.area();
    return {a.x2 - a.x1 + 1, a.y2 - a.y1 + 1};
}

std::int32_t units(std::int32_t pixels, std::uint16_t scale) noexcept {
    return pixels * scale / 10;
}

// Keeps one axis inside the galaxy, or centres a small galaxy.
std::int32_t corner_on_axis(std::int32_t middle, std::int32_t visible, std::int32_t size) noexcept {
    if (visible >= size) {
        return -((visible - size) / 2);
    }
    return std::clamp(middle - visible / 2, 0, size - visible);
}

// The camera that shows `corner` at the map window's corner, kept inside the galaxy.
MapCamera at_corner(render::Point corner, std::uint16_t scale, const MapExtent& extent,
                    const MapLayout& layout) noexcept {
    const render::Size px = window_size(layout);
    const std::int32_t w = units(px.w, scale);
    const std::int32_t h = units(px.h, scale);
    const render::Point kept{corner_on_axis(corner.x + w / 2, w, extent.width),
                             corner_on_axis(corner.y + h / 2, h, extent.height)};
    return {.scale = scale, .middle = {kept.x + w / 2, kept.y + h / 2}};
}

constexpr std::array<std::uint16_t, 4> kMapScales{10, 15, 20, 30};  // the original's

// The scale at which a galaxy of this size fits into the window, rounded up.
std::int32_t fitting_scale(const MapExtent& extent, render::Size window) noexcept {
    return std::max((extent.width * 10 + window.w - 1) / window.w, (extent.height * 10 + window.h - 1) / window.h);
}

std::uint16_t saved_scale_of(const MapExtent& extent) noexcept {
    return extent.saved_scale != 0 ? extent.saved_scale : extent.whole_scale;
}

// Pixels the whole galaxy of the original's shape takes: the original's window at the scale of the save.
render::Size whole_size(const MapExtent& extent, std::uint16_t scale) noexcept {
    const render::Size window = window_size(MapLayout{});
    const std::int32_t saved = saved_scale_of(extent);
    return {window.w * saved / scale, window.h * saved / scale};
}

}  // namespace

// The scale at which everything fits.
std::uint16_t whole_scale_for(const MapExtent& extent, const MapLayout& layout) noexcept {
    const render::Size px = window_size(layout);
    if (sim::wide_galaxy(extent.width, extent.height)) {
        // More rows never bring it closer than the original's closest scale: its pictures have no larger size.
        const std::int32_t at_480 = fitting_scale(extent, window_size(MapLayout::for_width(layout.width)));
        return static_cast<std::uint16_t>(
            std::max(fitting_scale(extent, px), std::min<std::int32_t>(at_480, kMapScales.front())));
    }
    const std::uint16_t saved = saved_scale_of(extent);
    if (layout.extra_rows() == 0) {
        return saved;
    }
    for (const std::uint16_t s : kMapScales) {
        if (s >= saved) {
            break;
        }
        const render::Size whole = whole_size(extent, s);
        if (whole.w <= px.w && whole.h <= px.h && fitting_scale(extent, px) <= s) {
            return s;
        }
    }
    return saved;
}

std::uint16_t scale_of(const MapCamera& camera, const MapExtent& extent) noexcept {
    const bool whole = camera.scale == 0 || (extent.whole_scale != 0 && camera.scale > extent.whole_scale);
    const std::uint16_t s = whole ? extent.whole_scale : camera.scale;
    return s == 0 ? std::uint16_t{10} : s;
}

// The galaxy position at the map window's corner.
render::Point view_corner(const MapCamera& camera, const MapExtent& extent, const MapLayout& layout) noexcept {
    const std::uint16_t scale = scale_of(camera, extent);
    const render::Size px = window_size(layout);
    if (scale == extent.whole_scale && !sim::wide_galaxy(extent.width, extent.height)) {
        // The whole galaxy fills the original's window: only the extra size is shared out. (Not from the extent, so a
        // save with unusual values looks the same as ever at 640x480.)
        // Moved by a number of pixels that is a whole number of galaxy units, so every star and icon keeps its exact
        // distance to the others (rounding included).
        const render::Size whole = whole_size(extent, scale);
        const auto start = [scale](std::int32_t room) {
            std::int32_t pixels = std::max(room, 0) / 2;
            while (pixels * scale % 10 != 0) {
                --pixels;
            }
            return -units(pixels, scale);
        };
        return {start(px.w - whole.w), start(px.h - whole.h)};
    }
    return {corner_on_axis(camera.middle.x, units(px.w, scale), extent.width),
            corner_on_axis(camera.middle.y, units(px.h, scale), extent.height)};
}

// The zoom steps up to the whole galaxy.
std::vector<std::uint16_t> map_scales(std::uint16_t whole_scale) {
    std::vector<std::uint16_t> out;
    for (const std::uint16_t s : kMapScales) {
        if (s < whole_scale) {
            out.push_back(s);
        }
    }
    out.push_back(whole_scale);
    return out;
}

// Zooms in steps, keeping the point under the pointer where it is.
MapCamera zoomed(const MapCamera& camera, const MapExtent& extent, const MapLayout& layout, std::int32_t steps,
                 render::Point at) noexcept {
    const std::vector<std::uint16_t> scales = map_scales(extent.whole_scale);
    const std::uint16_t old = scale_of(camera, extent);
    const auto found = std::ranges::find(scales, old);
    const auto index = static_cast<std::int32_t>(found - scales.begin()) - (found == scales.end() ? 1 : 0);
    const std::int32_t wanted = std::clamp(index - steps, 0, static_cast<std::int32_t>(scales.size()) - 1);
    const std::uint16_t scale = scales[static_cast<std::size_t>(wanted)];
    if (scale == old) {
        return camera;
    }
    if (scale == extent.whole_scale) {
        return {};
    }
    const render::ClipRect a = layout.area();
    const render::Point in{at.x - a.x1, at.y - a.y1};
    const render::Point corner = view_corner(camera, extent, layout);
    const render::Point under{corner.x + units(in.x, old), corner.y + units(in.y, old)};
    return at_corner({under.x - units(in.x, scale), under.y - units(in.y, scale)}, scale, extent, layout);
}

// Scrolls by pixels, not past the galaxy's edge.
MapCamera scrolled(const MapCamera& camera, const MapExtent& extent, const MapLayout& layout,
                   render::Point by) noexcept {
    const std::uint16_t scale = scale_of(camera, extent);
    if (scale == extent.whole_scale) {
        return camera;  // everything is visible
    }
    const render::Point corner = view_corner(camera, extent, layout);
    return at_corner({corner.x + units(by.x, scale), corner.y + units(by.y, scale)}, scale, extent, layout);
}

// The edge of the window the pointer touches.
render::Point edge_direction(render::Point at, render::Size area, std::int32_t margin) noexcept {
    if (at.x < 0 || at.y < 0 || at.x >= area.w || at.y >= area.h) {
        return {};
    }
    return {at.x < margin ? -1 : (at.x >= area.w - margin ? 1 : 0),
            at.y < margin ? -1 : (at.y >= area.h - margin ? 1 : 0)};
}

namespace {

// Pixels an arrow key scrolls; nothing for every other key.
render::Point arrow_step(Key key) noexcept {
    switch (key) {
        case Key::left:
            return {-kMapScrollStep, 0};
        case Key::right:
            return {kMapScrollStep, 0};
        case Key::up:
            return {0, -kMapScrollStep};
        case Key::down:
            return {0, kMapScrollStep};
        default:
            return {};
    }
}

bool inside_map(render::Point at, const MapLayout& layout) noexcept {
    const render::ClipRect a = layout.area();
    return at.x >= a.x1 && at.x <= a.x2 && at.y >= a.y1 && at.y <= a.y2;
}

}  // namespace

// A press that may start a drag, and its end.
bool MapNavigator::grab(const InputEvent& event, bool inside, bool free_ground) noexcept {
    if (drag_ || !inside || (event.button == MouseButton::left && !free_ground)) {
        return false;
    }
    drag_ = Drag{event.button, event.pos};
    dragged_ = false;
    return true;
}

bool MapNavigator::let_go(const InputEvent& event) noexcept {
    if (!drag_ || drag_->button != event.button) {
        return false;
    }
    drag_.reset();
    return true;
}

MapNavigator::Wish MapNavigator::read(const InputEvent& event, const MapLayout& layout, bool free_ground) {
    const bool inside = inside_map(event.pos, layout);
    switch (event.type) {
        case InputEvent::Type::mouse_wheel: {
            constexpr std::int32_t kParts = 120;
            return {.taken = inside, .wheel = event.wheel_part != 0 ? event.wheel_part : event.wheel * kParts};
        }
        case InputEvent::Type::mouse_down:
            return {.taken = grab(event, inside, free_ground)};
        case InputEvent::Type::mouse_move: {
            if (!drag_) {
                return {};
            }
            const render::Point last = std::exchange(drag_->last, event.pos);
            return {.taken = true, .by = {last.x - event.pos.x, last.y - event.pos.y}};
        }
        case InputEvent::Type::mouse_up:
            return {.taken = let_go(event)};
        case InputEvent::Type::key_down:
            break;
    }
    const render::Point by = arrow_step(event.key);
    return {.taken = !(by == render::Point{}), .by = by};
}

// Wheel, drag and arrow keys; true when the event moved or started to move the map.
bool MapNavigator::handle(const InputEvent& event, MapCamera& camera, const MapExtent& extent, const MapLayout& layout,
                          bool free_ground) {
    const bool inside = inside_map(event.pos, layout);
    switch (event.type) {
        case InputEvent::Type::mouse_wheel:
            if (!inside) {
                return false;
            }
            OPENMOO2_LOG_TRACE("ui", "map: wheel zoom {}", event.wheel > 0 ? 1 : -1);
            camera = zoomed(camera, extent, layout, event.wheel > 0 ? 1 : -1, event.pos);
            return true;
        case InputEvent::Type::mouse_down:
            return grab(event, inside, free_ground);
        case InputEvent::Type::mouse_move: {
            if (!drag_) {
                return false;
            }
            // The ground follows the pointer. A step too small for a whole galaxy unit waits for the next event.
            const std::uint16_t scale = scale_of(camera, extent);
            const render::Point by{drag_->last.x - event.pos.x, drag_->last.y - event.pos.y};
            if (units(by.x, scale) != 0 || units(by.y, scale) != 0) {
                const MapCamera before = camera;
                camera = scrolled(camera, extent, layout, by);
                dragged_ = dragged_ || !(camera == before);
                drag_->last = event.pos;
            }
            return true;
        }
        case InputEvent::Type::mouse_up:
            return let_go(event);
        case InputEvent::Type::key_down:
            break;
    }
    const render::Point by = arrow_step(event.key);
    if (by == render::Point{}) {
        return false;
    }
    camera = scrolled(camera, extent, layout, by);
    return true;
}

}  // namespace openmoo2::ui
