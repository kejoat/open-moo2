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

}  // namespace openmoo2::save
