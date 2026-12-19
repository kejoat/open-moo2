// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The program's own small font (5x7 pixels per letter, drawn at a whole-number scale): for the screens that must work
// before any picture or font of the player's game is available, i.e. the import screen of the first start (#292). It is
// original work (no game data). It knows ASCII, the six German umlauts and the sharp s; any other character is a '?'.
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/render/framebuffer.hpp"
#include "openmoo2/render/geometry.hpp"

namespace openmoo2::render {

inline constexpr std::int32_t kPlainAdvance = 6;  // columns per letter at scale 1 (5 + 1 gap)
inline constexpr std::int32_t kPlainLineHeight =
    12;  // rows per line at scale 1 (an accent row, 7 rows, 2 tail rows, 2 gap)

// Width of the text in pixels (the gap after the last letter is not counted).
[[nodiscard]] std::int32_t plain_text_width(std::string_view utf8, std::int32_t scale) noexcept;

// Draws the text with its top-left corner at `at` (the accent row above the capitals is the first row, the capitals
// start one row lower); parts outside the framebuffer or `clip` (null = none) are cut. Returns the width drawn.
std::int32_t draw_plain_text(Framebuffer8& fb, Point at, std::string_view utf8, std::int32_t scale, std::uint8_t colour,
                             const Rect* clip = nullptr) noexcept;

// Cuts a text that is wider than `width` pixels in the middle and puts "..." there (for paths); other text unchanged.
[[nodiscard]] std::string plain_ellipsis_middle(std::string_view utf8, std::int32_t width, std::int32_t scale);

// Breaks the text into lines of at most `width` pixels at blanks (a word that is longer than a line is cut); a '\n' in
// the text starts a new line.
[[nodiscard]] std::vector<std::string> plain_wrap(std::string_view utf8, std::int32_t width, std::int32_t scale);

}  // namespace openmoo2::render
