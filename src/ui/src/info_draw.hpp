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
// The row of an empire, also of one beyond the eighth.
[[nodiscard]] Colours empire_text(const Surface& surface, std::uint8_t colour);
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

[[nodiscard]] bool sprite_hit(const InfoSprite& sprite, render::Point corner, render::Point at);

// Places the entries of a list: each takes its height and a gap; one that would end below `bottom` starts a page.
void place_entries(std::vector<InfoListEntry>& entries, std::int32_t top, std::int32_t bottom, std::int32_t gap);
// The entry at a point of the page of a list whose entries are `width` pixels wide from `x`, or -1.
// `below`: so many lines under an entry belong to it, too, also where the next one stands already.
[[nodiscard]] int list_entry_at(const std::vector<InfoListEntry>& entries, std::size_t page, std::int32_t x,
                                std::int32_t width, render::Point at, std::int32_t below = 0);
[[nodiscard]] std::size_t page_count(const std::vector<InfoListEntry>& entries);
// The two arrows of a paged list: the filled one in a direction that has more pages.
void draw_arrows(Surface& surface, const InfoArt& art, render::Point up, render::Point down, std::size_t page,
                 std::size_t pages);
// Centred lines in a box `width` wide from `at.x`, the block centred on row `at.y`.
void print_block(Surface& surface, const render::FontSet& fonts, const render::TextStyle& style, render::Point at,
                 std::int32_t width, std::string_view text);
// Lines of `width` pixels with the words spread over it, the last line of a paragraph left aligned.
void print_justified(Surface& surface, const render::FontSet& fonts, const render::TextStyle& style, render::Point at,
                     std::int32_t width, std::string_view text);

// The pages (the frame with the chart is drawn before).
void draw_history_page(Surface& surface, const InfoArt& art, const sim::InfoView& view, const InfoState& state);
void draw_technology_page(Surface& surface, const InfoArt& art, const InfoState& state);
void draw_races_page(Surface& surface, const InfoArt& art, const sim::InfoView& view, const InfoState& state);
// The pages of the race statistics (at least one).
[[nodiscard]] std::size_t race_pages(const sim::InfoView& view, const InfoPlaces& places) noexcept;
// A game with more than 8 empires in the graph: a click on a name lights its curve. The empire whose name is at the
// point, or -1.
[[nodiscard]] bool lights_curves(const sim::InfoView& view) noexcept;
[[nodiscard]] int name_at(const sim::InfoView& view, const InfoPlaces& places, render::Point at);
[[nodiscard]] render::Rect name_field(const sim::InfoView& view, const InfoPlaces& places, std::size_t empire);
// The help areas of the lines of the statistics page (none on the other pages).
[[nodiscard]] std::vector<help::StatisticsHelp> statistics_help(const render::FontSet& fonts, const sim::InfoView& view,
                                                                const InfoState& state);

void draw_summary_page(Surface& surface, const InfoArt& art, const InfoState& state);
void draw_reference_page(Surface& surface, const InfoArt& art, const InfoState& state);

// The Remake's own pages (info_own_pages.cpp, #2416): the curves with the line below them that the keys stand on, and
// the game with the wars; their titles, the font a title fits in, and their buttons: the painted one of their place
// with a word made of letters of the five painted ones. No picture when one of these is missing.
[[nodiscard]] render::Rect turn_strip(const InfoPlaces& places) noexcept;
void draw_over_time_page(Surface& surface, const InfoArt& art, const InfoState& state);
void draw_game_page(Surface& surface, const InfoArt& art, const InfoState& state);
[[nodiscard]] std::string own_page_title(InfoPage page, bool german);
[[nodiscard]] std::size_t title_font(const InfoArt& art, const InfoPlaces& places, std::string_view title);
[[nodiscard]] std::array<InfoSprite, 2> own_menu_button(const InfoArt& art, InfoPage page,
                                                        const formats::Vga6Palette& palette);

// The texts of the two last pages; the result is the first error (empty = none).
// Breaks the messages into lines and pages for the size of `places`.
void place_summary(InfoArt& art, const InfoPlaces& places);
// The pages of the reference's lists for the rows of `places`.
void place_reference(InfoArt& art, const InfoPlaces& places);
[[nodiscard]] std::string load_summary(Assets& assets, const sim::InfoView& view, std::span<const SummaryRow> own_rows,
                                       InfoArt& art);
[[nodiscard]] std::string load_reference(Assets& assets, InfoArt& art);
// Input of the two last pages: the pointer chooses, a click turns pages and opens texts.
inline constexpr std::int32_t kListX = 223;
void hover_summary(const InfoArt& art, InfoState& state, render::Point at);
void click_summary(const InfoArt& art, InfoState& state, render::Point at);
void turn_summary_page(const InfoArt& art, InfoState& state, int step);
void turn_category_page(const InfoArt& art, InfoState& state, int step);
void hover_reference(const InfoArt& art, InfoState& state, render::Point at);
void click_reference(const InfoArt& art, InfoState& state, render::Point at);
// The places of the keyboard on these two pages, as an area of their own when there is one, with the arrows that turn
// the page: the messages in sight; the two lists, or the entries in sight of an open category.
void mark_summary(const InfoArt& art, const InfoState& state, MarkFields& out);
void mark_reference(const InfoArt& art, const InfoState& state, MarkFields& out);
// BACK of an open category or topic; empty on the main page.
[[nodiscard]] render::Rect reference_back(const InfoArt& art, const InfoState& state);
// Up or down from the marked entry of a paged list: the name of the next one, whose page is shown then. None = `name`
// is no entry of one.
std::optional<std::int64_t> next_message(const InfoArt& art, InfoState& state, std::int64_t name, MarkStep step);
std::optional<std::int64_t> next_reference_entry(const InfoArt& art, InfoState& state, std::int64_t name,
                                                 MarkStep step);
// The number after or before `at` of `count`, round the end.
[[nodiscard]] inline std::size_t beside(std::size_t at, std::size_t count, MarkStep step) noexcept {
    return (at + (step == MarkStep::down ? 1 : count - 1)) % count;
}
// The name of the row of the main page that opens `state`'s category or topic; none when neither is open.
[[nodiscard]] std::optional<std::int64_t> opened_row(const InfoState& state);
// The field of an arrow picture, empty without one.
[[nodiscard]] inline render::Rect field_of(const InfoSprite& sprite, render::Point at) {
    return sprite ? render::Rect{at.x, at.y, sprite->size.w, sprite->size.h} : render::Rect{};
}
// The message under the pointer, or -1.
[[nodiscard]] int message_at(const InfoArt& art, const InfoState& state, render::Point at);

// The lines of one empire on the statistics page.
struct TraitTexts {
    std::vector<std::string> labels{};  // [1..9] stats, [10..30] abilities, [31] the poor home
    std::array<std::string, 8> governments{};
};
[[nodiscard]] std::vector<std::string> trait_lines(const sim::InfoEmpire& empire, const TraitTexts& texts);

}  // namespace openmoo2::ui::info
