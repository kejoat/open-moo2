// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Which signs the fonts of the game's data can show. One list for the drawing (render/text) and for the checks that
// tell an author before the player sees a question mark (#1745).
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>

namespace openmoo2 {

// What is drawn for a code point, in the codes of the fonts (Latin-1): ASCII and the German letters as they are, a few
// signs of typesetting as their simple form ("..." for an ellipsis). Nothing = the fonts have no such sign.
[[nodiscard]] std::optional<std::string_view> font_sign(char32_t code) noexcept;

// The bytes of the first sign of a UTF-8 text, at least 1 and never more than there are; 0 for an empty text.
[[nodiscard]] std::size_t utf8_sign(std::string_view text) noexcept;
// Whether a single sign (UTF-8) can be shown.
[[nodiscard]] bool in_game_fonts(std::string_view sign) noexcept;
// The signs of ASCII under which the German fonts keep their umlauts (docs/re/formats/lbx-text.md).
[[nodiscard]] bool umlaut_in_german_fonts(std::string_view sign) noexcept;

// Adds to `missing` the signs of the text that the fonts do not have and to `turned` those that show as umlauts with
// German data: each sign once, a blank between, and no list grows without end. For the checks of campaigns and mods.
void add_unshown_signs(std::string_view text, std::string& missing, std::string& turned);

// The code point at the start of the text, whose sign has `length` bytes; one that is cut off is none of any font.
[[nodiscard]] char32_t code_point(std::string_view text, std::size_t length) noexcept;

}  // namespace openmoo2
