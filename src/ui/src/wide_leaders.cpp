// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/wide_leaders.hpp"

#include <algorithm>

#include "openmoo2/ui/leaders_screen.hpp"
#include "openmoo2/ui/surface.hpp"

namespace openmoo2::ui {
namespace {

constexpr std::int32_t kHalves = 300;     // the column between the leaders and the right half
constexpr std::int32_t kMinGrowth = 60;   // of the leaders' rows, before the grid gets another column
constexpr std::int32_t kReturnCut = 537;  // the line between DISMISS and RETURN

void move_area(HelpArea& a, std::int32_t left, std::int32_t right) {
    a.x1 = static_cast<std::int16_t>(a.x1 + left);
    a.x2 = static_cast<std::int16_t>(a.x2 + right);
}

}  // namespace

// Extra width: first wider rows, then more columns of the grid.
LeadersLayout LeadersLayout::for_width(std::int32_t canvas_width) {
    LeadersLayout l;
    l.width = std::max(canvas_width / 2 * 2, kScreenSize.w);
    const std::int32_t more = std::max(l.extra() - kMinGrowth, 0) / kFleetsCellStepX;
    l.columns += more;
    l.rows_growth = l.extra() - more * kFleetsCellStepX;
    return l;
}

// Cells per page, rows for a number of ships, where a cell and the map are.
std::int32_t LeadersLayout::ships() const noexcept {
    return columns * kLeaderGridRows;
}

std::int32_t LeadersLayout::rows_of(std::size_t ships) const noexcept {
    return (static_cast<std::int32_t>(ships) + columns - 1) / columns;
}

render::Point LeadersLayout::cell_at(std::int32_t cell) const noexcept {
    return {kLeaderGridAt.x + rows_growth + (cell % columns) * kFleetsCellStepX,
            kLeaderGridAt.y + (cell / columns) * kFleetsCellStepY};
}

FleetsMapLayout LeadersLayout::map() const noexcept {
    FleetsMapLayout m = kLeaderFleetMap;
    m.box.x += middle();
    return m;
}

// Where the leaders picture is cut, by row and page.
std::vector<PictureBand> LeadersLayout::bands(std::size_t page) const {
    const std::int32_t grid = extra() - rows_growth;
    const ColumnInsert rows{.at = 280, .count = rows_growth, .from = 110, .length = 160};
    // The grid gets copies of its fourth column of cells, the system display more of its stars.
    const ColumnInsert box = page == 0 ? ColumnInsert{.at = 548, .count = grid, .from = 486, .length = 62}
                                       : ColumnInsert{.at = 465, .count = grid, .from = 315, .length = 150};
    const ColumnInsert middle_part{.at = 466, .count = grid, .from = 440, .length = 20};
    return {{0,
             9,
             {{.at = 129, .count = rows_growth, .from = 125, .length = 7},
              {.at = 523, .count = grid, .from = 430, .length = 93}}},
            // The two tabs go apart; between them the bar is plain.
            {9, 34, {{.at = 157, .count = rows_growth, .from = 155}, box}},
            {34, 201, {rows, box}},
            {201, 437, {rows, middle_part}},
            {437, 471, {rows, {.at = kReturnCut, .count = grid, .from = 480, .length = 40}}},
            {471,
             480,
             {{.at = 250, .count = rows_growth, .from = 100, .length = 120},
              {.at = kReturnCut, .count = grid, .from = 420, .length = 76}}}};
}

// The wide leaders picture, with the hire bar lengthened.
render::Framebuffer8 make_wide_leaders_picture(const render::Sprite& background, const render::Sprite& box,
                                               const render::Sprite* bar, std::size_t page,
                                               const LeadersLayout& layout) {
    render::Framebuffer8 original(kScreenSize, 0);
    render::draw_sprite(original, background, {0, 0}, &kWholeScreen);
    render::draw_sprite(original, box, kLeaderBoxAt, &kWholeScreen);
    const std::vector<PictureBand> bands = layout.bands(page);
    render::Framebuffer8 out = make_wide_picture(original, bands, layout.width);
    const std::int32_t gap = layout.extra() - layout.rows_growth;
    if (bar == nullptr || gap == 0) {
        return out;
    }
    // The empty line of the bar: both ends of its frame, the plain part between them repeated.
    constexpr std::int32_t kEnd = 8, kLine = 160;
    render::Framebuffer8 line(bar->size, 0);
    const render::ClipRect all{0, 0, bar->size.w - 1, bar->size.h - 1};
    render::draw_sprite(line, *bar, {0, 0}, &all);
    for (std::int32_t x = 0; x < gap; ++x) {
        const std::int32_t to_end = gap - x;
        const std::int32_t from = x < kEnd         ? x
                                  : to_end <= kEnd ? kLine - to_end
                                                   : kEnd + (x - kEnd) % (kLine - 2 * kEnd);
        for (std::int32_t y = 0; y < line.height() && from < line.width(); ++y) {
            out.put({kReturnCut + layout.rows_growth + x, kLeaderHireBarAt.y + y}, line.at({from, y}));
        }
    }
    return out;
}

// The help areas of the wide screen, with the empty cells added.
ScreenHelp LeadersLayout::help(bool ship_page, std::span<const int> skill_lines, std::size_t ships) const {
    ScreenHelp out = help::leaders(ship_page, skill_lines, ships);
    if (extra() == 0) {
        return out;
    }
    constexpr std::int16_t kEmptyPlace = 333;
    std::erase_if(out.areas, [](const HelpArea& a) { return a.record == kEmptyPlace; });
    for (HelpArea& a : out.areas) {
        if (a.x2 <= kHalves) {
            const bool ship_tab = a.x1 == 150;
            move_area(a, ship_tab ? rows_growth : 0, a.x1 < 91 ? 0 : rows_growth);
        } else if (a.x1 >= 550) {  // the scroll bar, the right arrow, RETURN
            move_area(a, extra(), extra());
        } else {
            // The boxes and lines get wider; the left arrow and three buttons do not.
            const bool wider = a.x2 - a.x1 > 100;
            move_area(a, rows_growth, wider ? extra() : rows_growth);
        }
    }
    for (auto cell = static_cast<std::int32_t>(ships); ship_page && cell < this->ships(); ++cell) {
        const render::Point at = cell_at(cell);
        out.areas.push_back({.record = kEmptyPlace,
                             .x1 = static_cast<std::int16_t>(at.x - 1),
                             .y1 = static_cast<std::int16_t>(at.y - 2),
                             .x2 = static_cast<std::int16_t>(at.x + kFleetsCellStepX - 2),
                             .y2 = static_cast<std::int16_t>(at.y + kFleetsCellStepY - 3)});
    }
    return out;
}

}  // namespace openmoo2::ui
