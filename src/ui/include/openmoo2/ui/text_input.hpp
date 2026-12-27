// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Comparing what a player types with the names in a list (find, encyclopedia). The typing itself: text_edit.hpp.
#include <cstdint>
#include <string>
#include <string_view>

namespace openmoo2::ui {

// The letter without its accent, in the same case, for the Latin-1 letters U+00C0 .. U+00FF; 0 = none.
[[nodiscard]] char base_letter(std::uint32_t cp) noexcept;

// Lower case without accents, for searching: an umlaut becomes its base letter, or with `two_letters` the letter and
// "e"; the sharp s becomes "ss".
[[nodiscard]] std::string fold_for_search(std::string_view utf8, bool two_letters);
// Whether `needle` is part of `text`, upper and lower case and umlauts not counting ("ü" is found by "u" and by "ue").
[[nodiscard]] bool text_matches(std::string_view text, std::string_view needle);
// Whether `text` begins with `needle` in the same sense.
[[nodiscard]] bool text_starts_with(std::string_view text, std::string_view needle);

}  // namespace openmoo2::ui
