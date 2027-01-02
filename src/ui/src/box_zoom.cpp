// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Small boxes drawn enlarged on a big canvas.
#include "openmoo2/ui/box_zoom.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <vector>

namespace openmoo2::ui {
namespace {

// The screens that may be enlarged and the largest factor.
constexpr std::array<std::string_view, 26> kBoxes{
    "help-box",       "confirm-box",   "notice-box",     "warning-box",   "key-help",       "tax-box",
    "freighter-box",  "planet-choice", "leader-notice",  "research-help", "combat-report",  "battle-attacked",
    "tactical-board", "titled-box",    "summary-box",    "scrap-report",  "bombing-report", "run-turns",
    "garrison-box",   "leader-offer",  "monster-demand", "choice-box",    "portrait-box",   "campaign-result",
    "delete-box",     "mod-orders"};

constexpr std::int32_t kMostFactor = 3;

// Marks the pixels of `box` the box did not change that reach the rectangle's edge: its see-through corners, where the
// screen below is meant to show at its own size (#413). `untouched` tells whether a pixel was left as it was.
std::vector<std::uint8_t> outside_of(render::Rect box, const std::function<bool(render::Point)>& untouched) {
    std::vector<std::uint8_t> out(static_cast<std::size_t>(box.w) * static_cast<std::size_t>(box.h), 0);
    std::vector<render::Point> open;
    const auto visit = [&](std::int32_t x, std::int32_t y) {
        if (x < 0 || y < 0 || x >= box.w || y >= box.h) {
            return;
        }
        std::uint8_t& mark = out[static_cast<std::size_t>((y * box.w) + x)];
        if (mark == 0 && untouched({box.x + x, box.y + y})) {
            mark = 1;
            open.push_back({x, y});
        }
    };
    for (std::int32_t x = 0; x < box.w; ++x) {
        visit(x, 0);
        visit(x, box.h - 1);
    }
    for (std::int32_t y = 0; y < box.h; ++y) {
        visit(0, y);
        visit(box.w - 1, y);
    }
    while (!open.empty()) {
        const render::Point p = open.back();
        open.pop_back();
        visit(p.x - 1, p.y);
        visit(p.x + 1, p.y);
        visit(p.x, p.y - 1);
        visit(p.x, p.y + 1);
    }
    return out;
}

}  // namespace

// See the header.
bool is_zoomable_box(std::string_view screen) noexcept {
    return std::ranges::find(kBoxes, screen) != kBoxes.end();
}

// The factor and place of the enlarged box, if at least 2 fits.
std::optional<BoxZoom> zoom_for(render::Rect box, render::Size picture) noexcept {
    if (box.w <= 0 || box.h <= 0) {
        return std::nullopt;
    }
    const std::int32_t factor = std::min({picture.w / box.w, picture.h / box.h, kMostFactor});
    if (factor < 2) {
        return std::nullopt;
    }
    const std::int32_t w = box.w * factor;
    const std::int32_t h = box.h * factor;
    return BoxZoom{.box = box,
                   .dest = {std::clamp(box.x + box.w / 2 - w / 2, 0, picture.w - w),
                            std::clamp(box.y + box.h / 2 - h / 2, 0, picture.h - h), w, h},
                   .factor = factor};
}

// Finds what the box painted and draws it enlarged over the screen below.
std::optional<BoxZoom> draw_zoomed_box(Surface& surface, const std::function<void(Surface&)>& draw, ZoomCopy copy) {
    const Surface below = surface;
    // Drawn twice, over pictures that differ in every pixel: what is equal afterwards, the box has painted.
    Surface other = surface;
    for (std::int32_t y = 0; y < surface.height(); ++y) {
        for (std::int32_t x = 0; x < other.width(); ++x) {
            other.pixels().put({x, y}, static_cast<std::uint8_t>(other.pixels().at({x, y}) ^ 1U));
        }
    }
    draw(surface);
    draw(other);
    std::int32_t left = surface.width();
    std::int32_t top = surface.height();
    std::int32_t right = -1;
    std::int32_t bottom = -1;
    for (std::int32_t y = 0; y < surface.height(); ++y) {
        for (std::int32_t x = 0; x < surface.width(); ++x) {
            if (surface.pixels().at({x, y}) == other.pixels().at({x, y})) {
                left = std::min(left, x);
                right = std::max(right, x);
                top = std::min(top, y);
                bottom = std::max(bottom, y);
            }
        }
    }
    const auto zoom = zoom_for({left, top, right - left + 1, bottom - top + 1}, surface.pixels().size());
    if (!zoom) {
        return std::nullopt;
    }
    const Surface drawn = surface;
    surface.pixels() = below.pixels();
    const std::vector<std::uint8_t> outside = outside_of(zoom->box, [&](render::Point p) {
        return drawn.pixels().at(p) == below.pixels().at(p) &&
               other.pixels().at(p) == static_cast<std::uint8_t>(below.pixels().at(p) ^ 1U);
    });
    for (std::int32_t y = 0; y < zoom->dest.h; ++y) {
        for (std::int32_t x = 0; x < zoom->dest.w; ++x) {
            const render::Point from{zoom->box.x + x / zoom->factor, zoom->box.y + y / zoom->factor};
            const auto in_box = static_cast<std::size_t>((y / zoom->factor * zoom->box.w) + (x / zoom->factor));
            const bool wanted =
                copy == ZoomCopy::box ? outside[in_box] == 0 : drawn.pixels().at(from) == other.pixels().at(from);
            if (wanted) {
                surface.pixels().put({zoom->dest.x + x, zoom->dest.y + y}, drawn.pixels().at(from));
            }
        }
    }
    return zoom;
}

// The box's own point under a point of the enlarged one.
render::Point zoom_source(const BoxZoom& zoom, render::Point at) noexcept {
    if (!zoom.dest.contains(at)) {
        return at;
    }
    return {zoom.box.x + (at.x - zoom.dest.x) / zoom.factor, zoom.box.y + (at.y - zoom.dest.y) / zoom.factor};
}

}  // namespace openmoo2::ui
