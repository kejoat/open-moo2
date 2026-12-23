// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// What the second group of overlays (#170, docs/design/overlays.md M6, M8, L3) says about the stars: how the viewer's
// colonies there fare and build, and how far the next one is. Derived from the viewer's own colonies only; nothing
// here changes the game and nothing is stored.
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#include "openmoo2/sim/colonies_list_view.hpp"

namespace openmoo2::sim {

// How the colonies of a star grow: `shrinking` when one of them loses people, else `growing` when one gains some,
// `full` when all have reached their limit; `none` = no colony, or nothing of that.
enum class GrowthMark : std::uint8_t { none, growing, full, shrinking };

// Summary of the own colonies at one star.
struct StarColonies {
    std::uint8_t colonies = 0;  // of the viewer, without outposts
    std::uint8_t idle = 0;      // how many of them build nothing
    std::int16_t turns = 0;     // until the first of the others is done; 0 = none will be (goods, housing, no industry)
    GrowthMark growth = GrowthMark::none;
    friend bool operator==(const StarColonies&, const StarColonies&) = default;
};

// One entry per star of the galaxy (`stars` of them).
[[nodiscard]] std::vector<StarColonies> star_colonies(const ColoniesListView& view, std::size_t stars);

// A star's map position.
struct MapPoint {
    std::uint16_t x = 0;
    std::uint16_t y = 0;
};
inline constexpr std::int16_t kNoDistance = -1;

// Per star the parsecs to the nearest star with a colony of the viewer (0 at such a star), counted as the trips of the
// fleets are (rounded up); kNoDistance everywhere when there is none. `own` has one flag per star.
[[nodiscard]] std::vector<std::int16_t> own_colony_parsecs(std::span<const MapPoint> stars,
                                                           const std::vector<bool>& own);

}  // namespace openmoo2::sim
