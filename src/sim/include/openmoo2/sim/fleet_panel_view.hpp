// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// What the galaxy map's fleet panel shows (docs/re/fleet-panel.md): the ships of the clicked fleet icon in the panel's
// grid order, the title's race name, where the fleet is and which extra buttons the original lights. Plain records;
// the save layer fills them. Read-only.
#include <cstdint>
#include <string>
#include <vector>

#include "openmoo2/sim/empire_layout.hpp"
#include "openmoo2/sim/fleets_view.hpp"
#include "openmoo2/sim/player_view.hpp"

namespace openmoo2::sim {

// Everything the fleet panel of the map shows.
struct FleetPanelView {
    PlayerId viewer = 0;
    std::uint8_t owner = 0;        // the fleet's empire (8 and up: not an empire)
    EmpireLayout layout{};         // the meaning of `owner`
    std::uint8_t colour = 0;       // the owner's picture number (`colour_picture` of an empire's colour)
    std::string race_name{};       // the owner's race name (title "%s Fleet"); empty for owners that are not empires
    std::string head_name{};       // name of the first ship (the title of a monster fleet)
    std::uint16_t star = kNoStar;  // the star the fleet orbits (mode 0 at a star), kNoStar otherwise
    std::uint8_t first_mode = 0;   // mode of the first ship: 0 orbit, 1 transit, 2 move ordered
    bool takes_orders = true;      // the ships can be marked and sent (sim::ship_takes_orders of the first ship)
    std::uint8_t transit_eta = 0;  // turns left of the first ship while it is in transit or ordered (modes 1, 2)
    std::uint16_t transit_star = kNoStar;   // the destination star then (trip number 500 or 1000 + star)
    bool goal_hidden = false;               // ships of another person who can still send them elsewhere (#1265)
    bool to_extra_star = false;             // the destination is the invaders' home beyond the map
    std::vector<FleetsShip> ships{};        // grid order (hull class, picture; colony ships last)
    std::vector<std::string> hull_names{};  // by hull class, from the player's data; the program fills them
    // The extra buttons below CLOSE (docs/re/fleet-panel.md "Buttons"): lit by the fleet's ships and its star.
    bool colonize = false;
    bool outpost = false;
    bool transport = false;
    bool engage = false;
    bool attack = false;
    // The original also lights the first two for the star the fleet is only ordered to; they do nothing there.
    bool ordered_colonize = false;
    bool ordered_outpost = false;
    void light_as_original() noexcept {
        colonize = colonize || ordered_colonize;
        outpost = outpost || ordered_outpost;
    }
    [[nodiscard]] bool own() const noexcept { return owner == viewer; }
    // What the status line says of the ship under the pointer: its name, of a warship of another empire or of the
    // invaders only the class.
    [[nodiscard]] const std::string& ship_label(std::size_t index) const {
        constexpr std::uint8_t kWarship = 0;
        const FleetsShip& s = ships.at(index);
        const bool hidden = !own() && !layout.from_guardian(owner) && s.kind == kWarship && s.hull < hull_names.size();
        return hidden ? hull_names[s.hull] : s.name;
    }
};

}  // namespace openmoo2::sim
