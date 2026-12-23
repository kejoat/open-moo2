// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Where an empire's command points come from and what uses them: the numbers of the command summary that a click on
// the command box of the galaxy map opens (docs/re/galaxy-map.md "Command summary", issue #243). The sums are the ones
// Economy::player_upkeep stores.
#include <array>
#include <cstdint>

#include "openmoo2/sim/commands.hpp"
#include "openmoo2/sim/turn.hpp"

namespace openmoo2::sim {

// The command points of an empire by source and use.
struct CommandSummary {
    static constexpr int kStart = 5;  // every empire has these
    // Colonies by their best orbital base: small (1 point), middle (2), large (3).
    int small_bases = 0;
    int middle_bases = 0;
    int large_bases = 0;
    int communication = 0;       // points of the best communication technology (1 to 3 for every base)
    int communication_tech = 0;  // its application number, 0 = none
    int officer = -1;            // the leader whose skill adds points (the best one counts), -1 = none
    int officer_points = 0;
    int race_points = 0;        // two per colony with the race's command ability
    int government_points = 0;  // half as much again with the government that has the bonus
    int total = kStart;

    std::array<int, 9> ships{};  // warships by hull class (class + 1 points each)
    int noncombat = 0;           // ships of the other kinds (1 point each)
    int used = 0;
    int rate = 0;         // BC for every point that is used but missing
    int maintenance = 0;  // BC per turn

    // Points short, 0 when there are enough.
    [[nodiscard]] int missing() const noexcept { return used > total ? used - total : 0; }
    friend bool operator==(const CommandSummary&, const CommandSummary&) = default;
};

// Changes nothing (the tables are lent to the economy for the call).
[[nodiscard]] CommandSummary command_summary(TurnState& state, const TurnRules& rules, PlayerId player);

}  // namespace openmoo2::sim
