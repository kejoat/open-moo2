// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// From a parsed save to the fleets screen view (docs/re/fleets-screen.md): the fleet icons the viewer sees, per fleet
// its ships in grid order, the small star map and the facts that light the buttons. Only reads.
#include <string_view>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/save/save.hpp"
#include "openmoo2/sim/fleets_view.hpp"

namespace openmoo2::save {

inline constexpr std::size_t kShipPictureOffset = 0x5C;  // picture number inside the owner's colour block
inline constexpr std::size_t kLeaderRecordSize = 0x3B;
inline constexpr std::size_t kLeaderCount = 67;
inline constexpr std::size_t kLeaderOwnerOffset = 0x3A;   // empire that hired the officer
inline constexpr std::size_t kLeaderStatusOffset = 0x39;  // signed; below 0 = not an officer of that empire

// Fails like to_game_state for a damaged galaxy block and for a viewer outside the players.
[[nodiscard]] Expected<sim::FleetsView, SaveError> to_fleets_view(const SaveFile& save, sim::PlayerId viewer,
                                                                  std::string_view name = "<save>");

}  // namespace openmoo2::save
