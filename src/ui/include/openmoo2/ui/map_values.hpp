// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The values of the player's empire in the right panel of the galaxy map (docs/re/galaxy-map.md "Panel values", #240):
// money, command points, food, freighters and research, drawn over the five pictures of the frame.
#include <array>
#include <cstdint>
#include <string>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/sim/map_values.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/surface.hpp"

namespace openmoo2::ui {

// The mouse fields of the five boxes, as the original sets them up (both corners inside).
enum class ValueBox : std::uint8_t { money, command, food, freighters, research };
inline constexpr std::array<render::Rect, 5> kValueBoxes{
    {{545, 49, 69, 71}, {545, 122, 69, 71}, {545, 197, 69, 71}, {545, 270, 69, 71}, {545, 344, 69, 72}}};

// The words around the numbers, in the language of the player's data.
struct MapValueTexts {
    std::string money_unit{};
    std::string research_unit{};
    char thousands = ',';
    // H strings: a field was completed, no target is chosen, one turn left, several turns left (each with one "%d").
    std::string pending{};
    std::string no_target{};
    std::string one_turn{};
    std::string turns{};
};

// The monetary unit of a text language (Assets::language): German "MC", every other "BC".
[[nodiscard]] inline std::string money_unit(unsigned language) {
    return language == 1 ? "MC" : "BC";
}

// What the map writes between a stardate's whole part and its tenth, and the whole date from the stardate x 10
// (Assets::language): "3500,1" in German and French, "3500.1" in every other language. Our own texts use it too (#873).
[[nodiscard]] inline char stardate_separator(unsigned language) noexcept {
    return language == 1 || language == 2 ? ',' : '.';
}
[[nodiscard]] std::string stardate_words(std::int64_t stardate_x10, unsigned language);

// The units and texts from the player's data.
[[nodiscard]] Expected<MapValueTexts, std::string> load_map_value_texts(Assets& assets);

// A number as the panel writes it: groups of three digits joined by `separator`, '-' in front when negative.
[[nodiscard]] std::string grouped_number(std::int32_t value, char separator);

// The font and the glyph spacing the original picks for a text of a box: spacing 2, then 1, then the next smaller font,
// until the text is narrower than the box; the last try stays when even `min_font` does not fit.
struct ValueFit {
    std::size_t font = 2;
    std::int32_t spacing = 2;
};
[[nodiscard]] ValueFit fit_value_text(const render::FontSet& fonts, const std::string& text, std::size_t min_font);

// The pulse of the red (negative) numbers: a counter that runs 0..8 and back, one step per drawing of the map. The
// remake steps it with the screen clock.
inline constexpr std::uint8_t kValuePulseTop = 8;
[[nodiscard]] std::uint8_t value_pulse(std::uint32_t steps) noexcept;

// Draws the values with the original's fonts, colours and places; `shift` moves them with the boxes (a larger canvas).
// Returns the style of the last text (the research box's lowest line): the original's freighter box prints its own text
// in whatever style was used last.
render::TextStyle draw_map_values(Surface& surface, const render::FontSet& fonts, const MapValueTexts& texts,
                                  const sim::MapValues& values, std::uint8_t pulse = 0, render::Point shift = {});

}  // namespace openmoo2::ui
