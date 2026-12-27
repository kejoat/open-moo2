// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// A save for more than 8 empires (record layout 2, docs/design/more-empires.md): what refuses it and the way from the
// original's records to the wide ones and back. Only the Remake has such games.
#include <string_view>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/save/save.hpp"

namespace openmoo2::save {

// Whether the save is of a game for more than 8 empires. Such a game may have fewer (all others are out).
[[nodiscard]] inline bool is_wide(const SaveFile& save) noexcept {
    return save.players.size() > kPlayerSlots;
}

// Why such a save cannot be written for the original.
inline constexpr std::string_view kTooManyEmpires =
    "the game is made for more than 8 empires, the original holds 8; it stays a game of the Remake";

// The same game in wide records, with room for the empires 8 to 12: their entries are empty (0, or "none" where 0 is an
// empire or a star), the codes of invaders, guardian, monsters, androids and natives are
// translated. A wide save comes back as it is; an error when a record cannot be written.
[[nodiscard]] Expected<SaveFile, SaveError> widen_save(const SaveFile& save, std::string_view name = "<save>");
// The way back for a wide game with at most 8 empires (count_out_of_range for more): the bytes widen_save() started
// from.
[[nodiscard]] Expected<SaveFile, SaveError> narrow_save(const SaveFile& save, std::string_view name = "<save>");

// Planets whose number fits a byte. With the original's tables a colonist under way, a colony message and the report of
// a sabotage hold only that byte of a planet (sim/src/pop_words.hpp); with one record more they hold the whole number.
inline constexpr std::size_t kPlanetsInAByte = 256;
// The tables of a game with more planets than that: one star record and its five planets more than the original's
// (#1789). New games of the Remake begin with them (NewGameStateInput::room_for_planets).
[[nodiscard]] SaveLayout with_room_for_planets(SaveLayout layout, std::size_t planets) noexcept;
// Gives a loaded game of the Remake these tables when it needs them; true when it did. What was written into the old
// ones keeps its meaning: a word that names a planet by one byte goes on naming that planet.
bool give_planets_room(SaveFile& save);

}  // namespace openmoo2::save
