// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/map_growth.hpp"

#include <algorithm>
#include <array>
#include <cmath>

namespace openmoo2::ui {
namespace {

constexpr std::array<std::int32_t, 3> kStarPickRadius{12, 10, 8};  // by star size, large to small

// The original's star picture of a size at a step.
double original_width(std::size_t step, std::uint8_t size) noexcept {
    return star_sprite_width(step, size);
}

}  // namespace

std::size_t whole_step(const MapViewport& viewport) noexcept {
    MapViewport whole = viewport;
    whole.scale = viewport.whole_scale;
    return whole.sprite_step();
}

// The largest star grows by the same factor per part of the zoom; everything else goes along with it.
double map_growth(const MapViewport& viewport) noexcept {
    if (!viewport.fine || viewport.whole_scale <= kClosestFineScale) {
        return 0.0;
    }
    const double part =
        std::log(viewport.whole_scale / viewport.fine->scale) / std::log(viewport.whole_scale / kClosestFineScale);
    const double most = kClosestGrowth * original_width(0, 0) / original_width(whole_step(viewport), 0);
    return (std::pow(most, std::clamp(part, 0.0, 1.0)) - 1.0) / (most - 1.0);
}

FinePoint growing_place(const MapViewport& viewport, std::int32_t gx, std::int32_t gy) noexcept {
    constexpr double kFreeAt = 0.15;  // of the growth: from here on every place is exact
    constexpr double kMiddle = 0.5;   // of a pixel
    const FinePoint exact = viewport.to_screen_exactly(gx, gy);
    const double held = 1.0 - map_growth(viewport) / kFreeAt;
    if (!viewport.fine || !viewport.fine->whole_corner || held <= 0.0) {
        return exact;
    }
    MapViewport whole = viewport;
    whole.fine.reset();
    whole.scale = viewport.whole_scale;
    whole.x = static_cast<std::int16_t>(viewport.fine->whole_corner->x);
    whole.y = static_cast<std::int16_t>(viewport.fine->whole_corner->y);
    const render::Point pixel = whole.to_screen(gx, gy);
    const FinePoint there = whole.to_screen_exactly(gx, gy);
    return {exact.x + (pixel.x + kMiddle - there.x) * held, exact.y + (pixel.y + kMiddle - there.y) * held};
}

double detail_share(double growth) noexcept {
    constexpr double kAllAt = 0.6;
    const double t = std::clamp(growth / kAllAt, 0.0, 1.0);
    return t * t * (3.0 - 2.0 * t);
}

double exact_star_side(const MapViewport& viewport, std::uint8_t size) noexcept {
    if (!viewport.fine) {
        return original_width(viewport.sprite_step(), size);
    }
    return grown(original_width(whole_step(viewport), size), kClosestGrowth * original_width(0, size),
                 map_growth(viewport));
}

std::int32_t shown_star_side(const MapViewport& viewport, std::uint8_t size) noexcept {
    return static_cast<std::int32_t>(std::lround(exact_star_side(viewport, size)));
}

std::int32_t star_reach(const MapViewport& viewport, std::uint8_t size) noexcept {
    const std::int32_t least = kStarPickRadius[std::min<std::size_t>(size, 2)];
    if (!viewport.fine) {
        return least;
    }
    const double larger = exact_star_side(viewport, size) / original_width(0, size);
    return std::max(least, static_cast<std::int32_t>(std::lround(least * larger)));
}

double line_width(const MapViewport& viewport) noexcept {
    return grown(1.0, kClosestGrowth, map_growth(viewport));
}

}  // namespace openmoo2::ui
