// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/map_glide.hpp"

#include <algorithm>
#include <array>
#include <cmath>

namespace openmoo2::ui {
namespace {

// Strength of the spring per tick (60 a second): one notch takes about 16 ticks, the last ones too
// small to see.
constexpr double kPull = 0.5;
// Closer to the goal than this (as a logarithm) the view is there: half a pixel at the window's edge.
constexpr double kArrived = 0.001;
constexpr double kSame = 1e-9;  // scales nearer than this part are equal

// Size of the map window in pixels.
FinePoint window_of(const MapLayout& layout) noexcept {
    const render::ClipRect a = layout.area();
    return {static_cast<double>(a.x2 - a.x1 + 1), static_cast<double>(a.y2 - a.y1 + 1)};
}

double whole_of(const MapExtent& extent) noexcept {
    return static_cast<double>(std::max<std::uint16_t>(extent.whole_scale, 1));
}

double closest_of(const MapExtent& extent) noexcept {
    return std::min(kClosestFineScale, whole_of(extent));
}

}  // namespace

FinePoint fine_corner(const FineView& view, const MapLayout& layout) noexcept {
    const FinePoint px = window_of(layout);
    return {view.x - px.x * view.scale / 20.0, view.y - px.y * view.scale / 20.0};
}

FineView fine_view(const MapCamera& camera, const MapExtent& extent, const MapLayout& layout) noexcept {
    if (camera.fine) {
        return kept_inside(*camera.fine, extent, layout);
    }
    // The middle of what the stepped camera shows.
    const auto scale = static_cast<double>(scale_of(camera, extent));
    const render::Point corner = view_corner(camera, extent, layout);
    const FinePoint px = window_of(layout);
    return {.scale = scale, .x = corner.x + px.x * scale / 20.0, .y = corner.y + px.y * scale / 20.0};
}

bool shows_whole(const FineView& view, const MapExtent& extent) noexcept {
    return view.scale >= whole_of(extent) * (1.0 - kSame);
}

MapCamera fine_camera(const FineView& view, const MapExtent& extent) noexcept {
    if (shows_whole(view, extent)) {
        return {};
    }
    // The stepped fields follow, for everybody who only asks whether and where the map is zoomed.
    return {.scale = static_cast<std::uint16_t>(std::max(std::lround(view.scale), 1L)),
            .middle = {static_cast<std::int32_t>(std::lround(view.x)), static_cast<std::int32_t>(std::lround(view.y))},
            .fine = view};
}

MapCamera stepped_camera(const MapCamera& camera, const MapExtent& extent, const MapLayout& layout) noexcept {
    if (!camera.fine) {
        return camera;
    }
    const FineView view = kept_inside(*camera.fine, extent, layout);
    std::uint16_t best = extent.whole_scale;
    const auto away = [&](std::uint16_t s) { return std::abs(std::log(view.scale / static_cast<double>(s))); };
    for (const std::uint16_t s : map_scales(extent.whole_scale)) {
        if (away(s) < away(best)) {
            best = s;
        }
    }
    if (best == extent.whole_scale) {
        return {};
    }
    return {.scale = best, .middle = camera.middle};
}

FineView kept_inside(FineView view, const MapExtent& extent, const MapLayout& layout) noexcept {
    const double whole = whole_of(extent);
    view.scale = std::clamp(view.scale, closest_of(extent), whole);
    const render::Point start = view_corner({}, extent, layout);
    const FinePoint px = window_of(layout);
    const auto axis = [&](double middle, double pixels, std::int32_t whole_corner, std::int32_t size) {
        // The corner may lie as many pixels before the galaxy, or its far end behind the galaxy's, as in the whole
        // view.
        const double part = view.scale / whole;
        const double least = whole_corner * part;
        const double most = size - (size - whole_corner) * part;
        const double half = pixels * view.scale / 20.0;
        return std::clamp(middle - half, least, std::max(least, most)) + half;
    };
    view.x = axis(view.x, px.x, start.x, extent.width);
    view.y = axis(view.y, px.y, start.y, extent.height);
    return view;
}

double next_stop(double scale, int direction, const MapExtent& extent) noexcept {
    constexpr double kNear = 1.02;  // a stop this close counts as reached
    constexpr std::array<double, 6> kStops{5.0, 7.0, 10.0, 15.0, 20.0, 30.0};
    const double closest = closest_of(extent);
    const double whole = whole_of(extent);
    double best = direction > 0 ? closest : whole;
    for (const double stop : kStops) {
        if (stop <= closest || stop >= whole) {
            continue;
        }
        if (direction > 0 && stop < scale / kNear) {
            best = std::max(best, stop);
        } else if (direction < 0 && stop > scale * kNear) {
            best = std::min(best, stop);
        }
    }
    return best;
}

std::uint16_t picture_scale(double scale, std::uint16_t whole_scale) noexcept {
    for (const std::uint16_t s : {std::uint16_t{10}, std::uint16_t{15}, std::uint16_t{20}}) {
        if (scale <= s * (1.0 + kSame)) {
            return std::min(s, whole_scale);
        }
    }
    return whole_scale;
}

void MapGlide::show(const FineView& view) noexcept {
    shown_ = view;
    goal_ = view;
    speed_ = 0.0;
    moving_ = false;
}

// The view at `scale` with the anchor's galaxy point under its pixel, as far as the limits allow.
FineView MapGlide::about_anchor(double scale, const MapExtent& extent, const MapLayout& layout) const noexcept {
    const FinePoint px = window_of(layout);
    return kept_inside({.scale = scale,
                        .x = under_.x + (px.x / 2.0 - anchor_.x) * scale / 10.0,
                        .y = under_.y + (px.y / 2.0 - anchor_.y) * scale / 10.0},
                       extent, layout);
}

// Notes what lies under the anchor now and sets the goal from it.
void MapGlide::aim(double goal_scale, const MapExtent& extent, const MapLayout& layout) noexcept {
    const FinePoint corner = fine_corner(shown_, layout);
    under_ = {corner.x + anchor_.x * shown_.scale / 10.0, corner.y + anchor_.y * shown_.scale / 10.0};
    goal_ = about_anchor(std::clamp(goal_scale, closest_of(extent), whole_of(extent)), extent, layout);
}

void MapGlide::zoom(double factor, FinePoint at, bool at_once, const MapExtent& extent,
                    const MapLayout& layout) noexcept {
    const render::ClipRect a = layout.area();
    anchor_ = {at.x - (a.x1 - 1), at.y - (a.y1 - 1)};  // the view's corner lies on the pixel before the window
    if (!at_once) {
        aim(goal_.scale * factor, extent, layout);
        moving_ = moving_ || std::abs(std::log(shown_.scale / goal_.scale)) > kSame;
        return;
    }
    // Directly; a movement that is under way keeps its distance to the goal.
    const double left = moving_ ? goal_.scale / shown_.scale : 1.0;
    aim(shown_.scale * factor, extent, layout);
    shown_ = goal_;
    if (moving_) {
        aim(shown_.scale * left, extent, layout);
    }
}

bool MapGlide::pan(render::Point by, const MapExtent& extent, const MapLayout& layout) noexcept {
    // By whole pixels at the scale shown: every star moves by the same number of pixels.
    const FineView before = shown_;
    shown_ = kept_inside(
        {.scale = shown_.scale, .x = shown_.x + by.x * shown_.scale / 10.0, .y = shown_.y + by.y * shown_.scale / 10.0},
        extent, layout);
    const double rounding = shown_.scale * 1e-6;
    const bool moved = std::abs(shown_.x - before.x) > rounding || std::abs(shown_.y - before.y) > rounding;
    if (moving_) {
        aim(goal_.scale, extent, layout);
    } else {
        goal_ = shown_;
    }
    return moved;
}

bool MapGlide::tick(const MapExtent& extent, const MapLayout& layout) noexcept {
    if (!moving_) {
        return false;
    }
    // The exact solution of the critically damped spring for one tick.
    const double way = std::log(shown_.scale / goal_.scale);
    const double push = speed_ + kPull * way;
    const double fade = std::exp(-kPull);
    const double left = (way + push) * fade;
    speed_ = (speed_ - kPull * push) * fade;
    const bool over = way * left <= 0.0;  // turned round on the way: it stops at the goal
    if (over || (std::abs(left) < kArrived && std::abs(speed_) < kArrived)) {
        show(goal_);
        return true;
    }
    shown_ = about_anchor(goal_.scale * std::exp(left), extent, layout);
    return true;
}

}  // namespace openmoo2::ui
