// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The computed values of the fleets screen (docs/re/fleets-screen.md "Ship data", "Damage bars"): beam attack and
// defence with the crew's, the officer's and the race's bonus, and the hit points the damage bars compare.
#include <optional>

#include "openmoo2/sim/fleets_view.hpp"
#include "openmoo2/sim/turn.hpp"

namespace openmoo2::sim {

// The data panel's values of one ship (slot of the ship table; an empire's ship).
[[nodiscard]] ShipDetails ship_details(TurnState& state, const TurnRules& rules, int ship,
                                       std::optional<int> combat_speed = std::nullopt);

// What the ship adds to its fleet's speed, range and command points.
[[nodiscard]] ShipTravel ship_travel(TurnState& state, const TurnRules& rules, int ship);

// The hit points of a warship as the battle of this game counts them (0x702EA), all and what the damage has left.
struct ShipHits {
    std::int32_t max = 0;
    std::int32_t left = 0;
};
[[nodiscard]] ShipHits ship_hits(const TurnState& state, const TurnRules& rules, int ship);

// Fills the hit points of every listed warship and the details of the viewer's ships. `state` is borrowed: its tables
// are the same afterwards. `unmet_hidden`: ViewOptions::unmet_hidden.
void fill_fleet_details(FleetsView& view, TurnState& state, const TurnRules& rules, bool unmet_hidden = false);

// Only the hit points, for a list of ships (the fleet panel's grid). `unmet_hidden_from`: the viewer, when what he
// cannot know of empires he has not met is hidden; -1 = as the original.
void fill_ship_hits(std::vector<FleetsShip>& ships, const TurnState& state, const TurnRules& rules,
                    int unmet_hidden_from = -1);

}  // namespace openmoo2::sim
