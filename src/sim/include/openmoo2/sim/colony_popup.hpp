// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// What the popup over a beaten colony shows (issue #187, docs/re/turn-sequence.md section 9 "Dialogs of a human
// attacker"): the colony's buildings, shield, people and troops on the left, the attacker's troops and bomb hits on the
// right, and which of its buttons exist. Read from the tables at the moment of the drawing, as the original does after
// every bomb hit.
#include <array>
#include <cstdint>
#include <string>

#include "openmoo2/sim/colony_attack.hpp"
#include "openmoo2/sim/economy.hpp"

namespace openmoo2::sim {

// One side's troops by class: tanks, infantry, militia, rebels.
struct PopupTroops {
    int race = 0;                 // picture group of the owner's race
    std::array<int, 4> counts{};  // as the ground blocks count them
    bool better_tanks = false;    // the owner fields the last class of tanks / infantry: another picture and name
    bool better_infantry = false;
    friend bool operator==(const PopupTroops&, const PopupTroops&) = default;
};

// The data of the colony box of an attack.
struct ColonyPopupView {
    int colony = -1;
    int planet = -1;
    int planet_type = 0;  // climate 0..9
    int planet_size = 0;  // 0..4
    std::string star{};
    int place = 1;  // the planet's place among the star's planets (the numeral of its name)
    int buildings = 0;
    int shield = -1;  // id of the colony's best planetary shield, -1 = none
    int population = 0;
    int colonist_job = 0;  // of the first inhabitant
    PopupTroops defender{};
    PopupTroops attacker{};
    int bombs = 0;            // hits that can be dropped, or are left
    bool biological = false;  // the next hit is a biological weapon's
    bool mind_pick = false;   // the attacker has the pick that mind control needs: the button exists
    MindControlRefusal mind_control = MindControlRefusal::no_mind_pick;
    bool converter = false;
    friend bool operator==(const ColonyPopupView&, const ColonyPopupView&) = default;
};

// `record` = the bombing that runs (its killed troops are subtracted), null before a bombing.
[[nodiscard]] ColonyPopupView colony_popup_view(const EconomyState& state, const ColonyChoice& choice,
                                                const BombRecord* record = nullptr);

// The buttons of the popup from the bottom up.
enum class ColonyPopupButton : std::uint8_t { cancel, bomb, halt, drop_all, invade, mind_control, destroy };
enum class BombingState : std::uint8_t { falling, halted, all, finished };
struct ColonyPopupButtons {
    std::array<ColonyPopupButton, 7> list{};
    int count = 0;
};
// `bombing` null = the first popup. A colony without people only offers CANCEL.
[[nodiscard]] ColonyPopupButtons colony_popup_buttons(const ColonyPopupView& view, const BombingState* bombing);

}  // namespace openmoo2::sim
