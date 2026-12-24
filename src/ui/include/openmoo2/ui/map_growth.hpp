// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// How large the things on the galaxy map are while the seamless zoom looks (#905, docs/design/widescreen.md "Seamless
// zoom"). One number says how far the map has grown: 0 shows the whole galaxy, 1 is as close as it gets. Everything is
// as large as the original draws it at 0 and kClosestGrowth times the original's largest picture at 1, in between on
// one even curve. Without the seamless zoom (MapViewport::fine) all sizes are the original's.
#include <cstddef>
#include <cstdint>

#include "openmoo2/render/geometry.hpp"
#include "openmoo2/render/smooth_sprite.hpp"
#include "openmoo2/ui/galaxy_map.hpp"

namespace openmoo2::ui {

// How many times as large as the original's largest pictures everything is in the closest view.
inline constexpr double kClosestGrowth = 1.8;

// 0 .. 1; 0 without the seamless zoom.
[[nodiscard]] double map_growth(const MapViewport& viewport) noexcept;
// The picture step (0 largest .. 3) the whole galaxy shows.
[[nodiscard]] std::size_t whole_step(const MapViewport& viewport) noexcept;
// Where a galaxy point is drawn while the seamless zoom looks: exact, but near the whole galaxy on its way to the
// middle of the pixel the original gives it there. So the last step of a zoom moves nothing.
[[nodiscard]] FinePoint growing_place(const MapViewport& viewport, std::int32_t gx, std::int32_t gy) noexcept;
// A value on its way from the whole galaxy to the closest view.
[[nodiscard]] constexpr double grown(double at_whole, double at_closest, double growth) noexcept {
    return at_whole + (at_closest - at_whole) * growth;
}
// How much of the original's largest picture is mixed into the one the whole galaxy shows: more and more until a little
// past the middle, then all of it. So the small picture turns into the detailed one without a jump.
[[nodiscard]] double detail_share(double growth) noexcept;

// The width of a star's picture (0 large .. 2 small), in whole pixels: marks and names stand beside it.
[[nodiscard]] std::int32_t shown_star_side(const MapViewport& viewport, std::uint8_t size) noexcept;
[[nodiscard]] double exact_star_side(const MapViewport& viewport, std::uint8_t size) noexcept;
// How near a click has to be to a star, in pixels.
[[nodiscard]] std::int32_t star_reach(const MapViewport& viewport, std::uint8_t size) noexcept;
// The width of lines that are one pixel wide in the original.
[[nodiscard]] double line_width(const MapViewport& viewport) noexcept;

}  // namespace openmoo2::ui
