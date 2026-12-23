// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// What the ship design screen shows (docs/re/ship-design-screen.md, issue #175): the design template of one of the
// viewer's six design slots as the original's screen builds it when it opens (the slot's hull and weapons with the best
// known drive, computer, armour and shield), with every number of the screen worked out: the read-outs of the three
// text panels, the weapon lines and the special systems. Numbers and ids only; every name and description is the
// player's own data, resolved by the screen. Read-only: nothing here changes a design.
#include <cstdint>
#include <string>
#include <vector>

#include "openmoo2/sim/combat_rules.hpp"
#include "openmoo2/sim/design_rules.hpp"
#include "openmoo2/sim/galaxy.hpp"
#include "openmoo2/sim/ship_design.hpp"

namespace openmoo2::sim {

inline constexpr int kDesignScreenSlots =
    5;  // the five named design slots; the sixth record (colony ship) never opens the screen in the original
inline constexpr int kDesignScreenWeaponSlots = 8;
inline constexpr int kDesignScreenSpecialSlots = 8;

// One weapon line of the table (a weapon slot of the template that holds a weapon, in slot order).
struct DesignWeaponLine {
    int slot = 0;    // slot of the template 0..7 = line of the table
    int weapon = 0;  // weapon id (row of the weapon table)
    int count = 0;
    int arc = 0;   // arc bits: 1 forward, 2 extended forward, 4 and 8 the same to the back, 0x10 all round
    int mods = 0;  // modifier bits
    int ammo = 0;
    int kind = 0;        // weapon kind (design.weapon column 1): 1 = missile (the name gets the ammunition in brackets)
    int cost_each = 0;   // cost of one weapon of the stack, at least 1
    int space_each = 0;  // space of one weapon of the stack, at least 1
    int cost_all = 0;    // cost and space of the whole stack (not shown by the original)
    int space_all = 0;
    int damage_low = 0;
    int damage_high = 0;
    bool damage_text = false;  // the damage column shows a word instead of numbers (special weapons)
    bool can_add = true;       // one more weapon of the stack fits the hull: the + button is lit, else dull
};

// Every read-out of the ship design screen.
struct ShipDesignView {
    PlayerId viewer = 0;
    int colour = 0;  // the viewer's colour number: picks the ship picture block and its palette part
    int slot = 0;    // design slot 0..5
    std::string name{};
    int hull = 0;  // hull class 0..5 (the size list highlights it)
    int picture = 0;
    int hull_space = 0;
    int space_used = 0;
    int cost = 0;
    bool can_build = true;  // the hull holds everything (space used <= hull space): the BUILD button exists
    int drive = 0;          // drive type: its name is the technology name list entry 449 + drive
    int parsecs = 0;
    int combat_speed = 0;
    int structure = 0;  // "structure points" line: hull hit points with the best known armour
    int armour = 0;     // armour type: name entry 384 + armour
    int armour_points = 0;
    int shield = 0;  // shield type, 0 = none: name entry 391 + shield
    int shield_strength = 0;
    int shield_blocked = 0;
    int computer = 0;  // computer type: name entry 443 + computer
    int beam_attack = 0;
    int beam_defense = 0;
    int missile_evasion = 0;
    std::vector<DesignWeaponLine> weapons{};
    std::vector<int> specials{};  // special system ids in slot order (name entry 344 + id, description id)
    bool refit = false;           // the cost is a refit price (DesignEditor::refit)
};

// The weapon's damage range with its modifiers applied (docs/re/ship-design-screen.md "Weapon lines").
struct DesignDamage {
    int low = 0;
    int high = 0;
    bool text = false;
};
[[nodiscard]] DesignDamage design_weapon_damage(const CombatRules& combat, int weapon, int mods);

// Builds the view of slot `slot` of player `p` from a design state (players and ships records); the current player and
// the speed switch are set on the copy, as the screen does.
[[nodiscard]] ShipDesignView make_ship_design_view(const DesignRules& design, const CombatRules& combat,
                                                   DesignState state, int p, int slot);

}  // namespace openmoo2::sim
