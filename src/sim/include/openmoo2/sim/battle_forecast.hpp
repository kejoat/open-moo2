// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// How a battle would probably end (#303, docs/design/battle-forecast.md): the automatic battle of the campaign,
// fought many times on copies of the tables with generators of its own. The game's tables and generator stay as they
// are. Only what the attacker knows goes in.
#include <optional>
#include <vector>

#include "openmoo2/sim/combat_rules.hpp"
#include "openmoo2/sim/design_rules.hpp"
#include "openmoo2/sim/economy.hpp"

namespace openmoo2::sim {

struct ForecastSides {
    int star = 0;
    std::vector<int> attacker{};  // the own armed ships, taken as they are
    std::vector<int> defender{};  // the other side's ships as far as the attacker sees them
};

enum class BattleChance : std::uint8_t { good, even, poor };

struct BattleForecast {
    BattleChance chance = BattleChance::even;
    int wins = 0;  // battles the attacker won
    int runs = 0;
};

inline constexpr int kForecastRuns = 48;

// nullopt when a side has no ship. An empire's ship of the defender enters with its owner and hull class only: the
// automatic battle arms every ship with its owner's best equipment, which the attacker can read in the race report;
// officer, special devices and damage of that ship are not known and are left out. Monsters and the invaders are
// taken as they stand, without officer and damage.
[[nodiscard]] std::optional<BattleForecast> forecast_battle(const EconomyState& state, const ForecastSides& sides,
                                                            int num_stars, const CombatRules& combat,
                                                            const DesignRules& design, const EconomyRules& economy,
                                                            int runs = kForecastRuns);

}  // namespace openmoo2::sim
