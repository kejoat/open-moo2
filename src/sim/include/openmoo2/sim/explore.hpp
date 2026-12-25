// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Which star an exploring ship flies to next (#301, docs/design/scouts.md). Only what the viewer's galaxy view tells is
// used: nothing hidden. No random draws, no state changes; the order itself is a MoveShips command.
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <vector>

#include "openmoo2/sim/commands.hpp"
#include "openmoo2/sim/empire_layout.hpp"
#include "openmoo2/sim/player_view.hpp"

namespace openmoo2::sim {

// The stars the viewer knows to be dangerous: a monster or a guardian he sees there, ships or colonies of an empire he
// is at war with. `war_colour[c]` = the empire with colour c is at war with the viewer, `war_owner[p]` the same by
// empire number.
[[nodiscard]] std::vector<bool> known_danger(const GalaxyView& view, const PerEmpire<bool>& war_owner,
                                             const PerEmpire<bool>& war_colour);

// The star chosen and how many were left out as dangerous.
struct ExploreChoice {
    std::optional<std::size_t> star{};  // none: no star is left that the ship can reach safely
    int guarded = 0;                    // reachable unexplored stars left out because they are dangerous
    bool wait = false;                  // no ship may travel now (hyperspace flux): a star can be left all the same
};

// The star for a ship at star `from`: unexplored, no black hole, not taken by another ship, not dangerous, and the trip
// planner accepts it. The shortest trip wins, then the shortest distance, then the lower number.
[[nodiscard]] ExploreChoice choose_explore_star(const GalaxyView& view, std::size_t from,
                                                const std::vector<bool>& dangerous, const std::vector<bool>& taken,
                                                const std::function<std::optional<MovePlan>(std::size_t)>& plan);

}  // namespace openmoo2::sim
