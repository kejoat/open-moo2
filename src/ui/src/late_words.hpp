// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// What came late into the game's texts. Only the language an edition was made for has the whole tables: 397 H strings
// and 707 help pages. The tables of its other languages can be older, with 390 or 393 strings and 704 pages. The
// program counts as the whole ones do. On the map it asked for a string that an older table lacks, so a player who had
// chosen another language of the data could open no map, and a right click showed the help of the next field (#2504).
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "openmoo2/core/data_language.hpp"

namespace openmoo2::ui {

inline constexpr std::size_t kOldHStrings = 390;  // the shortest table of an edition
inline constexpr std::size_t kAllHStrings = 397;  // the whole one
inline constexpr std::size_t kOldHelpPages = 704;
inline constexpr std::size_t kFilledHelpPages = 705;  // the last two of 707 told of a service that is gone

// Fills an older table up to its whole length with our own words in that language, and gives the number of strings that
// were missing. A table that is shorter than any edition's stays as it is: it is damaged, and whoever needs a string of
// it says so.
std::size_t add_late_words(std::vector<std::string>& strings, DataLanguage language);

// The older help (entry 0 of its archive) with every page at the number the whole one has it at, and with our own words
// on a page it lacks. Empty when `entry` is not an older help: then it is to be read as it is.
[[nodiscard]] std::vector<std::uint8_t> filled_help(std::span<const std::uint8_t> entry, DataLanguage language);

}  // namespace openmoo2::ui
