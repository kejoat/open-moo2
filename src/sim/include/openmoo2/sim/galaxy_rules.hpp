// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Typed rule values of the galaxy generator, built from the rule table file data/rules/<set>/galaxy.rules
// (docs/design/rule-tables.md). Plain data, no I/O: the content layer reads the files, this layer only validates and
// holds the numbers, so the simulation never sees a string lookup.
#include <array>
#include <cstdint>
#include <string>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/core/rule_file.hpp"

namespace openmoo2::sim {

template <std::size_t R, std::size_t C>
using RuleMatrix = std::array<std::array<std::int32_t, C>, R>;

inline constexpr std::size_t kGalaxySizes = 4;
inline constexpr std::size_t kGalaxyAges = 3;
inline constexpr std::size_t kStarClassCount = 7;  // blue .. brown, black hole
inline constexpr std::size_t kOrbitCount = 5;
inline constexpr std::size_t kClimateCount = 10;
inline constexpr std::size_t kZoneCount = 4;
inline constexpr std::size_t kSpecialKinds = 12;
inline constexpr std::size_t kDifficulties = 5;

// Numbers of the galaxy generator (galaxy.*).
// What a save can hold; the rule tables, the generator and the reader of saves all ask here (#1563, #1619).
// The largest galaxy of the original in galaxy units, and the scales its whole map can have.
inline constexpr std::int32_t kOriginalWidth = 1518, kOriginalHeight = 1200;
inline constexpr std::int32_t kLeastMapScale = 10, kOriginalMapScale = 30;
// The same with a larger star table than the original's (#163). Without a mod the largest are 4584 x 1600 and 3672 x
// 2040 at scale 91, and 5220 x 1347 at scale 104 among those made until 2026-12-27 (#1430, #1683). The rest is for mods
// with few stars on a large map, whose wide galaxies are higher than before.
inline constexpr std::int32_t kLargerWidth = 5800, kLargerHeight = 2320, kLargerMapScale = 115;
// The limits until 2026-12-27: the programs of that time refuse a larger galaxy (the section SIZE of a Remake save).
inline constexpr std::int32_t kEarlierWidth = 5400, kEarlierHeight = 2160, kEarlierMapScale = 107;
// Whether a galaxy of this size can stand in a save with the original's tables (save::read_galaxy_block): the
// original's four scales and those of the steps with more stars. Any other needs a larger star table (#1430).
[[nodiscard]] constexpr bool fits_original_tables(int width, int height, int scale) noexcept {
    const bool known =
        scale == 10 || scale == 12 || scale == 14 || scale == 15 || scale == 18 || scale == 20 || scale == 30;
    return known && width <= kOriginalWidth && height <= kOriginalHeight;
}
// Whether the original has such a map: one of its four sizes at one of its four scales (its saves hold other pairs of
// the two than the new game makes). Only such a game can be given back to the original, and only such a one is played
// by Classic (#1822).
[[nodiscard]] constexpr bool is_original_map(int width, int height, int scale) noexcept {
    const bool size = (width == 506 && height == 400) || (width == 759 && height == 600) ||
                      ((width == 1012 || width == 1011) && height == 800) ||  // 1011: "Cluster" of 1.40b23
                      (width == kOriginalWidth && height == kOriginalHeight);
    return size && (scale == 10 || scale == 15 || scale == 20 || scale == kOriginalMapScale);
}
// The same for a save with a larger star table.
[[nodiscard]] constexpr bool fits_larger_tables(int width, int height, int scale) noexcept {
    return scale >= kLeastMapScale && scale <= kLargerMapScale && width <= kLargerWidth && height <= kLargerHeight;
}
// Whether a program of before the higher limits takes a galaxy of this size.
[[nodiscard]] constexpr bool fits_earlier_limits(int width, int height, int scale) noexcept {
    return width <= kEarlierWidth && height <= kEarlierHeight && scale <= kEarlierMapScale;
}

struct GalaxyRules {
    // per galaxy size: star count, grid columns, grid rows, extent x, extent y, map scale
    RuleMatrix<kGalaxySizes, 6> size{};
    RuleMatrix<kGalaxySizes, 2> nebula_count{};  // draw range, offset
    RuleMatrix<kGalaxySizes, 3> placement{};     // label distance, bottom margin, label font
    RuleMatrix<kStarClassCount, kGalaxyAges> star_class_weights{};
    RuleMatrix<kOrbitCount, kGalaxyAges> orbit_weights{};
    RuleMatrix<10, 6> body_count{};
    RuleMatrix<10, kOrbitCount> body_kind{};
    RuleMatrix<10, 6> minerals{};
    RuleMatrix<5, 5> gravity{};
    RuleMatrix<6, kOrbitCount> zone{};
    std::array<std::int32_t, 5> size_limits{};
    std::array<std::int32_t, 5> farms{};
    std::array<std::int32_t, kClimateCount> food{};
    RuleMatrix<kClimateCount, kZoneCount> climate_weights{};
    RuleMatrix<kClimateCount, kZoneCount> climate_weights_organic{};
    RuleMatrix<kClimateCount, kZoneCount> climate_weights_home{};
    std::int32_t special_none_limit = 0;
    std::array<std::int32_t, kSpecialKinds> special_weights{};
    std::array<std::int32_t, kDifficulties> monster_chance{};
    std::int32_t monster_max = 0;
    std::int32_t black_hole_square = 0;
    std::int32_t star_box = 0;
    std::int32_t lane_block_radius = 0;
    std::int32_t lane_join_parsecs = 0;
    std::int32_t home_min_distance_sq = 0;
    std::int32_t home_near_planet_parsecs = 0;
    std::int32_t home_food_parsecs = 0;
    std::int32_t planet_limit = 0;

    // advanced start: extra colonies (docs/re/advanced-start.md)
    struct Advanced {
        std::int32_t near_parsecs = 0, reach_percent = 0, own_star_percent = 0, goal_percent = 0, improve_tries = 0,
                     special_tries = 0, order_swaps = 0;
        std::array<std::int32_t, 6> proximity{};
        std::array<std::int32_t, kClimateCount> climate_percent{};
        std::array<std::int32_t, 5> size_room{};
        std::int32_t pollution_proof_bonus = 0, percent_cap = 0, room_round = 0, sub_room = 0, pop_tech_room = 0;
        RuleMatrix<4, 3> trait{};
        std::array<std::int32_t, 5> mine_yield{};
        std::int32_t third_add = 0, third_div = 0, mine_add = 0, mine_div = 0, food_normal = 0, food_poor = 0;
        std::array<std::int32_t, kSpecialKinds> special_worth{};
        std::array<std::int32_t, kClimateCount> climate_upkeep{};
        std::int32_t wet_num = 0, wet_den = 0;
        RuleMatrix<2, 2> gravity_factor{};
        std::int32_t worth_div = 0;
    } advanced{};

    // Reads and validates every galaxy.* entry; the error names the entry, file and line.
    [[nodiscard]] static Expected<GalaxyRules, std::string> from_rule_file(const RuleFile& file);
};

}  // namespace openmoo2::sim
