// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Test palette and test picture of the skeleton: proves the whole path indexed canvas -> palette -> window. Not game
// art; made of simple shapes only.
#include "openmoo2/formats/palette.hpp"
#include "openmoo2/render/framebuffer.hpp"

namespace openmoo2::render {

// Palette indices used by the test picture.
inline constexpr std::uint8_t kPatternBackground = 0;  // black
inline constexpr std::uint8_t kPatternBorder = 1;      // white frame
inline constexpr std::uint8_t kPatternFiller = 2;      // dark blue (bars around a centred 640x480 canvas)
inline constexpr std::uint8_t kPatternRampFirst = 16;  // 64 grey steps 16..79
inline constexpr std::uint8_t kPatternHueFirst = 96;   // 96..255: hue ramp, 16 steps over 10 rows

// 256 entries: black, white, dark blue, a grey ramp (16..79) and a hue sweep (96..255); the rest black.
[[nodiscard]] formats::Palette test_palette();

// Draws the picture into the whole framebuffer: a 1-pixel frame, a grey ramp strip, a hue grid, diagonals and a
// checkerboard in the corner, so scaling errors (blur, offset, unequal pixel sizes) are visible.
void draw_test_pattern(Framebuffer8& fb);

}  // namespace openmoo2::render
