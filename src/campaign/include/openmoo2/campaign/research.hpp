// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// What the author of a campaign lets research do on a map (#2502, S192; docs/design/campaign.md section 27; Remake
// only): endless levels or none, a highest cost, locked technologies, and what an empire knows at the start. All of it
// becomes orders of the campaign; the locks themselves are notes beside the records (sim/campaign_marks.hpp).
#include "openmoo2/campaign/campaign.hpp"
#include "openmoo2/sim/mission.hpp"
#include "openmoo2/sim/turn.hpp"

namespace openmoo2::campaign {

// What holds on the map: its own words, else those of the campaign.
[[nodiscard]] ResearchLimits research_on(const Campaign& campaign, const Map& map);
// Whether the technology is locked at the start of the map by name; one that only costs too much is not asked here.
[[nodiscard]] bool locked_by_name(const ResearchLimits& limits, int technology);

// The very first thing on a new map: the locks. `step` gets the orders for the journal.
void limit_research(sim::TurnState& game, const sim::TurnRules& rules, const sim::Mission& mission,
                    sim::MissionState& state, const ResearchLimits& limits, Level level, sim::MissionStep& step);
// Behind what comes along: what the author says an empire knows, and what it does not know, goes before it.
void set_knowledge(sim::TurnState& game, const sim::TurnRules& rules, const sim::Mission& mission,
                   sim::MissionState& state, const Map& map, sim::MissionStep& step);

}  // namespace openmoo2::campaign
