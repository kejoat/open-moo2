// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The ship part of the campaign bag.
#include "openmoo2/campaign/bag.hpp"

namespace openmoo2::campaign {

// The free places for ships that come along: those that the starting orders of the author need are kept for them.
[[nodiscard]] int arrival_room(const sim::TurnState& game, const sim::Mission& mission);
void pack_fleet(Bag& out, const Bag& along, const sim::TurnState& game, int who, bool ships, bool designs,
                const sim::DesignRules* rules = nullptr);
void land_fleet(Bag& along, const Bag& bag, const Bring& bring, Level level, const LeaderChoice& choice,
                sim::TurnState& game, const sim::TurnRules& rules, const sim::Mission& mission,
                sim::MissionState& state);

}  // namespace openmoo2::campaign
