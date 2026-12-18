// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// From a parsed save to the values of the galaxy map's right panel (docs/re/galaxy-map.md "Panel values", #240).
#include <string_view>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/save/save.hpp"
#include "openmoo2/sim/galaxy.hpp"
#include "openmoo2/sim/map_values.hpp"
#include "openmoo2/sim/research_rules.hpp"

namespace openmoo2::save {

// Reads the sums the player record holds, as the original does (it shows the stored sums after a load too, verified
// with edited saves, docs/re/galaxy-map.md). They are the simulation's own numbers: the turn ends with the whole colony
// pass and every command recalculates its colony and the sums of its empire where the original does. Only the research
// estimate is calculated here. Fails like to_research_state, or (count_out_of_range) for a viewer the save does not
// have.
[[nodiscard]] Expected<sim::MapValues, SaveError> to_map_values(const SaveFile& save, sim::PlayerId viewer,
                                                                const sim::ResearchRules& research,
                                                                std::string_view name = "<save>");

}  // namespace openmoo2::save
