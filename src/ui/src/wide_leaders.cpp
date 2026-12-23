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
constexpr std::int32_t kBoxesEnd = 628;   // the column after the original's boxes
constexpr std::int32_t kBoxGap = 2;       // between two boxes
constexpr std::int32_t kCardCells = 4;    // the card takes the place of so many columns of ships
constexpr std::int32_t kCardFrom = 7;     // ... when at least so many were added: three of them stay for the posts
constexpr std::int32_t kPostsFrom = 2;    // the posts need the width of so many

void move_area(HelpArea& a, std::int32_t left, std::int32_t right) {
    a.x1 = static_cast<std::int16_t>(a.x1 + left);
    a.x2 = static_cast<std::int16_t>(a.x2 + right);
}

}  // namespace

// Extra width: first wider rows, then more columns of the grid, the card last.
LeadersLayout LeadersLayout::for_width(std::int32_t canvas_width, bool with_card) {
    LeadersLayout l;
    l.width = std::max(canvas_width / 2 * 2, kScreenSize.w);
    const std::int32_t more = std::max(l.extra() - kMinGrowth, 0) / kFleetsCellStepX;
    l.rows_growth = l.extra() - more * kFleetsCellStepX;
    l.card = with_card && more >= kCardFrom ? kCardCells * kFleetsCellStepX : 0;
    l.columns += more - l.card / kFleetsCellStepX;
    return l;
}

// The boxes beside the system display and at the right end.
render::Rect LeadersLayout::posts_box() const noexcept {
    if (panel() < kPostsFrom * kFleetsCellStepX) {
        return {};
    }
    return {kBoxesEnd + rows_growth + kBoxGap, kLeaderBoxAt.y, panel() - kBoxGap, 189};
}

render::Rect LeadersLayout::card_box() const noexcept {
    return card == 0 ? render::Rect{}
                     : render::Rect{kBoxesEnd + right() + kBoxGap, kLeaderBoxAt.y, card - kBoxGap, 426};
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
    // The stars go apart from left to right; their markers and the frame keep their size.
    FleetsMapLayout m = kLeaderFleetMap;
    m.box.x += rows_growth;
    m.box.w += panel();
    m.divisor_x = 506000 / m.box.w;
    return m;
}

// Where the leaders picture is cut, by row and page.
std::vector<PictureBand> LeadersLayout::bands(std::size_t page) const {
    const std::int32_t grid = extra() - rows_growth;
    const std::int32_t map = panel();
    const ColumnInsert rows{.at = 280, .count = rows_growth, .from = 110, .length = 160};
    // The grid gets copies of its fourth column of cells, the system display more of its stars.
    // Beside the posts it keeps its size; their box is painted into the gap.
    const bool posts = page == 1 && posts_box().w > 0;
    const ColumnInsert box = page == 0 ? ColumnInsert{.at = 548, .count = map, .from = 486, .length = 62}
                             : posts   ? ColumnInsert{.at = kBoxesEnd, .count = map, .from = 300, .length = 2}
                                       : ColumnInsert{.at = 465, .count = map, .from = 315, .length = 150};
    const ColumnInsert middle_part{.at = 466, .count = map, .from = 440, .length = 20};
    const ColumnInsert tabs{.at = 157, .count = rows_growth, .from = 155};
    const ColumnInsert top = page == 0 ? ColumnInsert{.at = 548, .count = grid, .from = 486, .length = 62}
                                       : ColumnInsert{.at = 465, .count = grid, .from = 315, .length = 150};
    const ColumnInsert card_part{.at = kBoxesEnd, .count = card, .from = 300, .length = 2};
    return {{0,
             9,
             {{.at = 129, .count = rows_growth, .from = 125, .length = 7},
              {.at = 523, .count = grid, .from = 430, .length = 93}}},
            // The two tabs go apart; between them the bar is plain.
            {9, 12, {tabs, top}},
            {12, 34, {tabs, box, card_part}},
            {34, 201, {rows, box, card_part}},
            {201, 437, {rows, middle_part, card_part}},
            {437, 471, {rows, {.at = kReturnCut, .count = grid, .from = 480, .length = 40}}},
            {471,
             480,
             {{.at = 250, .count = rows_growth, .from = 100, .length = 120},
              {.at = kReturnCut, .count = grid, .from = 420, .length = 76}}}};
}

namespace {

// An empty box in the screen's own look: the frame of the system display above and of the star map below, inside the
// plate behind the leaders' texts.
void paint_box(render::Framebuffer8& out, const render::Framebuffer8& original, const render::Rect& box) {
    constexpr std::int32_t kTop = 5, kBottom = 4, kSide = 4, kCorner = 20;
    constexpr std::int32_t kLeft = 302, kPlain = 322, kPlainLength = 280, kMapBottom = 404, kSideRow = 320;
    const std::int32_t foot = box.y + box.h - kBottom;
    // The column of the original frame for column `i` of the box: both corners, the plain part between them repeated.
    const auto column = [&box](std::int32_t i) {
        return i < kCorner            ? kLeft + i
               : box.w - i <= kCorner ? kBoxesEnd - (box.w - i)
                                      : kPlain + (i - kCorner) % kPlainLength;
    };
    for (std::int32_t y = box.y; y < box.y + box.h; ++y) {
        // The sides: the original's own rows near the corners, a plain one between.
        const std::int32_t side = y < 42 ? y : foot - y <= kCorner ? kMapBottom - (foot - y) : kSideRow;
        for (std::int32_t i = 0; i < box.w; ++i) {
            render::Point from{150, 256 + (y + 5) % 9};  // the plate
            if (y < box.y + kTop) {
                from = {column(i), y};
            } else if (y >= foot) {
                from = {column(i), kMapBottom + y - foot};
            } else if (i < kSide) {
                from = {kLeft + i, side};
            } else if (box.w - i <= kSide) {
                from = {kBoxesEnd - (box.w - i), side};
            }
            out.put({box.x + i, y}, original.at(from));
        }
        for (std::int32_t k = 0; k < kBoxGap; ++k) {
            out.put({box.x - kBoxGap + k, y}, original.at({300 + k, kSideRow}));
        }
    }
}

}  // namespace

// The wide leaders picture, with the hire bar lengthened.
render::Framebuffer8 make_wide_leaders_picture(const render::Sprite& background, const render::Sprite& box,
                                               const render::Sprite* bar, const render::Sprite* frame, std::size_t page,
                                               const LeadersLayout& layout) {
    render::Framebuffer8 original(kScreenSize, 0);
    render::draw_sprite(original, background, {0, 0}, &kWholeScreen);
    render::draw_sprite(original, box, kLeaderBoxAt, &kWholeScreen);
    const std::vector<PictureBand> bands = layout.bands(page);
    render::Framebuffer8 out = make_wide_picture(original, bands, layout.width);
    if (frame != nullptr) {
        render::draw_sprite(original, *frame, kLeaderBoxAt, &kWholeScreen);
        for (const render::Rect& added : {page == 1 ? layout.posts_box() : render::Rect{}, layout.card_box()}) {
            if (added.w > 0) {
                paint_box(out, original, added);
            }
        }
    }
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
    constexpr std::int16_t kEmptyPlace = 333, kSystemDisplay = 315, kReturn = 326;
    std::erase_if(out.areas, [](const HelpArea& a) { return a.record == kEmptyPlace; });
    for (HelpArea& a : out.areas) {
        if (a.x2 <= kHalves) {
            const bool ship_tab = a.x1 == 150;
            move_area(a, ship_tab ? rows_growth : 0, a.x1 < 91 ? 0 : rows_growth);
        } else if (a.record == kReturn) {
            move_area(a, extra(), extra());
        } else if (a.x1 >= 550) {  // the scroll bar and the right arrow
            move_area(a, right(), right());
        } else {
            // The boxes and lines get wider; the left arrow, three buttons and a display beside the posts do not.
            const bool wider = a.x2 - a.x1 > 100 && !(a.record == kSystemDisplay && posts_box().w > 0);
            move_area(a, rows_growth, wider ? right() : rows_growth);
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
