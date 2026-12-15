// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The viewer's own tiny text font (3 x 5 pixels, upper case, digits and common punctuation; lower case is shown as
// upper case, unknown characters as a box). Own design, no game data: the viewer's menus must work before any game
// font is known to be valid. Drawn at an integer scale.
#include <cstdint>
#include <string_view>

#include "openmoo2/render/framebuffer.hpp"

namespace openmoo2::viewer {

inline constexpr std::int32_t kGlyphW = 3;
inline constexpr std::int32_t kGlyphH = 5;

// Width in pixels of `text` at `scale` (4 columns per character: 3 + 1 gap, no trailing gap).
[[nodiscard]] std::int32_t text_width(std::string_view text, std::int32_t scale) noexcept;
// Draws `text` with its top-left corner at (x, y); returns the x position after the last character. Clipped.
std::int32_t draw_text(render::Framebuffer8& canvas, std::int32_t x, std::int32_t y, std::string_view text,
                       std::uint8_t colour, std::int32_t scale = 2);

}  // namespace openmoo2::viewer
