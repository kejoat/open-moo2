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

#include "openmoo2/sim/build_time.hpp"
#include "openmoo2/sim/colony_view.hpp"

namespace openmoo2::sim {

inline constexpr std::int16_t kNoQueueItem = -1;  // queue slot 0 empty

// The planet facts of the scan text (indices into the game's size, climate, gravity and mineral word lists).
struct PlanetFacts {
    std::uint8_t size = 0;     // 0 tiny .. 4 huge
    std::uint8_t climate = 0;  // planet type 0..9
    std::uint8_t gravity = 0;  // 0 low, 1 normal, 2 heavy
    std::uint8_t mineral = 0;  // 0 ultra poor .. 4 ultra rich
};

// What the box of a right click on a colony's name adds to the row (docs/re/colonies-list.md "Never reached in the
// original"). The colony's bytes +0xDD to +0xDF know no race; with fix.ui.planet_numbers the viewer's race counts, as
// in the facts box of a planet (#1705).
struct PlanetNote {
    std::uint8_t food_x2 = 0;  // per farmer, in halves
    std::uint8_t industry = 0;
    std::uint8_t research = 0;
    std::uint8_t special = 0;  // planet +0x0F, 0 none
};

// One colony's line of the colonies list.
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
    bool refit = false;               // the item is a ship that is being refitted
    std::uint8_t ship_kind = 0;       // as in QueueHead
    std::int16_t item_sort_type = 0;  // sort key of the item kind (the producing sort)
    bool autobuild = false;           // colony byte +0x129
    std::int16_t turns = kNoTurns;    // turns until the item is done; kNoTurns = not shown
    bool long_turns = false;          // ViewOptions::long_turns: counts of 10000 and more are shown, too (#2205)
    bool buyable = false;             // the BUY button is active (affordable, not bought yet, not blockaded)
    bool bought = false;              // BC were paid this turn (colony u16 +0x12C): the button shows its locked frame
    // Sort keys (colony fields).
    std::uint8_t population = 0;
    std::int16_t food = 0;
    std::int16_t industry = 0;
    std::int16_t science = 0;
    std::int16_t bc = 0;
    std::int8_t morale = 0;     // colony +7, in steps of 5 %
    bool grows_food = true;     // colony +0xE0 is not 0: otherwise a text stands in the farmers' column
    std::int16_t event = -1;    // the event running at the colony or its star, -1 none (shown with the name)
    std::int32_t distance = 0;  // parsecs from the capital's star, 0 without a capital (the Remake's sort, #436)
    PlanetNote summary{};

    // The row tells a turn count: the original 1 to 9999, with `long_turns` every count.
    [[nodiscard]] bool shows_turns() const noexcept {
        return turns > 0 && turns < (long_turns ? kStalledTurns : kNoTurns);
    }
};

// A star of the small map in the bottom bar (docs/re/colonies-list.md "Star map box").
inline constexpr std::uint8_t kMapStarNoOwner = 8;  // not an empire: a picture number
inline constexpr std::uint8_t kMapStarBlackHole = 10;
inline constexpr std::int32_t kMapStarKeepsColony = -2;
struct ListMapStar {
    std::string name{};  // of an unknown star the words of the data for it (app::show_names), empty without them
    bool known = true;   // the viewer may read its name
    std::int16_t x = 0;
    std::int16_t y = 0;
    // Picture number: the colour (`colour_picture`) of the empire the map shows as the owner, kMapStarNoOwner or
    // kMapStarBlackHole.
    std::uint8_t picture = kMapStarNoOwner;
    // The colony a click scrolls to and the pointer selects: a colony of the viewer that is in the list,
    // kMapStarKeepsColony = nothing to go to.
    std::int32_t colony = kMapStarKeepsColony;
};

// The readout at the bottom right (player record fields).
struct EmpireReadout {
    std::int32_t reserve = 0;  // BC in the treasury
    std::int16_t income = 0;
    std::int16_t population = 0;
    std::int16_t freighters = 0;
    std::int16_t food = 0;
    std::int16_t research = 0;
};

// The colonies list of one empire.
struct ColoniesListView {
    PlayerId viewer = 0;
    std::vector<ColoniesListRow> rows{};  // colonies of the viewer whose byte +6 is 0, in slot order
    EmpireReadout empire{};
    std::string race_name{};           // the viewer's race as the empire's record has it
    std::vector<std::string> races{};  // every empire's race name, by empire number (#466)
    std::uint8_t government = 0;       // the viewer's, 0..7: from 6 on there is no morale
    std::vector<ListMapStar> stars{};
    std::int16_t map_scale = 10;  // the map's largest scale in tenths (10, 15, 20, 30)
    bool half_food = false;       // fix.ui.planet_numbers: the planet's note shows half a unit of food per farmer
};

}  // namespace openmoo2::sim
