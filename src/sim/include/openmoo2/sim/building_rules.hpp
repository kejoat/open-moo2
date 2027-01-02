// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Numeric rule values of the building catalogue that the colony screen needs (docs/re/colony-screen.md "The building
// grid"): our own table, values equal to the official 1.31 build (CLAUDE.md: rule values come from published tables,
// numbers only). Index = building id 0..49; id 0 is the empty cell.
#include <array>
#include <cstddef>
#include <cstdint>

namespace openmoo2::sim {

inline constexpr std::size_t kBuildingIds = 50;
inline constexpr std::size_t kBuildingFlagCount = 49;  // a colony keeps one flag byte per id 0..48
inline constexpr std::uint8_t kSatelliteKind = 7;      // catalogue kind of the buildings drawn above the colony

// One building's rule row.
struct BuildingRule {
    std::uint32_t cost = 0;  // BC; the colony screen's replacement slot picks the cheapest building
    std::uint8_t kind = 0;   // catalogue kind: the grid sort orders by it, 7 = satellite
};

inline constexpr std::array<BuildingRule, kBuildingIds> kBuildingRules{{
    {0, 6},   {60, 4},   {150, 0},  {1000, 7}, {200, 1}, {150, 2}, {200, 1}, {60, 3},  {1000, 7}, {200, 1},
    {100, 0}, {200, 0},  {250, 0},  {200, 0},  {500, 7}, {60, 3},  {200, 1}, {500, 1}, {250, 5},  {250, 5},
    {120, 3}, {60, 0},   {60, 0},   {500, 2},  {200, 1}, {120, 1}, {120, 2}, {200, 2}, {80, 0},   {150, 1},
    {150, 2}, {250, 0},  {80, 0},   {200, 1},  {200, 1}, {60, 0},  {150, 3}, {120, 0}, {100, 1},  {80, 0},
    {400, 7}, {2500, 7}, {1000, 0}, {150, 0},  {250, 0}, {300, 0}, {200, 0}, {150, 0}, {800, 0},  {0, 0},
}};

// Whether a colony can have the building: 0 is none, 11 goes as soon as its planet is chosen, 18 is never built, and
// 17, 37, 44 and 48 change a planet and are gone. What a table gives one of them no colony gets (#2943).
[[nodiscard]] constexpr bool stays_in_colony(int building) noexcept {
    return building > 0 && building < static_cast<int>(kBuildingFlagCount) && building != 11 && building != 17 &&
           building != 18 && building != 37 && building != 44 && building != 48;
}

// The name of building id `i` is entry `kBuildingNameBase + i` of the tech name table (TECHNAME.LBX, the player's own
// data): 83 technology names and 212 application names come first (docs/re/colonies-list.md "Names").
inline constexpr std::size_t kBuildingNameBase = 295;

// The help record (HELP.LBX entry 0, docs/re/formats/lbx-text.md "Help records") that describes building id `i` on the
// build screen: the u16 at +6 of the original's building table (docs/re/rule-tables.md); 0 for id 0 and the unused
// id 49.
inline constexpr std::array<std::uint16_t, kBuildingIds> kBuildingHelpRecord{
    0,   5,   14,  15,  18,  19,  21,  22,  27,  32,  39,  40,  49,  50,  52,  61,  68,
    74,  75,  76,  86,  87,  103, 129, 130, 131, 132, 133, 134, 135, 136, 141, 142, 152,
    154, 155, 156, 162, 163, 164, 168, 169, 174, 178, 183, 197, 198, 67,  16,  0};

}  // namespace openmoo2::sim
