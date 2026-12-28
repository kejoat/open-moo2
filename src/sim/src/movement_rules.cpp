// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Reads drives, fuel cells and map distances from the rule file.
#include "openmoo2/sim/movement_rules.hpp"

#include "openmoo2/core/log.hpp"
#include "rule_read.hpp"

namespace openmoo2::sim {

using namespace rule_read;

Expected<MovementRules, std::string> MovementRules::from_rule_file(const RuleFile& f) {
    MovementRules r;
    OPENMOO2_TRY(read_table(f, "movement.drive", kMovementDrives, 2, 0, 255,
                            [&r](std::uint32_t row, std::uint32_t col, std::int32_t v) {
                                (col == 0 ? r.drive_tech : r.drive_parsecs)[row] = v;
                            }));
    OPENMOO2_TRY(read_table(f, "movement.fuel_cell", kMovementFuelCells, 2, 0, 255,
                            [&r](std::uint32_t row, std::uint32_t col, std::int32_t v) {
                                (col == 0 ? r.fuel_tech : r.fuel_range)[row] = v;
                            }));
    OPENMOO2_TRY(technology_column(f, "movement.drive", r.drive_tech));
    OPENMOO2_TRY(technology_column(f, "movement.fuel_cell", r.fuel_tech));
    OPENMOO2_TRY(scalar(f, "movement.fast_ships_bonus", r.fast_ships_bonus, 0, 100));
    OPENMOO2_TRY(scalar(f, "movement.zone_radius_sq", r.zone_radius_sq, 0, 1'000'000));
    OPENMOO2_TRY(scalar(f, "movement.nebula_solid", r.nebula_solid, 0, 255));
    OPENMOO2_TRY(scalar(f, "movement.black_hole_radius", r.black_hole_radius, 0, 1000));
    OPENMOO2_LOG_TRACE("sim", "movement rules: read");
    return r;
}

}  // namespace openmoo2::sim
