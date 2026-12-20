// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The original's blend tables (docs/re/formats/lbx-images.md "Translucent pixels"): translucent pictures hold the pixel
// values 0xF0..0xFF, each a blend class; the screen pixel under it becomes `map[class][old colour]`. A table is built
// from the 16 blend colours of the font archive and the screen palette, and rebuilt whenever the palette changes.
#include <array>
#include <cstdint>

#include "openmoo2/formats/font.hpp"
#include "openmoo2/formats/palette_entry.hpp"

namespace openmoo2::render {

inline constexpr std::size_t kBlendClasses = 16;

struct BlendTable {
    std::array<std::uint8_t, kBlendClasses * 256> map{};  // [class * 256 + old colour]

    [[nodiscard]] std::uint8_t apply(std::uint8_t blend_class, std::uint8_t old_colour) const noexcept {
        return map[static_cast<std::size_t>(blend_class) * 256 + old_colour];
    }
};

// Palette index the original's closest-colour search picks for the 6-bit colour (r, g, b): colour 0 is never chosen;
// the search looks at a box around the colour that grows by 10 per pass (up to 25 passes, then 0) and takes the
// smallest squared distance inside it, the first one in (red, index) order winning a tie.
[[nodiscard]] std::uint8_t closest_colour(const formats::Vga6Palette& palette, int r, int g, int b);

// Class 0 is always 50 % black whatever the font file holds; percent 0 keeps the colour, 100 maps every colour to the
// one closest to the blend colour, anything else to the one closest to (old * (100 - p) + blend * p) / 100 per channel.
[[nodiscard]] BlendTable make_blend_table(const formats::Vga6Palette& palette,
                                          const std::array<formats::BlendColour, formats::kFontBlendCount>& colours);

// The palette lightened by each of the percentages (`percents[k]`, 0..100): for every colour the closest one to the
// same hue with the lightness raised by that part of itself. Ships behind a shield are drawn with them. `listed` is the
// palette of which the original's search list was made: at the start of a battle that of the screen before it, because
// the list is not made again (docs/re/tactical-animations.md "The light of the ship below a shield").
using BrightenTables = std::array<std::array<std::uint8_t, 256>, kBlendClasses>;
[[nodiscard]] BrightenTables make_brighten_tables(const formats::Vga6Palette& palette,
                                                  const std::array<int, kBlendClasses>& percents,
                                                  const formats::Vga6Palette& listed);

}  // namespace openmoo2::render
