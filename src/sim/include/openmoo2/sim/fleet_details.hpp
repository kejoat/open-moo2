// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The computed values of the fleets screen (docs/re/fleets-screen.md "Ship data", "Damage bars"): beam attack and
// defence with the crew's, the officer's and the race's bonus, and the hit points the damage bars compare.
#include "openmoo2/sim/fleets_view.hpp"
#include "openmoo2/sim/turn.hpp"

namespace openmoo2::sim {

// The data panel's values of one ship (slot of the ship table; an empire's ship).
[[nodiscard]] ShipDetails ship_details(TurnState& state, const TurnRules& rules, int ship);

// What the ship adds to its fleet's speed, range and command points.
[[nodiscard]] ShipTravel ship_travel(TurnState& state, const TurnRules& rules, int ship);

// Fills the hit points of every listed warship and the details of the viewer's ships. `state` is borrowed: its tables
// are the same afterwards.
void fill_fleet_details(FleetsView& view, TurnState& state, const TurnRules& rules);

// Only the hit points, for a list of ships (the fleet panel's grid).
void fill_ship_hits(std::vector<FleetsShip>& ships, const TurnState& state, const TurnRules& rules);

}  // namespace openmoo2::sim
