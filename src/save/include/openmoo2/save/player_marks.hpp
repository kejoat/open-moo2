// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// What the original's screens note in a game while a player looks around (#259), no orders and no rules: the page and
// the graphs of the information screen, and the colony of a star the player looked at last (docs/re/info-screen.md,
// docs/re/game-menu.md "The switches").
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

#include "openmoo2/save/save.hpp"

namespace openmoo2::save {

inline constexpr std::size_t kPlayerInfoScreenOffset = 0xE5F;  // bits 0..3 the graphs, 4..6 the page
inline constexpr std::size_t kStarLastColonyOffset = 0x17;     // i8 per empire: an orbit (0..4), other = none
inline constexpr std::size_t kColonyNoticeSlot =
    7;  // of a colony's queue words: the last completed item or a code below
inline constexpr std::size_t kColonyOutpostOffset = 0x06;  // not 0 = an outpost

// A click on a graph button writes the four graph bits, leaving the screen writes the page; bit 7 stays as it is.
void set_info_graphs(SaveFile& save, int empire, const std::array<bool, 4>& graphs);
// Remembers the info screen's page.
void set_info_page(SaveFile& save, int empire, std::size_t page);

// The colony that opens for a click on the star: the one looked at last, else the first colony (no outpost) in orbit
// order, whose orbit is noted then. Like the original the noted orbit is only checked for its owner, so it can be an
// outpost that took the place of a lost colony. nullopt = no colony of the empire here.
[[nodiscard]] std::optional<std::uint16_t> colony_to_open(SaveFile& save, std::size_t star, int empire);
// The colony screen opens: notes the colony's orbit for its star. Nothing happens for an outpost.
void note_colony_opened(SaveFile& save, std::size_t colony, int empire);
// What the colony screen tells when it opens: an item that is done (its queue code) or one of the codes below.
inline constexpr std::int16_t kNoColonyNotice = -1;
inline constexpr std::int16_t kNoticeFounded = -39;
inline constexpr std::int16_t kNoticeConquered = -40;
inline constexpr std::int16_t kNoticeLiberated = -41;
// The notice a colony carries.
[[nodiscard]] std::int16_t colony_notice(const SaveFile& save, std::size_t colony) noexcept;
// The player has read it.
void clear_colony_notice(SaveFile& save, std::size_t colony) noexcept;
// A new game that starts with the switch on: no star has an orbit noted (-1) but those with a colony of `empire`.
void note_first_colonies(SaveFile& save, int empire);

}  // namespace openmoo2::save
