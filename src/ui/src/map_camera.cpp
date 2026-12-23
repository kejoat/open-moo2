// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/map_camera.hpp"

#include <algorithm>
#include <cstddef>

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

}  // namespace

// The scale at which everything fits, rounded up.
std::uint16_t whole_scale_for(const MapExtent& extent, const MapLayout& layout) noexcept {
    if (!sim::wide_galaxy(extent.width, extent.height)) {
        return extent.whole_scale;
    }
    const render::Size px = window_size(layout);
    return static_cast<std::uint16_t>(
        std::max((extent.width * 10 + px.w - 1) / px.w, (extent.height * 10 + px.h - 1) / px.h));
}

std::uint16_t scale_of(const MapCamera& camera, const MapExtent& extent) noexcept {
    const bool whole = camera.scale == 0 || (extent.whole_scale != 0 && camera.scale > extent.whole_scale);
    const std::uint16_t s = whole ? extent.whole_scale : camera.scale;
    return s == 0 ? std::uint16_t{10} : s;
}

// The galaxy position at the map window's corner.
render::Point view_corner(const MapCamera& camera, const MapExtent& extent, const MapLayout& layout) noexcept {
    const std::uint16_t scale = scale_of(camera, extent);
    if (scale == extent.whole_scale && !sim::wide_galaxy(extent.width, extent.height)) {
        // The whole galaxy fills the original's window: only the extra width is shared out. (Not from the extent, so a
        // save with unusual values looks the same as ever at 640 columns.)
        // Moved by a number of pixels that is a whole number of galaxy units, so every star and icon keeps its exact
        // distance to the others (rounding included).
        std::int32_t pixels = layout.extra() / 2;
        while (pixels * scale % 10 != 0) {
            --pixels;
        }
        return {-units(pixels, scale), 0};
    }
    const render::Size px = window_size(layout);
    return {corner_on_axis(camera.middle.x, units(px.w, scale), extent.width),
            corner_on_axis(camera.middle.y, units(px.h, scale), extent.height)};
}

// The zoom steps up to the whole galaxy.
std::vector<std::uint16_t> map_scales(std::uint16_t whole_scale) {
    std::vector<std::uint16_t> out;
    for (const std::uint16_t s : {std::uint16_t{10}, std::uint16_t{15}, std::uint16_t{20}, std::uint16_t{30}}) {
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

// Wheel, drag and arrow keys; true when the event moved or started to move the map.
bool MapNavigator::handle(const InputEvent& event, MapCamera& camera, const MapExtent& extent, const MapLayout& layout,
                          bool free_ground) {
    const render::ClipRect a = layout.area();
    const bool inside = event.pos.x >= a.x1 && event.pos.x <= a.x2 && event.pos.y >= a.y1 && event.pos.y <= a.y2;
    switch (event.type) {
        case InputEvent::Type::mouse_wheel:
            if (!inside) {
                return false;
            }
            OPENMOO2_LOG_TRACE("ui", "map: wheel zoom {}", event.wheel > 0 ? 1 : -1);
            camera = zoomed(camera, extent, layout, event.wheel > 0 ? 1 : -1, event.pos);
            return true;
        case InputEvent::Type::mouse_down:
            if (drag_ || !inside || (event.button == MouseButton::left && !free_ground)) {
                return false;
            }
            drag_ = Drag{event.button, event.pos};
            dragged_ = false;
            return true;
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
            if (!drag_ || drag_->button != event.button) {
                return false;
            }
            drag_.reset();
            return true;
        case InputEvent::Type::key_down:
            break;
    }
    render::Point by{};
    if (event.key == Key::left) {
        by.x = -kMapScrollStep;
    } else if (event.key == Key::right) {
        by.x = kMapScrollStep;
    } else if (event.key == Key::up) {
        by.y = -kMapScrollStep;
    } else if (event.key == Key::down) {
        by.y = kMapScrollStep;
    } else {
        return false;
    }
    camera = scrolled(camera, extent, layout, by);
    return true;
}

}  // namespace openmoo2::ui
