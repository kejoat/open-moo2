// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// What the fleets screen shows (docs/re/fleets-screen.md): the fleet icons of the small star map, per fleet the ships
// in the order of the grid, and a few facts that decide which buttons are lit. Plain records with the original's field
// meanings; the save layer fills them. Read-only.
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "openmoo2/sim/galaxy.hpp"
#include "openmoo2/sim/planets_list_view.hpp"
#include "openmoo2/sim/player_view.hpp"

namespace openmoo2::sim {

// What the ship data panel of the fleets screen says about an own warship (docs/re/fleets-screen.md "Ship data").
struct ShipDetails {
    struct Weapon {
        std::uint8_t id = 0;
        std::uint8_t count = 0;
        std::uint8_t arc = 0;  // the arc bits of the design (1 front, 2 wide front, 4 wide back, 8 back, 16 all round)
        friend bool operator==(const Weapon&, const Weapon&) = default;
    };
    struct Special {
        std::uint8_t id = 0;
        bool damaged = false;  // printed in red
        friend bool operator==(const Special&, const Special&) = default;
    };
    std::uint8_t crew = 0;  // crew level 0..4
    std::uint16_t experience = 0;
    std::uint8_t shield = 0;  // shield type
    std::int32_t attack = 0;  // beam attack and beam defence with every bonus
    std::int32_t defence = 0;
    std::int32_t evasion = 0;  // missile evasion in percent (the ship window)
    std::vector<Weapon> weapons{};
    std::vector<Special> specials{};
    std::int16_t officer = -1;          // leader record, -1 none
    std::int8_t officer_eta = 0;        // turns until the officer arrives (0 = aboard)
    std::uint8_t officer_portrait = 0;  // picture number
    std::uint8_t officer_level = 0;     // 0..5, the rank word
    std::string officer_name{};         // the leader's name and title
    std::string officer_title{};
    std::int16_t destination = -1;  // the star the ship flies to, -1 none
    bool to_extra_star = false;     // it flies through the portal
    friend bool operator==(const ShipDetails&, const ShipDetails&) = default;
};

// What an own ship adds to the figures of its fleet (sim/fleet_details.hpp): the trip planner's numbers.
struct ShipTravel {
    std::uint8_t speed = 0;      // parsecs a turn with the empire's best drive
    std::uint8_t navigator = 0;  // what its officer adds to the whole fleet
    std::uint16_t range = 0;     // parsecs from a colony
    std::uint8_t command = 0;    // command points it uses
    friend bool operator==(const ShipTravel&, const ShipTravel&) = default;
};

// One ship of a fleet as a grid cell shows it.
struct FleetsShip {
    std::uint16_t slot = 0;     // the ship's slot in the ship table (what a move order names)
    std::uint8_t owner = 0;     // empire number
    std::uint8_t colour = 0;    // picture block: the colour number 0..7 of the empire that built it, 8 for others
    std::uint8_t picture = 0;   // the ship's picture number inside the colour's block (ship byte +0x5C)
    std::uint8_t hull = 0;      // hull class (ship byte +0x10)
    std::uint8_t kind = 0;      // ship byte +0x11: 0 ordinary, 1 colony ship, 2 transport, 4 outpost ship
    bool armed = false;         // a warship with at least one weapon
    std::int32_t hits = 0;      // current hit points (armour + structure left)
    std::int32_t max_hits = 0;  // maximum hit points; the damage bar is drawn when `hits` differs
    std::string name{};         // the ship's own name (monster fleets show the first ship's name as the title)
    std::optional<ShipDetails> details{};  // own ships, after fill_fleet_details
    std::optional<ShipTravel> travel{};    // the same
};

// What the fleets screen knows about a star beyond its marker.
struct FleetsStar {
    bool known = false;     // its name is shown: explored, seen by an all-seeing empire or home of a known empire
    bool explored = false;  // the viewer has been there
    std::string leader{};   // the viewer's colony leader at the star, empty none
    std::int32_t leader_eta = 0;
    std::int16_t relocate_to = -1;  // the star the new ships of this star go to, -1 none
};

// Everything the fleet screen shows.
struct FleetsView {
    PlayerId viewer = 0;
    std::int32_t map_scale = 15;                   // the galaxy's map scale (the original's maximum scale variable)
    std::vector<PlanetsMapStar> stars{};           // the small map's stars, in star order
    std::vector<FleetSight> icons{};               // the fleet icons in the original's list order
    std::vector<std::vector<FleetsShip>> ships{};  // per icon (same index): its ships in grid order
    std::vector<FleetsStar> star_facts{};          // same index as `stars`
    std::vector<std::string> race_names{};         // by empire number
    std::uint16_t own_ships = 0;                   // ships of the viewer in orbit, in transit or ordered (modes 0..2)
    bool officers = false;                         // the viewer has at least one hired officer
    // The icon whose ships the grid shows on entering: the first icon of the viewer in list order, -1 when none.
    [[nodiscard]] std::int32_t first_own_icon() const noexcept;
    // The icons in the order of their first ship in the ship table, the order the original keeps its fleets in.
    [[nodiscard]] std::vector<std::int32_t> table_order() const;
    // The fleet the arrows of the fleets and the leaders screen show next (`step` 1 or -1): they walk the fleets in
    // table order, round the ends, not in the order of the icons (verified 2026-12-19, three fleets). `wanted` says
    // which ones count; -1 when there is no other one.
    [[nodiscard]] std::int32_t next_fleet(std::int32_t icon, std::int32_t step,
                                          const std::function<bool(std::size_t icon)>& wanted) const;
};

// Ships that fly together, as the trip planner counts them: the empire's speed plus the best navigator, the shortest
// range, and the sum of the command points. Nothing for an empty list or ships that are not the viewer's.
struct FleetFigures {
    std::int32_t speed = 0;
    std::int32_t range = 0;
    std::int32_t command = 0;
    friend bool operator==(const FleetFigures&, const FleetFigures&) = default;
};
// Of the ships in `selected`, or of all when none is.
[[nodiscard]] std::optional<FleetFigures> fleet_figures(const std::vector<FleetsShip>& ships,
                                                        const std::vector<bool>& selected);

// The grid order of the ships of one fleet: the original's library sort over the keys "hull class x 50 + picture" for
// ordinary ships and -1, -2, -3 for colony ships, transports and outpost ships, highest key first; equal keys end in
// the order its unstable sort leaves them (docs/re/fleets-screen.md "Grid order").
void sort_fleet_ships(std::vector<FleetsShip>& ships);

}  // namespace openmoo2::sim
