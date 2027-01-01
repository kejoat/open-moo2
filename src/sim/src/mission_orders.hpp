// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The orders of a campaign that work on the game with its rules (campaign_orders.cpp; not part of the public
// interface: everybody goes through apply_campaign_order).
#include <string>

#include "openmoo2/sim/mission.hpp"

namespace openmoo2::sim {

// Checks and carries out an order from create_ships on. Empty, or why it was refused (then nothing has changed).
[[nodiscard]] std::string apply_game_order(TurnState& game, const TurnRules& rules, const Mission& mission,
                                           MissionState& state, const CampaignOrder& order);
// Why such an order would be refused, as far as looking tells; both functions ask it. Changes nothing.
[[nodiscard]] std::string game_order_fault(const TurnState& game, const CampaignOrder& order);

// Whether a monster or the guardian is at the star (mission.cpp).
[[nodiscard]] bool guarded(const TurnState& game, int star);

// The orders only scripts of mods give (script_orders.cpp): the same two questions for them.
[[nodiscard]] std::string script_order_fault(const TurnState& game, const CampaignOrder& order);
[[nodiscard]] std::string apply_script_order(TurnState& game, const TurnRules& rules, const CampaignOrder& order);

}  // namespace openmoo2::sim
