// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// A building sold on the colony screen (docs/re/colony-screen.md "Orders on the screen", issue #245): the order
// sim::SellBuilding and what the screen asks about it. The choice about conquered people (issue #264).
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

// Several people at one computer (#2099): the sale of building 45 kept its slowing of other empires' ships until the
// turn (save::hold_back_orders). Now it takes effect: the star's mask loses the owner's bit and the turns of the
// ships that the zone slows are counted anew. Nothing to do without a held sale at this colony. The nebulae must be in
// `state.movement_shell`; without them a trip through one is counted as if it were not there.
void release_held_interdiction(TurnState& state, const TurnRules& rules, int colony);

// Counts the turns left of all ships under way anew, except those of `owner`, as the sale of building 45 does. The
// nebulae as above.
void count_turns_of_others(TurnState& state, const TurnRules& rules, int owner);

// The choice about the conquered people of a colony: while it is open (as after the conquest, and again as long as they
// are killed), and whether the empire's government lets the player kill them.
[[nodiscard]] bool conquered_choice_open(const EconomyState& economy, int colony);
[[nodiscard]] bool may_annihilate(const EconomyState& economy, int player);
[[nodiscard]] CommandResult treat_conquered(EconomyState& economy, const TurnRules& rules, PlayerId player,
                                            const TreatConquered& order);

}  // namespace openmoo2::sim
