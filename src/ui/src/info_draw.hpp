// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Drawing helpers shared by the pages of the information screen (docs/re/info-screen.md "Drawing").
#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/formats/font.hpp"
#include "openmoo2/render/geometry.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/ui/info_screen.hpp"

namespace openmoo2::ui::info {

using Colours = std::array<std::uint8_t, formats::kFontColourSlots>;

// The colour tables of the texts (palette indices per glyph slot).
inline constexpr Colours kNormal{178, 185, 183, 182, 184, 185, 185, 186};
inline constexpr Colours kChosen{178, 191, 183, 185, 187, 188, 191, 191};
inline constexpr Colours kRed{178, 168, 166, 167, 167, 168, 168, 169};
// The texts and curves of the empires, by colour number.
inline constexpr std::array<Colours, 8> kEmpire{{{178, 198, 167, 195, 196, 197, 198, 199},
                                                 {178, 206, 203, 203, 204, 205, 206, 207},
                                                 {178, 214, 211, 211, 212, 213, 214, 215},
                                                 {178, 222, 219, 219, 220, 221, 222, 223},
                                                 {178, 230, 227, 227, 228, 229, 230, 231},
                                                 {178, 238, 235, 235, 236, 237, 238, 239},
                                                 {178, 246, 243, 243, 244, 245, 246, 247},
                                                 {178, 254, 251, 251, 252, 253, 254, 255}}};
inline constexpr std::uint8_t kDarkLine = 177;
inline constexpr std::uint8_t kGreenLine = 185;

// A plate under texts (inclusive corners).
struct Plate {
    std::int32_t x1 = 0;
    std::int32_t y1 = 0;
    std::int32_t x2 = 0;
    std::int32_t y2 = 0;
};
// Plates with cut corners and a lighter left and a darker right edge.
void draw_plates(Surface& surface, std::span<const Plate> plates);
// Fills the area with rows in three alternating colours, starting with the first.
void fill_rows(Surface& surface, const Plate& area, const std::array<std::uint8_t, 3>& rows);

[[nodiscard]] render::TextStyle style(std::size_t font, const Colours& colours);
void print(Surface& surface, const render::FontSet& fonts, const render::TextStyle& style, render::Point at,
           std::string_view text);
// Centred on column `centre_x`.
void print_centred(Surface& surface, const render::FontSet& fonts, const render::TextStyle& style,
                   std::int32_t centre_x, std::int32_t y, std::string_view text);
void line(Surface& surface, render::Point a, render::Point b, std::uint8_t colour);
void draw(Surface& surface, const InfoSprite& sprite, render::Point at);

// The pages (the frame with the chart is drawn before).
void draw_history_page(Surface& surface, const InfoArt& art, const sim::InfoView& view, const InfoState& state);
void draw_technology_page(Surface& surface, const InfoArt& art, const InfoState& state);
void draw_races_page(Surface& surface, const InfoArt& art, const sim::InfoView& view, const InfoState& state);

// The lines of one empire on the statistics page.
struct TraitTexts {
    std::vector<std::string> labels{};  // [1..9] stats, [10..30] abilities, [31] the poor home
    std::array<std::string, 8> governments{};
};
[[nodiscard]] std::vector<std::string> trait_lines(const sim::InfoEmpire& empire, const TraitTexts& texts);

}  // namespace openmoo2::ui::info
