// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Words that came late into the game's H strings. Only the language an edition was made for has the whole table of 397
// strings; the tables of its other languages are older and end at 390 or 393. The program asks for some of the late
// ones, on the map itself for one, so a player who chose another language of the data could open no map (#2504).
#include <cstddef>
#include <string>
#include <vector>

#include "openmoo2/core/data_language.hpp"

namespace openmoo2::ui {

inline constexpr std::size_t kOldHStrings = 390;  // the shortest table of an edition
inline constexpr std::size_t kAllHStrings = 397;  // the whole one

// Fills an older table up to its whole length with our own words in that language, and gives the number of strings that
// were missing. What the program never asks for stays empty. A table that is shorter than any edition's stays as it is:
// it is damaged, and whoever needs a string of it says so.
std::size_t add_late_words(std::vector<std::string>& strings, DataLanguage language);

}  // namespace openmoo2::ui
