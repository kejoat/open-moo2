// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// What the window with all data of one ship shows (docs/re/ship-window.md, issue #268): the ship's combat record and
// the few values that come from its owner, its officer and the rule tables. A ship of the campaign gets the record a
// battle would start with; in a battle the window shows the record as it is now.
#include <array>
#include <cstdint>
#include <vector>

#include "openmoo2/sim/combat.hpp"
#include "openmoo2/sim/design_rules.hpp"
#include "openmoo2/sim/tactical.hpp"
#include "openmoo2/sim/turn.hpp"

namespace openmoo2::sim {

// What the picture of the planet in a battle tells about its colony.
struct PlanetGarrison {
    bool colony = false;
    int population = 0;
    int tanks = 0;
    int infantry = 0;
    std::vector<int> defences{};  // building numbers
};

// The data of the ship window.
struct ShipWindowView {
    RecordTable record{kCombatShipRecord, 1};
    bool battle = false;  // another layout of the pictures, and the name cannot be changed
    bool planet = false;  // record 0 of a battle: the colony with its defences
    int campaign_ship = -1;
    int picture = 0;            // the ship picture's number in its block
    EmpireLayout layout{};      // the meaning of the owner in `record`
    int colour = 8;             // the block: `colour_picture` of the builder's colour, 8 = not an empire's
    int race_picture = 0;       // the owner's race
    int officer_portrait = -1;  // picture number, -1 = no officer aboard
    int drive_parsecs = 0;
    int computer_attack = 0;
    int full_armour = 0;
    int best_armour_structure = 0;  // planet: hit points of 100 units with the owner's best armour
    PlanetGarrison garrison{};      // planet
    int best_shield = 0;            // planet: what the owner's best shield adds to the shield value
    // Per weapon slot: 0 beam, 1 missile, 2 torpedo, 3 bomb, 4 fighter, 5 special; the rounds between two shots of a
    // torpedo.
    std::array<int, 8> weapon_kind{};    // not an empire's number
    std::array<int, 8> weapon_reload{};  // not an empire's number
    // Per weapon slot: the fighters aboard while loaded bays are not full; `room` 0 = nothing to say.
    std::array<HangarLoad, 8> bays{};  // not an empire's number
};

// An empire's ship of the campaign (slot of the ship table). `state` is borrowed: it is the same afterwards. With
// Tactical Combat off the ship is shown with its owner's best equipment, as the original refits it first.
[[nodiscard]] ShipWindowView campaign_ship_window(TurnState& state, const TurnRules& rules, int ship);

// Garrison and defences of the colony in the battle.
[[nodiscard]] PlanetGarrison planet_garrison(const TacticalState& state);
// The hit points of 100 units of the planet in a battle, with its owner's best armour.
[[nodiscard]] int planet_structure(const TacticalState& state, const CombatRules& combat, const DesignRules& design);

// Record `index` of a battle; 0 is the planet. `fast_ships_bonus`: the parsecs a race with fast ships flies farther
// (fix.ui.ship_numbers, as on the map).
[[nodiscard]] ShipWindowView combat_ship_window(const TacticalState& state, const CombatRules& combat,
                                                const DesignRules& design, int index, int fast_ships_bonus = 0);

}  // namespace openmoo2::sim
