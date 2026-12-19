// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// What the galaxy map's fleet panel shows (docs/re/fleet-panel.md): the ships of the clicked fleet icon in the panel's
// grid order, the title's race name, where the fleet is and which extra buttons the original lights. Plain records;
// the save layer fills them. Read-only.
#include <cstdint>
#include <string>
#include <vector>

#include "openmoo2/sim/fleets_view.hpp"
#include "openmoo2/sim/player_view.hpp"

namespace openmoo2::sim {

struct FleetPanelView {
    PlayerId viewer = 0;
    std::uint8_t owner = 0;        // the fleet's empire (8 and up: not an empire)
    std::string race_name{};       // the owner's race name (title "%s Fleet"); empty for owners that are not empires
    std::string head_name{};       // name of the first ship (the title of a monster fleet)
    std::uint16_t star = kNoStar;  // the star the fleet orbits (mode 0 at a star), kNoStar otherwise
    std::uint8_t first_mode = 0;   // mode of the first ship: 0 orbit, 1 transit, 2 move ordered
    bool takes_orders = true;      // the ships can be marked and sent (sim::ship_takes_orders of the first ship)
    std::uint8_t transit_eta = 0;  // turns left of the first ship while it is in transit or ordered
    std::uint16_t transit_star = kNoStar;  // the destination star of such a fleet (trip number 500 or 1000 + star)
    std::vector<FleetsShip> ships{};       // grid order (hull class, picture; colony ships last)
    // The extra buttons below CLOSE (docs/re/fleet-panel.md "Buttons"): lit by the fleet's ships and its star.
    bool colonize = false;
    bool outpost = false;
    bool transport = false;
    bool engage = false;
    bool attack = false;
    [[nodiscard]] bool own() const noexcept { return owner == viewer; }
};

}  // namespace openmoo2::sim
