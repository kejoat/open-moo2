// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// From a parsed save to the leaders screen view (docs/re/leaders-screen.md): the viewer's first four ship officers and
// first four colony leaders (hired or offered, record order) with the facts of their panels, the stars of the small
// star map and the star line of the colony page. Only reads.
#include <string_view>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/save/save.hpp"
#include "openmoo2/sim/economy.hpp"
#include "openmoo2/sim/leader_rules.hpp"
#include "openmoo2/sim/leaders_screen_view.hpp"

namespace openmoo2::save {

inline constexpr std::size_t kLeaderNameLength = 15;       // record +0: the name text
inline constexpr std::size_t kPlayerCapitalOffset = 0x29;  // player: planet number of the capital (s16)
inline constexpr std::size_t kStarLeaderOffset = 0x42;  // star: + empire = the empire's colony leader record, 0xFF none

// Fails like to_economy_state for a bad table count and like read_galaxy_block for a damaged galaxy block.
[[nodiscard]] Expected<sim::LeadersView, SaveError> to_leaders_view(const SaveFile& save, sim::PlayerId viewer,
                                                                    const sim::EconomyRules& economy,
                                                                    const sim::LeaderRules& leaders,
                                                                    std::string_view name = "<save>");

}  // namespace openmoo2::save
