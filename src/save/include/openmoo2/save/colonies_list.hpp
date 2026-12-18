// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// From a parsed save to the colonies list view (docs/re/colonies-list.md): the viewer's colonies with their rows, scan
// values, queue head and the empire readout. Only reads.
#include <string_view>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/save/save.hpp"
#include "openmoo2/sim/colonies_list_view.hpp"
#include "openmoo2/sim/economy.hpp"

namespace openmoo2::save {

// Offsets inside the player record that the readout reads.
inline constexpr std::size_t kPlayerReserveOffset = 0x32;  // s32
inline constexpr std::size_t kPlayerFreightersOffset = 0x38;
inline constexpr std::size_t kPlayerCommandPointsOffset = 0x3A;
inline constexpr std::size_t kPlayerCommandUsedOffset = 0x3C;
inline constexpr std::size_t kPlayerResearchOffset = 0xAC;
inline constexpr std::size_t kPlayerPopulationOffset = 0xA6;
inline constexpr std::size_t kPlayerFoodOffset = 0xB0;
inline constexpr std::size_t kPlayerIncomeOffset = 0xB2;
inline constexpr std::size_t kPlayerDesignNamesOffset = 0x326;  // design records of 99 bytes, the name first

// The roman numeral the list shows after the star name: the planet's place among the star's planets (1-based), "I" to
// "V"; a larger place (not possible with 5 orbit slots) is written as a plain number.
[[nodiscard]] std::string roman_planet_number(std::size_t place);

// Fails like to_colony_view for a damaged colony of the viewer (named record, offset and value) and like
// to_economy_state for a bad table count.
[[nodiscard]] Expected<sim::ColoniesListView, SaveError> to_colonies_list_view(const SaveFile& save,
                                                                               sim::PlayerId viewer,
                                                                               const sim::EconomyRules& rules,
                                                                               std::string_view name = "<save>");

}  // namespace openmoo2::save
