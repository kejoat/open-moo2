// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Typed rule values of fleet movement, built from data/rules/<set>/movement.rules (docs/re/fleet-movement.md,
// docs/tools/rule-tables.md). Plain data, no I/O; see economy_rules.hpp for the pattern. The geometry (30 map units
// = 1 parsec, nebula picture cells of 3 units) is the unit system of the map and stays in the code.
#include <array>
#include <cstdint>
#include <string>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/core/rule_file.hpp"

namespace openmoo2::sim {

inline constexpr int kMovementDrives = 6;     // drive 1..6
inline constexpr int kMovementFuelCells = 5;  // fuel cell 1..5

// Numbers of drives, fuel cells and map distances (movement.*).
struct MovementRules {
    std::array<std::int32_t, kMovementDrives> drive_tech{};     // technology number of drive 1..6
    std::array<std::int32_t, kMovementDrives> drive_parsecs{};  // parsecs per turn of drive 1..6
    std::array<std::int32_t, kMovementFuelCells> fuel_tech{};   // technology number of fuel cell 1..5
    std::array<std::int32_t, kMovementFuelCells> fuel_range{};  // supply range in parsecs, 255 = unlimited
    std::int32_t fast_ships_bonus = 0;                          // parsecs per turn of the fast-ships trait
    std::int32_t zone_radius_sq = 0;                            // squared map units of a rival's flagged star zone
    std::int32_t nebula_solid = 0;                              // a picture cell above this is nebula
    std::int32_t black_hole_radius = 0;                         // map units within which a path is blocked
    bool fix_monster_leaves_once =
        false;                     // fix.events.monster_leaves_once: one roll a turn (#826; not read from files)
    bool fix_nebula_mark = false;  // fix.galaxy.nebula_mark: battles go by the star's mark (TacticalCampaignEnv)

    // Reads and validates every movement.* entry; the error names the entry, file and line.
    [[nodiscard]] static Expected<MovementRules, std::string> from_rule_file(const RuleFile& file);
};

}  // namespace openmoo2::sim
