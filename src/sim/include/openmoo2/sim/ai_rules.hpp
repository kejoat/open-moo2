// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Typed rule values of the classic AI's colony planning, built from data/rules/<set>/ai.rules (docs/re/ai-colonies.md,
// docs/tools/rule-tables.md). Plain data, no I/O; see economy_rules.hpp for the pattern. The weight formulas of the
// colony building choice stay in the code (they read the colony, the empire and the data pass), only the tables of
// numbers are rules.
#include <array>
#include <cstdint>
#include <string>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/core/rule_file.hpp"

namespace openmoo2::sim {

inline constexpr std::size_t kAiBuildingIds = 49;  // building ids 0..48
inline constexpr std::size_t kAiQueueRows = 19;

// One row of the AI's build choice table.
struct AiQueueRow {
    std::int32_t building = 0;
    std::int32_t tech = 0;
    std::int32_t weight = 0;
    std::int32_t min_pop = 0;   // needs a population above this
    std::int32_t pop_term = 0;  // 0 none, 1 + population, 2 + integer root of the pollution
    std::int32_t group = 0;     // 0 always, 1 no research fallback, 2 government class below 3, 3 class 0/1 + neither
                                // of the buildings 2 and 22, 4 pollution above 4 and the entry flag clear
};

// The numbers of the computer players (ai.* in the rule file).
struct AiRules {
    bool fix_colony_worth_flags = false;  // fix.ai.colony_worth_flags (set per game, not read from files)
    bool fix_plan_owner = false;          // fix.ai.plan_owner: drop the plan if the target has lost the planet
    bool fix_secret_attacks = false;      // fix.ai.secret_attacks: no war on a number that is no empire (#1256)
    // Set per game as well: the ways a computer player's plans went wrong (#1735, #1736, #1737, #1738, #1741, #1743).
    bool fix_strong_ships = false;          // fix.ai.strong_ships: a strength above 32,767 is not below zero
    bool fix_settlers_when_behind = false;  // fix.ai.settlers_when_behind: the chance of a settler ship never ends
    bool fix_ships_on_order = false;        // fix.ai.ships_on_order: own ships in the yards count for the plan
    bool fix_spy_groups = false;            // fix.ai.spy_groups: the number of spies does not begin again at 0
    bool fix_shortage_as_wealth = false;    // fix.ai.shortage_as_wealth: the root of a number below zero is 0
    bool fix_better_shield = false;         // fix.ai.better_shield: an old shield counts less, not a better one
    bool whole_numbers = false;             // use_whole_numbers: the counts of the needs stop at 255
    bool no_home_builds_capital = false;    // use_whole_numbers: without a home world every colony can (#2666)
    std::array<std::int32_t, kAiBuildingIds> building_tech{};  // enabling technology by building id
    std::array<std::int32_t, 9> hull_weight{};                 // fleet weight of a warship by hull class
    std::array<std::int32_t, 5> strength_bias{};               // by difficulty
    std::array<std::int32_t, 7> drive_defence{};       // defence term of a ship drive type (times 5 in the rating)
    std::array<std::int32_t, 10> monster_structure{};  // sides 10..14: structure of a ship (byte +0x13 = 0, 1)
    std::array<AiQueueRow, kAiQueueRows> queue_tech{};
    std::array<std::int32_t, 4> queue_gravity{};  // technology, weights for gravity class 0, 1, 2
    std::int32_t queue_nothing = 0;
    std::array<std::int32_t, 4> base_hits{};  // hit points of the orbital base kinds 0..3 (planet defence strength)

    // Reads and validates every ai.* entry; the error names the entry, file and line.
    [[nodiscard]] static Expected<AiRules, std::string> from_rule_file(const RuleFile& file);
};

}  // namespace openmoo2::sim
