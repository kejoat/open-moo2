// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The texts and readouts of the colony screen (issue #244, docs/re/colony-screen.md "Texts and readouts"): what the
// title, population line, system panel, garrison row, officer panel and production panel show of one colony. Plain
// records with the original's field meanings; the save layer fills them. Read-only.
#include <array>
#include <cstdint>
#include <string>

#include "openmoo2/sim/colony_view.hpp"
#include "openmoo2/sim/galaxy.hpp"

namespace openmoo2::sim {

// One line of the system panel: the planet of an orbit slot and, when it is settled, the colony on it.
struct PanelPlanet {
    bool present = false;
    std::uint16_t planet = 0xFFFF;  // planet table index
    std::uint8_t kind = 3;          // 1 asteroid field, 2 gas giant, 3 planet
    std::uint8_t planet_type = 0;   // climate 0..9: the colony's effective type when a colony (or outpost) exists
    std::uint8_t size = 0;
    std::uint8_t gravity = 1;
    std::uint8_t richness = 2;
    std::uint16_t colony = kNoColony;
    PlayerId owner = 0;
    std::uint8_t owner_colour = 0;
    bool own = false;      // a colony of the viewer
    bool outpost = false;  // colony byte +6
    std::uint8_t population = 0;
    std::int16_t max_population = 0;  // with the viewer's traits and technologies
    std::string owner_race{};
};

// The first item of a build queue with its progress, as the colonies list and the production panel read it.
struct QueueHead {
    std::int16_t item = -1;
    std::string label{};            // name of a ship under construction or of a design slot
    std::int32_t cost = 0;          // the colony's price, 16-bit as in the original
    std::int32_t progress = 0;      // colony +0x125; a bought item: with what was paid (save::queue_head)
    std::int16_t turns = 0;         // turns until done, 10000 = never; 1.31: 1 once bought
    bool bought = false;            // colony +0x12C
    bool refit = false;             // a ship being refitted (mode 4)
    std::uint8_t ship_picture = 0;  // ship items: design picture byte (+0x5C)
    std::uint8_t ship_colour = 0;   // ship items: the picture number of its builder's colour (8 = no empire)
    std::uint8_t ship_kind = 0;     // of a ship under construction: 1 colony ship, 2 transport, 4 outpost ship
};

// The data of the colony panel.
struct ColonyPanelView {
    std::uint16_t colony = 0;
    // fix.ui.star_and_planet_icons: the smallest pictures of the first three climates stand in a wrong order in the
    // file.
    bool tiny_planets_sorted = false;
    std::string star_name{};
    std::string planet_numeral{};  // "I" .. "V"
    std::uint8_t focus = 0xFF;     // colony +0x0B: the kind of colony the title names (0, 1, 2; 0xFF none)
    bool settled = true;           // colony +0x12F non-zero; otherwise the title is the other, flashing one
    bool blockaded = false;        // for the viewer, at the colony's star
    bool plague = false;
    bool boom = false;
    // The population line: thousands from the per-race growth store and the working colonists.
    std::int32_t growth_store = 0;  // sum of colony +0xB4 (10 x s16)
    std::int32_t growth = 0;        // sum of colony +0xC8 (10 x s16)
    std::int32_t employed = 0;
    std::vector<std::string> races{};   // the race name of each empire
    std::int8_t morale = 0;             // colony +7, in steps of 5 %; two steps are one face
    bool grows_food = true;             // colony +0xE0 non-zero
    std::int16_t marines = 0;           // colony +0x130
    std::int16_t armour = 0;            // colony +0x132
    bool marines_improved = false;      // the viewer knows the better infantry (player +0x1A7 == 3)
    bool armour_improved = false;       // the viewer knows the better vehicles (player +0x12F == 3)
    std::int16_t officer = -1;          // leader record of the viewer's officer at the star, -1 none
    std::uint8_t officer_portrait = 0;  // portrait number (leader +0x31)
    std::string officer_name{};
    std::uint8_t officer_turns = 0;  // turns until the officer arrives, 0 = at work
    bool autobuild = false;
    QueueHead head{};
    bool buyable = false;  // BUY is lit: the item can be bought now and the treasury can pay for it
    std::array<PanelPlanet, kOrbitSlots> planets{};
    std::uint8_t own_slot = 0;  // the colony's own line of the system panel (0 .. 4)
};

}  // namespace openmoo2::sim
