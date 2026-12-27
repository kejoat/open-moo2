// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/map_zoom.hpp"

#include <algorithm>
#include <cmath>

#include "openmoo2/ui/colour_finder.hpp"
#include "openmoo2/ui/map_layout.hpp"

namespace openmoo2::ui {
namespace {

constexpr std::int32_t kWindowW = 506;  // pixels the original counts with
constexpr std::int32_t kWindowH = 400;
constexpr std::int32_t kOrigin = 21;        // screen position of the view's corner
constexpr std::int32_t kFirst = 22;         // first column and row of the map window
constexpr std::int32_t kZoomedOffset = 22;  // every starfield offset after zooming in
constexpr std::int32_t kGlide = 50;         // galaxy units per step of a moving view

// Pixels to galaxy units, and a value wrapped into a range.
std::int32_t units(std::int32_t pixels, std::uint16_t scale) noexcept {
    return pixels * scale / 10;
}

std::int32_t wrapped(std::int32_t value, std::int32_t size) noexcept {
    return (value < 0 ? value + size : value) % size;
}

// The view moved by (dx, dy): the layers follow with one, two and four times the distance, always in the same
// direction.
void drift(std::array<render::Point, 3>& layers, std::int32_t dx, std::int32_t dy) noexcept {
    std::int32_t factor = 1;
    for (render::Point& layer : layers) {
        layer.x = wrapped(layer.x + std::abs(dx) * factor, kScreenSize.w);
        layer.y = wrapped(layer.y + std::abs(dy) * factor, kScreenSize.h);
        factor *= 2;
    }
}

}  // namespace

// The scale a zoom step leads to.
std::uint16_t zoom_step_scale(std::int32_t step, std::uint16_t whole_scale) noexcept {
    constexpr std::array<std::uint16_t, 4> kScales{10, 15, 20, 30};
    return std::min(kScales[static_cast<std::size_t>(std::clamp(step, 0, 3))], whole_scale);
}

// The rectangle a zoom in would show, under the pointer.
render::ClipRect zoom_frame(render::Point pointer, std::uint16_t from, std::uint16_t to) noexcept {
    constexpr std::int32_t kRightTest = 535;
    constexpr std::int32_t kRight = 526;
    constexpr std::int32_t kBottomTest = 419;
    constexpr std::int32_t kBottom = 420;
    const std::int32_t over = std::max<std::int32_t>(from, 1);
    const std::int32_t w = to * kWindowW / over;
    const std::int32_t h = to * kWindowH / over;
    std::int32_t x = std::max(pointer.x, kFirst);
    std::int32_t y = std::max(pointer.y, kFirst);
    if (x + w > kRightTest) {
        x = kRight - w;
    }
    if (y + h > kBottomTest) {
        y = kBottom - h;
    }
    return {x, y, x + w, y + h};
}

// The view after a zoom into the rectangle.
MapZoomView zoomed_into(const MapZoomView& view, const render::ClipRect& frame, std::uint16_t from,
                        std::uint16_t to) noexcept {
    MapZoomView out = view;
    out.corner = {view.corner.x + units(frame.x1 - kOrigin, from), view.corner.y + units(frame.y1 - kOrigin, from)};
    out.scale = to;
    out.starfield.fill({kZoomedOffset, kZoomedOffset});
    return out;
}

// The view after zooming back out.
MapZoomView zoomed_back(const MapZoomView& view, std::uint16_t to, std::uint16_t whole_scale,
                        std::int32_t steps) noexcept {
    MapZoomView out = view;
    const auto axis = [&](std::int32_t corner, std::int32_t window) {
        const std::int32_t most = (whole_scale - to) * window / 10;
        return std::max(std::min(corner - steps * window / 4, most), 0);
    };
    out.corner = to == whole_scale ? render::Point{}
                                   : render::Point{axis(view.corner.x, kWindowW), axis(view.corner.y, kWindowH)};
    out.scale = to == whole_scale ? std::uint16_t{0} : to;
    if (to == whole_scale) {
        out.starfield = {};
    }
    drift(out.starfield, view.corner.x, view.corner.y);  // by the old corner, not by the way moved
    return out;
}

// The view after centring on a point, gliding in steps.
MapZoomView recentred(const MapZoomView& view, render::Point pointer, const MapExtent& extent) noexcept {
    if (view.scale == 0) {
        return view;
    }
    const auto axis = [&](std::int32_t corner, std::int32_t pixel, std::int32_t window, std::int32_t size) {
        const std::int32_t wanted = corner + units(pixel - kFirst, view.scale) - units(window / 2, view.scale);
        // A wide galaxy of the Remake can be lower than the window: it stays at the top.
        return std::max(std::min(wanted, size - units(window, view.scale)), 0);
    };
    const render::Point to{axis(view.corner.x, pointer.x, kWindowW, extent.width),
                           axis(view.corner.y, pointer.y, kWindowH, extent.height)};
    const auto distance = [&](render::Point from) {
        const double dx = to.x - from.x;
        const double dy = to.y - from.y;
        return static_cast<std::int32_t>(std::sqrt(dx * dx + dy * dy));
    };
    MapZoomView out = view;
    const std::int32_t way = distance(view.corner);
    if (way <= kGlide) {
        out.corner = to;
        return out;
    }
    // A longer way goes in steps of 50 units; what is left after the last whole step is not moved any more.
    const std::int32_t count = way / kGlide;
    for (std::int32_t k = 0; k < count; ++k) {
        drift(out.starfield, (to.x - out.corner.x) / count, (to.y - out.corner.y) / count);
        const std::int32_t left = std::max(distance(out.corner), 1);
        if (left <= kGlide) {
            out.corner = to;
            break;
        }
        out.corner.x += (to.x - out.corner.x) * kGlide / left;
        out.corner.y += (to.y - out.corner.y) * kGlide / left;
    }
    return out;
}

// The view with a star in its middle; the starfield follows in one step.
MapZoomView centred_at(const MapZoomView& view, render::Point at, const MapExtent& extent) noexcept {
    if (view.scale == 0) {
        return view;
    }
    const auto axis = [&](std::int32_t middle, std::int32_t window, std::int32_t size) {
        return std::max(std::min(middle - units(window / 2, view.scale), size - units(window, view.scale)), 0);
    };
    MapZoomView out = view;
    out.corner = {axis(at.x, kWindowW, extent.width), axis(at.y, kWindowH, extent.height)};
    drift(out.starfield, out.corner.x - view.corner.x, out.corner.y - view.corner.y);
    return out;
}

// Darkens the map outside the rectangle and draws its moving frame.
void draw_zoom_frame(Surface& surface, const render::ClipRect& frame, std::uint8_t phase,
                     const formats::Vga6Palette* left) {
    const render::ClipRect area = MapLayout::for_canvas(surface.pixels().size()).area();
    surface.clear_clip();
    // Darkened colours are looked for among the left ones, too; on the screen those entries show them then.
    if (left != nullptr) {
        surface.set_palette(*left);
    }
    const formats::Vga6Palette& palette = surface.palette();
    const ColourFinder finder(palette);
    std::array<std::uint8_t, 256> half{};
    for (std::size_t i = 0; i < half.size(); ++i) {
        half[i] =
            finder.closest({static_cast<std::uint8_t>(palette[i].r / 2), static_cast<std::uint8_t>(palette[i].g / 2),
                            static_cast<std::uint8_t>(palette[i].b / 2)});
    }
    // The original darkens the whole window except its last column and copies the frame's inside back with colour 0
    // transparent, so the empty space there stays dark (a very dark green: the search never finds colour 0).
    for (std::int32_t y = area.y1; y <= area.y2; ++y) {
        for (std::int32_t x = area.x1; x < area.x2; ++x) {
            const std::uint8_t c = surface.pixels().at({x, y});
            if (c == 0 || x < frame.x1 || x > frame.x2 || y < frame.y1 || y > frame.y2) {
                surface.pixels().put({x, y}, half[c]);
            }
        }
    }
    // Three nested rectangles; the middle one runs against the others.
    constexpr std::array<std::uint8_t, 8> kPattern{12, 12, 16, 19, 19, 16, 12, 12};
    const std::int32_t middle = std::max(7 - static_cast<std::int32_t>(phase), 0);
    for (std::int32_t k = 0; k < 3; ++k) {
        const std::int32_t first = k == 1 ? middle : phase;
        const auto colour = [&](std::int32_t n) { return kPattern[static_cast<std::size_t>((first + n) & 7)]; };
        const render::ClipRect r{frame.x1 + k, frame.y1 + k, frame.x2 - k, frame.y2 - k};
        for (std::int32_t n = 0; n <= r.x2 - r.x1; ++n) {
            surface.pixels().put({r.x1 + n, r.y1}, colour(n));
        }
        for (std::int32_t n = 0; n <= r.y2 - r.y1; ++n) {
            surface.pixels().put({r.x2, r.y1 + n}, colour(n));
        }
        for (std::int32_t n = 0; n <= r.x2 - r.x1; ++n) {
            surface.pixels().put({r.x1 + n, r.y2}, colour(n));
        }
        for (std::int32_t n = 0; n <= r.y2 - r.y1; ++n) {
            surface.pixels().put({r.x1, r.y1 + n}, colour(n));
        }
    }
}

}  // namespace openmoo2::ui
