// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Where a long word that has no mark of the data may be divided (#2601): a few rules of German, no word list.
#include <cstddef>
#include <functional>
#include <string_view>

namespace openmoo2::ui {

// The place of the first letter for the next line, 0 = none. `fits` says whether the letters before a place have room.
// Best is the last joint of a compound with a linking s ("Arbeits-zimmer"), else the last syllable; at least three
// letters stand on each side. The word has the codes of the game's fonts.
[[nodiscard]] std::size_t word_division(std::string_view word, const std::function<bool(std::size_t)>& fits);

}  // namespace openmoo2::ui
