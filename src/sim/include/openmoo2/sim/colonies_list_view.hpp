// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// What the colonies list screen shows (docs/re/colonies-list.md): the viewer's colonies in slot order (the screen sorts
// them), each with the values of its row, its scan text and its icon rows, plus the empire readout. Plain records with
// the original's field meanings; the save layer fills them. Read-only.
#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "openmoo2/sim/colony_view.hpp"

namespace openmoo2::sim {

inline constexpr std::int16_t kNoQueueItem = -1;  // queue slot 0 empty
inline constexpr std::int16_t kNoTurns = 10000;   // "never" (no industry): the row shows no turn count

// The planet facts of the scan text (indices into the game's size, climate, gravity and mineral word lists).
struct PlanetFacts {
    std::uint8_t size = 0;     // 0 tiny .. 4 huge
    std::uint8_t climate = 0;  // planet type 0..9
    std::uint8_t gravity = 0;  // 0 low, 1 normal, 2 heavy
    std::uint8_t mineral = 0;  // 0 ultra poor .. 4 ultra rich
};

struct ColoniesListRow {
    std::uint16_t colony = 0;  // colony slot
    std::uint16_t star = 0;
    std::string planet_name{};  // star name and the planet's roman numeral, e.g. "Sol I"
    ColonyView view{};          // pops and production rows (the icon rows and the pop columns)
    PlanetFacts planet{};
    std::int16_t max_population = 0;  // the viewer's race's limit on this planet
    std::int16_t growth = 0;          // sum of the per-race growth values (k)
    bool blockaded = false;           // an enemy blockade at the star (the name shows a second line)
    // Production queue slot 0 (colony +0x115): building id 1..48, negative codes for the special items and ships.
    std::int16_t item = kNoQueueItem;
    std::string item_label{};         // the name of a ship or design item (from the save), else empty
    std::int16_t item_sort_type = 0;  // sort key of the item kind (the producing sort)
    bool autobuild = false;           // colony byte +0x129
    std::int16_t turns = kNoTurns;    // turns until the item is done; kNoTurns = not shown
    bool buyable = false;             // the BUY button is active (affordable, not bought yet, not blockaded)
    bool bought = false;              // BC were paid this turn (colony u16 +0x12C): the button shows its locked frame
    // Sort keys (colony fields).
    std::uint8_t population = 0;
    std::int16_t food = 0;
    std::int16_t industry = 0;
    std::int16_t science = 0;
    std::int16_t bc = 0;
};

// The readout at the bottom right (player record fields).
struct EmpireReadout {
    std::int32_t reserve = 0;  // BC in the treasury
    std::int16_t income = 0;
    std::int16_t population = 0;
    std::int16_t freighters = 0;
    std::int16_t food = 0;
    std::int16_t research = 0;
    std::int16_t command_points = 0;  // what the empire provides, and what its ships use
    std::int16_t command_used = 0;
};

struct ColoniesListView {
    PlayerId viewer = 0;
    std::vector<ColoniesListRow> rows{};  // colonies of the viewer whose byte +6 is 0, in slot order
    EmpireReadout empire{};
};

}  // namespace openmoo2::sim
