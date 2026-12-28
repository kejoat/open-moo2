// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// From a parsed save to the fleets screen view (docs/re/fleets-screen.md): the fleet icons the viewer sees, per fleet
// its ships in grid order, the small star map and the facts that light the buttons. Only reads.
#include <cstdint>
#include <optional>
#include <string_view>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/save/save.hpp"
#include "openmoo2/sim/fleets_view.hpp"
#include "openmoo2/sim/player_view.hpp"

namespace openmoo2::save {

inline constexpr std::size_t kShipPictureOffset = 0x5C;  // picture number inside the builder's colour block
inline constexpr std::size_t kShipBuilderOffset = 0x5D;  // the empire that built it (the owner is at +0x63)
inline constexpr std::size_t kLeaderRecordSize = 0x3B;
inline constexpr std::size_t kLeaderCount = 67;
inline constexpr std::size_t kLeaderOwnerOffset = 0x3A;   // empire that hired the officer
inline constexpr std::size_t kLeaderStatusOffset = 0x39;  // signed; below 0 = not an officer of that empire

// The owner mark of a star as the original recomputes it whenever it redraws its icons (docs/re/labels.csv star_mark):
// the viewer when it has a colony there, else the visible empire with the most colonies (lowest number on a tie), else
// -1. The mark byte stored in the file is stale data: the fleets screen and the planets list both show this value
// (#155).
[[nodiscard]] int star_mark(const SaveFile& save, const Star& star, sim::PlayerId viewer, bool all_seeing);

// May `viewer` be told the name of star number `star`: explored, seen by an all-seeing empire or home of an empire it
// knows. The one answer of the fleets screen and of the sentences that name a star nobody may have visited (#2023).
[[nodiscard]] bool star_name_known(const SaveFile& save, sim::PlayerId viewer, std::size_t star);

// Fails like to_game_state for a damaged galaxy block and for a viewer outside the players.
[[nodiscard]] Expected<sim::FleetsView, SaveError> to_fleets_view(const SaveFile& save, sim::PlayerId viewer,
                                                                  std::string_view name,
                                                                  const sim::ViewOptions& options);

// The fleet of the map view (a number into `view.fleets`) that holds the save's ship `slot`; nullopt when there is
// none. The view numbers only the ships on the map, so the two numbers differ as soon as a slot before it is free.
[[nodiscard]] std::optional<std::size_t> fleet_of_slot(const SaveFile& save, const sim::GalaxyView& view,
                                                       std::uint16_t slot);
// The reverse: the slot in the save's ship table of a fleet's first ship. FleetSight::members counts only the ships on
// the map, so it differs from the slot after every free slot and every ship still being built.
[[nodiscard]] std::optional<std::uint16_t> slot_of_fleet(const SaveFile& save, const sim::FleetSight& fleet);

}  // namespace openmoo2::save
