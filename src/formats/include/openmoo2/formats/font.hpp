// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Fonts: entry 0 of the font archives. Spec: docs/re/formats/lbx-fonts.md (verified); Python reference
// original/tools/lbxgfx.py. Six fonts with glyph rows coded as skip / colour-slot / end-of-row bytes.
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/formats/gfx_error.hpp"

namespace openmoo2::formats {

inline constexpr std::size_t kFontCount = 6;
inline constexpr std::size_t kFontBlendCount = 16;
inline constexpr std::size_t kFontGlyphStart = 0x239C;  // glyph data; glyph offsets count from here
inline constexpr std::size_t kFontColourSlots = 8;
inline constexpr std::size_t kMaxFontHeight = 256;

// Blend colour of translucent picture pixels (0xF0..0xFF): percent and the colour as 6-bit VGA values.
struct BlendColour {
    std::uint8_t percent = 0;
    std::uint8_t r = 0;
    std::uint8_t g = 0;
    std::uint8_t b = 0;
};

// One font: sizes, widths and glyph offsets.
struct Font {
    std::int16_t height = 0;                   // rows per glyph
    std::int16_t hspace = 0;                   // pixels added after every glyph
    std::int16_t vspace = 0;                   // added to the height for a line feed
    std::array<std::uint8_t, 256> widths{};    // advance widths without hspace
    std::array<std::uint32_t, 256> offsets{};  // glyph offsets from the glyph data start
};

// A font entry: blend table, fonts and their glyph bytes.
struct FontFile {
    std::array<BlendColour, kFontBlendCount> blends{};
    std::array<Font, kFontCount> fonts{};
    std::vector<std::uint8_t> glyph_data{};
};

// A decoded glyph: `height` rows of colour-slot values (0 = transparent, v >= 1 = colour slot v - 1). Rows have at
// least the advance width; the game does not clip, so a row can be longer.
struct Glyph {
    std::uint32_t advance = 0;  // font width of the character (0: never drawn)
    std::vector<std::vector<std::uint8_t>> rows{};
};

// One pixel of a rendered string: position relative to the string origin (outline passes can be negative).
struct TextPixel {
    std::int32_t x = 0;
    std::int32_t y = 0;
    std::uint8_t colour = 0;
};

// Text as a list of coloured pixels.
struct RenderedText {
    std::uint32_t advance = 0;  // pen position after the last glyph (widths + horizontal spacing)
    std::uint32_t height = 0;
    std::vector<TextPixel> pixels{};  // drawing order: later pixels cover earlier ones at the same position
};

// Reads a font entry; a bad height or a short entry is an error.
[[nodiscard]] Expected<FontFile, GfxError> parse_font_file(std::span<const std::uint8_t> entry,
                                                           std::string_view name = "<entry>");

// Pixel rows of one character.
[[nodiscard]] Expected<Glyph, GfxError> decode_glyph(const FontFile& file, std::size_t font, std::size_t code,
                                                     std::string_view name = "<font>");

// A string at (0, 0); `colours` are the eight colour slots (palette indices). Every byte is one character code
// (control codes are not interpreted).
[[nodiscard]] Expected<RenderedText, GfxError> render_text(const FontFile& file, std::size_t font,
                                                           std::span<const std::uint8_t> text,
                                                           const std::array<std::uint8_t, kFontColourSlots>& colours,
                                                           std::string_view name = "<font>");

// Outline passes of a style (0..5) in drawing order as (dx, dy); empty for an unknown style.
[[nodiscard]] std::vector<std::pair<int, int>> style_passes(unsigned style);

// With an outline style: the outline passes in `outline` colour, then the text itself.
[[nodiscard]] Expected<RenderedText, GfxError> render_styled(const FontFile& file, std::size_t font,
                                                             std::span<const std::uint8_t> text,
                                                             const std::array<std::uint8_t, kFontColourSlots>& colours,
                                                             unsigned style, std::uint8_t outline,
                                                             std::string_view name = "<font>");

}  // namespace openmoo2::formats
