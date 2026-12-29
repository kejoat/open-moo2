// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// From a parsed save to the colony and star system views (docs/re/colony-screen.md "Readouts", docs/re/formats/save.md
// "Colony element"). Only reads; values the screen could not draw are errors that name the record, offset and value.
#include <cstdint>
#include <string_view>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/save/save.hpp"
#include "openmoo2/sim/colony_view.hpp"
#include "openmoo2/sim/economy.hpp"
#include "openmoo2/sim/player_view.hpp"

namespace openmoo2::save {

// Offsets inside the colony record (raw bytes) that the colony screen reads.
inline constexpr std::size_t kColonyMoraleOffset = 0x07;
inline constexpr std::size_t kColonyPollutionOffset = 0x08;     // s16
inline constexpr std::size_t kColonyReplicatedOffset = 0x114;   // u8, food made from industry
inline constexpr std::size_t kColonyIndustryTaxOffset = 0x127;  // u16, industry paid as tax
inline constexpr std::size_t kColonyPopulationOffset = 0x0A;
inline constexpr std::size_t kColonyPopOffset = 0x0C;         // u32 per inhabitant
inline constexpr std::size_t kColonyProductionOffset = 0xE7;  // u16 food, industry, research, BC (gross)
inline constexpr std::size_t kColonyPlanetTypeOffset = 0xE2;
inline constexpr std::size_t kColonySpentOffset = 0xEF;           // u8 per kind
inline constexpr std::size_t kColonyNetOffset = 0xF3;             // s16 per kind
inline constexpr std::size_t kColonyBuildingFlagsOffset = 0x136;  // u8 per building id 0..48
inline constexpr std::size_t kPlayerRaceOffset = 0x25;
inline constexpr std::size_t kPlayerGovernmentOffset = 0x89F;
inline constexpr std::size_t kStarGateFirstOffset = 0x3F;   // non-zero: the star has the first kind of gate (icon)
inline constexpr std::size_t kStarGateSecondOffset = 0x40;  // non-zero: the star has the second kind of gate
inline constexpr std::size_t kStarOfficerOffset = 0x42;     // u8 per player; 0xFF none

// The colony screen's data for colony slot `colony`, seen by `viewer`. Fails (count_out_of_range, with the offset)
// for a free or missing colony slot, a planet or owner outside their tables, a planet type above 9, scenery above 2, a
// race above 12 or more pops than the record holds. `options`: whether the icon rows split by the whole net value.
[[nodiscard]] Expected<sim::ColonyView, SaveError> to_colony_view(const SaveFile& save, std::uint16_t colony,
                                                                  sim::PlayerId viewer, const sim::ViewOptions& options,
                                                                  std::string_view name = "<save>");

// The orbit slots of star `star` for the star system popup. Slots whose planet or colony link is damaged are listed as
// empty (the popup only needs what it can open). Fails for a star number outside the star table. `options`: whether the
// orders of other humans are hidden.
[[nodiscard]] Expected<sim::StarSystemView, SaveError> to_star_system_view(const SaveFile& save, std::uint16_t star,
                                                                           sim::PlayerId viewer, std::string_view name,
                                                                           const sim::ViewOptions& options);

// Replaces the maximum populations of the slots (the planets' base values) by the viewer's, with traits and
// technologies, as the original's box shows them. `economy` works with the state of to_economy_state_for.
void fill_viewer_populations(sim::StarSystemView& view, const SaveFile& save, const sim::Economy& economy);

}  // namespace openmoo2::save
