// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
#include <array>

namespace openmoo2::sim {

// What the end-of-combat report (0x40D40) counts at the end of an auto-resolve battle: per hull class 0..5 the records
// of each side that took part (`*_start`) and the ones destroyed (`*_killed`), the first record of a hull class above 5
// (a base: `extra_class`, -1 none, and whether it stood at the end) and the colony defence bits at the start and at the
// end. The attacker's side is the empire of the attacker; every other record counts as the defender's.
struct CombatSummary {
    int attacker = 0;  // the sides (values above 8 are non-player sides)
    int defender = 0;
    int star = 0;
    int colony = -1;  // colony slot, -1 none; an outpost may be gone when the report is shown
    int planet = -1;  // the colony's planet, -1 none
    int result = 0;   // > 0 the attacker won, < 0 the defender, 0 nobody
    std::array<int, 6> attacker_start{}, attacker_killed{}, defender_start{}, defender_killed{};
    int extra_class = -1;
    bool extra_alive = true;
    int flags_start =
        0;  // colony defence bits: 1 missile, 2 beam, 4 and 8 special (still standing at the end: flags_end)
    int flags_end = 0;
};

}  // namespace openmoo2::sim
