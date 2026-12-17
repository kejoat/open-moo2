// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// What the fleets screen shows (docs/re/fleets-screen.md): the fleet icons of the small star map, per fleet the ships
// in the order of the grid, and a few facts that decide which buttons are lit. Plain records with the original's field
// meanings; the save layer fills them. Read-only.
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "openmoo2/sim/galaxy.hpp"
#include "openmoo2/sim/planets_list_view.hpp"
#include "openmoo2/sim/player_view.hpp"

namespace openmoo2::sim {

// One ship of a fleet as a grid cell shows it.
struct FleetsShip {
    std::uint16_t slot = 0;     // the ship's slot in the ship table (what a move order names)
    std::uint8_t owner = 0;     // empire number (the picture comes from the owner's colour)
    std::uint8_t colour = 0;    // picture block: the owner's colour number 0..7, 8 for every other owner
    std::uint8_t picture = 0;   // the ship's picture number inside the colour's block (ship byte +0x5C)
    std::uint8_t hull = 0;      // hull class (ship byte +0x10)
    std::uint8_t kind = 0;      // ship byte +0x11: 0 ordinary, 1 colony ship, 2 transport, 4 outpost ship
    std::int32_t hits = 0;      // current hit points (armour + structure left)
    std::int32_t max_hits = 0;  // maximum hit points; the damage bar is drawn when `hits` differs
    std::string name{};         // the ship's own name (monster fleets show the first ship's name as the title)
};

struct FleetsView {
    PlayerId viewer = 0;
    std::int32_t map_scale = 15;                   // the galaxy's map scale (the original's maximum scale variable)
    std::vector<PlanetsMapStar> stars{};           // the small map's stars, in star order
    std::vector<FleetSight> icons{};               // the fleet icons in the original's list order
    std::vector<std::vector<FleetsShip>> ships{};  // per icon (same index): its ships in grid order
    std::uint16_t own_ships = 0;                   // ships of the viewer in orbit, in transit or ordered (modes 0..2)
    bool officers = false;                         // the viewer has at least one hired officer
    // The icon whose ships the grid shows on entering: the first icon of the viewer in list order, -1 when none.
    [[nodiscard]] std::int32_t first_own_icon() const noexcept;
};

// The grid order of the ships of one fleet: the original's library sort over the keys "hull class x 50 + picture" for
// ordinary ships and -1, -2, -3 for colony ships, transports and outpost ships, highest key first; equal keys end in
// the order its unstable sort leaves them (docs/re/fleets-screen.md "Grid order").
void sort_fleet_ships(std::vector<FleetsShip>& ships);

}  // namespace openmoo2::sim
