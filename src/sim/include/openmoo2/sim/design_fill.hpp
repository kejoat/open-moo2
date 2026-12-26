// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Sensible ships for the free design slots of a player (#700, Remake only; docs/design/design-fill.md). The designs
// come from the design routine of the computer players (ship_design.hpp), asked for its plain kind of warship and with
// the player's own technology only; afterwards everything the design screen would refuse is taken out and the space
// that is left is used. No draw from the game's generator: the same technology gives the same ships.
#include <array>
#include <cstdint>
#include <vector>

#include "openmoo2/sim/combat_rules.hpp"
#include "openmoo2/sim/design_editor.hpp"
#include "openmoo2/sim/design_rules.hpp"
#include "openmoo2/sim/design_spec.hpp"
#include "openmoo2/sim/ship_design.hpp"
#include "openmoo2/sim/ship_design_screen_view.hpp"

namespace openmoo2::sim {

// One design for one slot.
struct DesignFill {
    std::uint8_t slot = 0;
    DesignSpec design{};
    friend bool operator==(const DesignFill&, const DesignFill&) = default;
};

using DesignSlots = std::array<bool, kDesignScreenSlots>;  // one mark per design slot 0..4

// A design slot that holds nothing: no name, no weapon, no special system.
[[nodiscard]] bool design_slot_empty(const RecordTable& players, int player, int slot);

// The designs for the slots marked in `free`, in the order of the slots. Wanted are a scout and one warship of each of
// the four largest hull classes the empire can build; what the designs in the other slots cover already is left out,
// and the largest hulls come first when there are fewer slots. `state` brings the tables, the ship name list and the
// scout's name. A slot that holds just this ship already is left out, and one no legal design was found for (logged).
[[nodiscard]] std::vector<DesignFill> plan_design_fill(const DesignRules& design, const CombatRules& combat,
                                                       const DesignState& state, int player, const DesignSlots& free);

// What the filling of one ship did (#1053).
struct ShipFill {
    int weapons = 0;         // so many single weapons more
    int systems = 0;         // and special systems
    bool money = false;      // what the ship may cost kept a part out that the hull has room for
    bool rows_full = false;  // every weapon slot is taken: no weapon could be added, whatever space is left
};
// Fills the rest of the ship on the design screen with weapons and special systems of the same routine. Hull, name,
// shield, computer and every part the ship has already stay. The whole ship costs `most_cost` at most, but a hull that
// takes most of that alone may still cost half as much again as it does without weapons and systems. New special
// systems take no more than half of the free space and half of the free money.
ShipFill fill_ship(DesignEditor& ship, int most_cost);

}  // namespace openmoo2::sim
