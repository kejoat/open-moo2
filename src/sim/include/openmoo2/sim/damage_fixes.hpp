// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The switches that repair the original's faults of damage and special weapons in a battle (docs/re/original-bugs.md
// 2.6, docs/design/rule-options.md). All off = the original 1.31 behaviour.
#include <span>
#include <string>

namespace openmoo2::sim {

struct DamageFixes {
    friend bool operator==(const DamageFixes&, const DamageFixes&) = default;
    bool repaired_parts_work = false;        // repairs bring back weapons, devices and the shield
    bool broken_cloak = false;               // a ship is seen once its hiding device is broken
    bool hidden_ship_untouchable = false;    // a fully hidden ship cannot be boarded nor hit by a blast
    bool frozen_ship_out = false;            // a frozen ship cannot be boarded, and its devices rest
    bool one_shot_each = false;              // trap weapon and strongest weapon: one unit of the slot for each shot
    bool missile_field_share = false;        // the field against missiles asks every missile once, half of them go
    bool fighter_beam_maximum = false;       // fighter beams never do more than their weapon's maximum
    bool fighters_reload = false;            // the bays take back exactly the fighters that come home
    bool captured_carrier_fighters = false;  // fighters stay with their own side when their carrier is taken
    bool fighter_aim_point = false;          // fighters aim at the middle of the target
    bool defence_range_at_moment = false;    // defensive fire uses the place where the moving ship is at that moment
    bool strong_volleys = false;             // the computer's plans add up damage above 32,767 in full
    bool keep_target = false;                // the target a ship had counts tenfold also above a worth of 60,000
};
// The switches from the enabled rule ids.
[[nodiscard]] DamageFixes damage_fixes_from(std::span<const std::string> enabled);

}  // namespace openmoo2::sim
