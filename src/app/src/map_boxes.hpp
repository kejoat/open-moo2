// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// What a click on the five pictures of the galaxy map's right panel opens (issue #243, docs/re/galaxy-map.md "The boxes
// behind the panel values"): the tax box, the command summary, the freighter box and the help windows.
#include <functional>
#include <memory>
#include <string>

#include "openmoo2/app/app.hpp"
#include "openmoo2/sim/command_summary.hpp"
#include "openmoo2/sim/turn.hpp"
#include "openmoo2/ui/galaxy_map.hpp"

namespace openmoo2::app {

// The rule tables of the running game with its options.
using TurnRulesSource = std::function<std::unique_ptr<sim::TurnRules>()>;

void install_map_boxes(Session& session, ui::GalaxyMapScreen& map, TurnRulesSource rules);

// F4 of the original without a relocation between two stars: the notice that says so.
[[nodiscard]] ui::Transition relocation_notice(Session& session);
// The player whose game is shown has a colony at the star.
[[nodiscard]] bool has_own_colony(const Session& session, std::size_t star);

// The text of the command summary box in the player's own words.
[[nodiscard]] std::string command_summary_text(Session& session, const sim::TurnState& state,
                                               const sim::CommandSummary& summary);

}  // namespace openmoo2::app
