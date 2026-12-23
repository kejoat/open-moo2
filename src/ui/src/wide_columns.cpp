// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/wide_columns.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <format>
#include <string>

#include "openmoo2/ui/colonies_list_screen.hpp"

namespace openmoo2::ui {
namespace {

constexpr std::int32_t kHeadingMiddle = 21;  // of the colonies list: the row in the middle of the lettering
constexpr std::uint8_t kFirstGovernmentWithoutMorale = 6;

// What a cell of the colonies list shows.
struct CellText {
    std::string line{};
    std::string below{};  // smaller
    bool bad = false;     // the line in the game's red
    bool below_bad = false;
};

// The texts of one colony in one column.
CellText colony_cell(const sim::ColoniesListRow& row, ColonyColumn what, std::uint8_t government) {
    const auto left_over = [&](std::size_t kind) {
        const sim::ProductionRow& made = row.view.production.at(kind);
        return static_cast<int>(static_cast<std::int16_t>(made.total)) - made.spent;
    };
    switch (what) {
        case ColonyColumn::population:
            return {
                .line = std::format("{}/{}", static_cast<int>(row.population), static_cast<int>(row.max_population)),
                .below = std::format("{:+}k", static_cast<int>(row.growth)),
                .below_bad = row.growth < 0};
        case ColonyColumn::morale:
            return government >= kFirstGovernmentWithoutMorale
                       ? CellText{.line = "-"}
                       : CellText{.line = std::format("{:+}%", row.morale * 5), .bad = row.morale < 0};
        case ColonyColumn::food:
            return {.line = std::format("{:+}", left_over(0)), .bad = left_over(0) < 0};
        case ColonyColumn::industry:
            return {.line = std::to_string(left_over(1)), .bad = left_over(1) < 0};
        case ColonyColumn::pollution:
            return {.line = std::to_string(static_cast<int>(row.view.pollution))};
        case ColonyColumn::science:
            return {.line = std::to_string(left_over(2)), .bad = left_over(2) < 0};
        case ColonyColumn::bc:
            return {.line = std::format("{:+}", left_over(3)), .bad = left_over(3) < 0};
    }
    return {};
}

// The colours of the list's own texts (docs/re/colonies-list.md "Colour sets").
render::TextStyle cell_style(std::size_t font, bool bad, bool selected) {
    constexpr std::size_t kSlots = formats::kFontColourSlots;
    constexpr std::array<std::uint8_t, kSlots> kNormal{0xF5, 0xFD, 0xFC}, kBright{0xF4, 0x85, 0x84},
        kRed{0xEC, 0xEE, 0xED}, kRedBright{0xEC, 0xEF, 0xEE};
    render::TextStyle style;
    style.font = font;
    style.colours = bad ? (selected ? kRedBright : kRed) : (selected ? kBright : kNormal);
    style.outline_style = 1;
    style.outline_colour = 0x50;
    return style;
}

// The small picture that heads a column.
const render::Sprite* heading_picture(const ColoniesListArt& art, ColonyColumn what) {
    constexpr std::size_t kPollution = 9;  // the small pictures: 0..3 one unit of each output, 9 industry lost
    switch (what) {
        case ColonyColumn::population:
            return nullptr;
        case ColonyColumn::morale:
            return art.faces[0].get();
        case ColonyColumn::food:
            return art.wee_icons[0].get();
        case ColonyColumn::industry:
            return art.wee_icons[1].get();
        case ColonyColumn::pollution:
            return art.wee_icons[kPollution].get();
        case ColonyColumn::science:
            return art.wee_icons[2].get();
        case ColonyColumn::bc:
            return art.wee_icons[3].get();
    }
    return nullptr;
}

// Where a picture has pixels: the small ones stand in a larger empty frame.
render::Rect visible_part(const render::Sprite& picture) {
    render::Framebuffer8 on_black(picture.size, 0);
    render::Framebuffer8 on_white(picture.size, 255);
    render::draw_sprite(on_black, picture, {0, 0}, nullptr);
    render::draw_sprite(on_white, picture, {0, 0}, nullptr);
    render::Point from{picture.size.w, picture.size.h};
    render::Point to{-1, -1};
    for (std::int32_t y = 0; y < picture.size.h; ++y) {
        for (std::int32_t x = 0; x < picture.size.w; ++x) {
            if (on_black.at({x, y}) == on_white.at({x, y})) {
                from = {std::min(from.x, x), std::min(from.y, y)};
                to = {std::max(to.x, x), std::max(to.y, y)};
            }
        }
    }
    return to.x < 0 ? render::Rect{0, 0, picture.size.w, picture.size.h}
                    : render::Rect{from.x, from.y, to.x - from.x + 1, to.y - from.y + 1};
}

}  // namespace

// A column heading in capitals, made shorter or smaller to fit.
void draw_column_heading(Surface& surface, const render::FontSet& fonts, const ColumnHeading& heading,
                         Language language, const HeadingColours& colours, render::Point middle, std::int32_t width) {
    constexpr std::size_t kFont = 2, kSmallFont = 1;
    const NativePainter painter(surface, surface.palette(), &fonts);
    TextLook look{.font = kFont, .shade = colours.shade, .body = colours.body, .outline = 1, .hspace = 1, .bold = true};
    std::string words = upper_utf8(heading.words.in(language));
    if (painter.width(look, words) > width) {
        words = upper_utf8(heading.brief.in(language));
    }
    if (painter.width(look, words) > width) {
        look.font = kSmallFont;
    }
    painter.text(look, {middle.x, middle.y - fonts.faces.at(look.font).height / 2}, words, TextPlace::centre);
}

// The additional columns of the wide colonies list.
void draw_colony_columns(Surface& surface, const ColoniesListArt& art, const sim::ColoniesListView& view,
                         const ColoniesListState& state, const ColoniesListLayout& layout) {
    if (!art.fonts) {
        return;
    }
    const render::FontSet& fonts = *art.fonts;
    surface.clear_clip();
    for (const ColoniesListLayout::Column& column : layout.columns) {
        const std::int32_t middle = column.x + column.w / 2;
        if (const render::Sprite* picture = heading_picture(art, column.what)) {
            const render::Rect seen = visible_part(*picture);
            surface.draw(*picture, {middle - seen.x - seen.w / 2, kHeadingMiddle - seen.y - seen.h / 2});
        } else if (column.what == ColonyColumn::population) {
            constexpr HeadingColours kGrey{.shade = {26, 26, 26}, .body = {38, 38, 38}};
            draw_column_heading(surface, fonts, kPopulationHeading, art.german ? Language::german : Language::english,
                                kGrey, {middle, kHeadingMiddle}, column.w - 12);
        }
        for (std::size_t r = 0; r < layout.rows() && state.first + r < state.order.size(); ++r) {
            const sim::ColoniesListRow& row = view.rows[state.order[state.first + r]];
            const bool selected = static_cast<std::int32_t>(row.colony) == state.selected;
            const CellText text = colony_cell(row, column.what, view.government);
            const std::int32_t y = kListRowTop + kListRowPitch * static_cast<std::int32_t>(r);
            const auto print = [&](std::size_t font, bool bad, const std::string& words, std::int32_t down) {
                const render::TextStyle style = cell_style(font, bad, selected);
                render::draw_text(surface.pixels(), fonts, style,
                                  {middle + 1 - render::text_width(fonts, style, words) / 2, y + down}, words, nullptr);
            };
            print(2, text.bad, text.line, text.below.empty() ? 5 : 0);
            if (!text.below.empty()) {
                print(1, text.below_bad, text.below, 14);
            }
        }
    }
}

}  // namespace openmoo2::ui
