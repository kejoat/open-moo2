// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// How a battle would probably end (#303, #888, docs/design/battle-forecast.md): the automatic battle of the campaign,
// fought many times on copies of the tables with generators of its own. The game's tables and generator stay as they
// are. Only what the attacker knows goes in.
#include <optional>
#include <vector>

#include "openmoo2/sim/combat_rules.hpp"
#include "openmoo2/sim/design_rules.hpp"
#include "openmoo2/sim/economy.hpp"

namespace openmoo2::sim {

// The two sides of the battle to try out.
struct ForecastSides {
    int star = 0;
    std::vector<int> attacker{};  // the own armed ships, taken as they are
    std::vector<int> defender{};  // the other side's ships as far as the attacker sees them
    int colony = -1;              // the attacked colony, only when the attacker sees its defences; -1 none
    bool minefield = false;       // the attacker sees whose minefields lie round the star
};

// good: at least 4 of 5 runs won; poor: at most 1 of 5.
enum class BattleChance : std::uint8_t { good, even, poor };

// The answer of the trial battles.
struct BattleForecast {
    BattleChance chance = BattleChance::even;
    int wins = 0;  // battles the attacker won
    int runs = 0;
    // The defender has a minefield there: how many of the attacker's armed ships it destroys before the battle, without
    // the best and the worst tenth of the runs.
    bool mined = false;
    int ships = 0;
    int mines_low = 0;
    int mines_high = 0;
};

// Battles fought for one forecast.
inline constexpr int kForecastRuns = 48;

// nullopt when the attacker has no ship or the defender neither ship nor colony. An empire's ship of the defender
// enters with its owner and hull class only: the automatic battle arms every ship with its owner's best equipment,
// which the attacker can read in the race report; officer, special devices and damage of that ship are not known and
// are left out. Monsters and the invaders are taken as they stand, without officer and damage. Of the colony only what
// the star system window shows counts: owner, people and kSpecialBuildingOrder.
[[nodiscard]] std::optional<BattleForecast> forecast_battle(const EconomyState& state, const ForecastSides& sides,
                                                            int num_stars, const CombatRules& combat,
                                                            const DesignRules& design, const EconomyRules& economy,
                                                            int runs = kForecastRuns);

}  // namespace openmoo2::sim
