// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// A building sold on the colony screen (docs/re/colony-screen.md "Orders on the screen", issue #245): the order
// sim::SellBuilding and what the screen asks about it.
#include <cstdint>

#include "openmoo2/sim/commands.hpp"
#include "openmoo2/sim/economy.hpp"
#include "openmoo2/sim/turn.hpp"

namespace openmoo2::sim {

// The refund for a building (half its price), 0 for one that cannot be sold.
[[nodiscard]] std::int32_t building_refund(const TurnRules& rules, std::uint8_t building);

// The order itself (apply_command calls it, with the empire tables lent to `economy`).
[[nodiscard]] CommandResult sell_building(TurnState& state, EconomyState& economy, const TurnRules& rules,
                                          PlayerId player, const SellBuilding& order);

}  // namespace openmoo2::sim
