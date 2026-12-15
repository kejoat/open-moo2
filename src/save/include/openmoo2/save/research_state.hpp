// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// From a parsed save to the research state (docs/re/research.md, issue #121): the player records with the original's
// load fix-ups, the player count, the game options of the header and the generator state. Only reads.
#include <string_view>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/save/save.hpp"
#include "openmoo2/sim/research.hpp"

namespace openmoo2::save {

inline constexpr std::size_t kStardateOffset = 0x29;             // u32, stardate x 10
inline constexpr std::size_t kInvadersOffset = 0x2E + 0xD3;      // race 13 attacks option
inline constexpr std::size_t kTacticalOffOffset = 0x2E + 0xD8;   // Tactical Combat off
inline constexpr std::size_t kCivilizationOffset = 0x2E + 0xD9;  // 0 pre-warp, 1 average, 2 advanced

// Fails like to_economy_state (too short, count or difficulty out of range); the message names file, offset, value.
[[nodiscard]] Expected<sim::ResearchState, SaveError> to_research_state(const SaveFile& save,
                                                                        std::string_view name = "<save>");

}  // namespace openmoo2::save
