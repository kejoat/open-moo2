// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Which ships of a fleet a key marks (#296, docs/design/comfort-features.md): the fleet panel and the fleets screen use
// the same rules. Only marks; the orders go the way they always go.
#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

#include "openmoo2/sim/fleets_view.hpp"

namespace openmoo2::ui {

// Which ships a mark key selects.
enum class FleetMark : std::uint8_t {
    all,
    none,
    armed,      // every ship able to fight
    one_class,  // one class: warships of one hull, or the colony ships, transports or outpost ships
};

// The new marks of `ships`; nullopt when no ship fits (the marks stay then). `listed` says which ships the player sees
// (the filters of the fleets screen), the others are never marked. One class = the class of ship `pointed`, or without
// one the class after the one marked now, in the order of the list, round the end.
[[nodiscard]] std::optional<std::vector<bool>> fleet_marks(const std::vector<sim::FleetsShip>& ships, FleetMark what,
                                                           const std::vector<bool>& now,
                                                           std::optional<std::size_t> pointed,
                                                           const std::vector<bool>& listed);

}  // namespace openmoo2::ui
