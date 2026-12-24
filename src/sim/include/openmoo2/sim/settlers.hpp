// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The colonists of an empire on their way between two stars (#702), as the Remake's turn summary lists them: one group
// for every planet and turn of arrival. Read-only on the game.
#include <cstdint>
#include <vector>

#include "openmoo2/sim/turn.hpp"

namespace openmoo2::sim {

// Colonists that reach the same planet in the same turn.
struct SettlerGroup {
    std::uint16_t planet = 0;
    std::uint8_t star = 0;
    int colony = -1;         // the empire's colony there now, -1 = none any more
    std::uint8_t count = 0;  // colonists
    std::uint8_t turns = 0;  // turn ends until they are there, from 1
    friend bool operator==(const SettlerGroup&, const SettlerGroup&) = default;
};

// The groups of empire `player`, the next arrival first, those of one turn in the order they left.
[[nodiscard]] std::vector<SettlerGroup> settlers_under_way(const TurnState& state, int player);

}  // namespace openmoo2::sim
