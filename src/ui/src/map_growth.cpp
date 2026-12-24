// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/map_growth.hpp"

#include <algorithm>
#include <array>
#include <cmath>

#include "map_star_names.hpp"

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

double star_limit(const MapViewport& viewport, std::size_t index) noexcept {
    return viewport.star_most != nullptr && index < viewport.star_most->size()
               ? static_cast<double>((*viewport.star_most)[index])
               : kClosestGrowth;
}

// Looks at every pair in the closest view, where the stars are largest against their distances.
std::vector<float> star_limits(const GalaxyMapArt& art, const sim::GalaxyView& view) {
    constexpr double kSeen = 0.8;                       // of a star's picture; the rest is its faint tips
    constexpr double kGap = 3.0;                        // pixels between two stars or a name and a star
    constexpr double kUnit = 10.0 / kClosestFineScale;  // pixels per galaxy unit
    const std::size_t count = view.stars.size();
    std::vector<double> most(count, kClosestGrowth);
    std::vector<double> name(count, 0.0);  // half the width of the star's name
    MapViewport closest;
    closest.scale = picture_scale(kClosestFineScale, closest.scale);
    const double name_height = map_name_height(art, closest);
    for (std::size_t i = 0; art.fonts && i < count; ++i) {
        if (has_map_name(view, i)) {
            name[i] = map_name_width(art, closest, view.stars[i]) / 2.0;
        }
    }
    const auto side = [&](std::size_t i) { return kClosestGrowth * original_width(0, view.stars[i].size); };
    const auto lower = [&](std::size_t i, double part) {
        most[i] = std::min(most[i], std::max(kClosestGrowth * part, 1.0));
    };
    for (std::size_t i = 0; i < count; ++i) {
        for (std::size_t j = 0; j < count; ++j) {
            if (i == j) {
                continue;
            }
            const double dx = std::abs(view.stars[i].x - view.stars[j].x) * kUnit;
            const double dy = (view.stars[j].y - view.stars[i].y) * kUnit;
            const double apart = std::hypot(dx, dy);
            const double both = kSeen * (side(i) + side(j)) / 2.0;
            if (apart > 0.0 && apart < both + kGap) {
                lower(i, (apart - kGap) / both);
                lower(j, (apart - kGap) / both);
            }
            // The name below star i against the star further down.
            const double seen = kSeen * side(j) / 2.0;
            if (name[i] > 0.0 && dy > 0.0 && dx < name[i] + seen) {
                const double room = dy - name_height - kGap + view.stars[i].size;
                const double wanted = side(i) / 2.0 + seen;
                if (room < wanted) {
                    lower(i, room / wanted);
                    lower(j, room / wanted);
                }
            }
        }
    }
    std::vector<float> out;
    out.reserve(count);
    for (const double m : most) {
        out.push_back(static_cast<float>(m));
    }
    return out;
}

double exact_star_side(const MapViewport& viewport, const sim::GalaxyView& view, std::size_t star) noexcept {
    const std::uint8_t size = view.stars[star].size;
    if (!viewport.fine) {
        return original_width(viewport.sprite_step(), size);
    }
    return grown(original_width(whole_step(viewport), size), star_limit(viewport, star) * original_width(0, size),
                 map_growth(viewport));
}

std::int32_t shown_star_side(const MapViewport& viewport, const sim::GalaxyView& view, std::size_t star) noexcept {
    return static_cast<std::int32_t>(std::lround(exact_star_side(viewport, view, star)));
}

std::int32_t star_reach(const MapViewport& viewport, const sim::GalaxyView& view, std::size_t star) noexcept {
    const std::uint8_t size = view.stars[star].size;
    const std::int32_t least = kStarPickRadius[std::min<std::size_t>(size, 2)];
    if (!viewport.fine) {
        return least;
    }
    const double larger = exact_star_side(viewport, view, star) / original_width(0, size);
    return std::max(least, static_cast<std::int32_t>(std::lround(least * larger)));
}

double line_width(const MapViewport& viewport) noexcept {
    return grown(1.0, kClosestGrowth, map_growth(viewport));
}

}  // namespace openmoo2::ui
