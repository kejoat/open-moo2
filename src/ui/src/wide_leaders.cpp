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
constexpr std::int32_t kRail = 8;         // the pipes at both edges

// Rows of the picture: bare plate at the end of the places of the leaders ...
constexpr std::array<std::int32_t, 4> kPlaceEnds{140, 249, 358, 467};
// ... and the ends of a row of ships (as many as a cell has), of the stars of the system display and inside the map.
constexpr std::int32_t kGridCut = 135, kStarsCut = 170, kMapCut = 380;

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

LeadersLayout LeadersLayout::for_canvas(render::Size canvas, bool with_card, std::size_t shown) {
    LeadersLayout l = for_width(canvas.w, with_card);
    l.height = std::max(canvas.h, kScreenSize.h);
    l.page = shown;
    return l;
}

// A place reaches down to the next one, also where it got new rows.
render::Rect LeadersLayout::leader_field(std::size_t s) const noexcept {
    const std::int32_t top = kLeaderPanelTop + kLeaderPanelPitch * static_cast<std::int32_t>(s) + leader_down(s);
    return {92, top, 205 + rows_growth, kLeaderPanelPitch + leader_down(s + 1) - leader_down(s)};
}

render::Rect LeadersLayout::portrait_field(std::size_t s) const noexcept {
    return {8, leader_field(s).y, 84, 97};
}

// Whole rows of ships, or half of the new rows for the stars; the map gets the others.
std::int32_t LeadersLayout::upper() const noexcept {
    return page == 0 ? down() / kFleetsCellStepY * kFleetsCellStepY : down() / 2;
}

std::int32_t LeadersLayout::grid_rows() const noexcept {
    return kLeaderGridRows + (page == 0 ? upper() / kFleetsCellStepY : 0);
}

// Between the leaders the bare plate goes on; five of its rows fit to each other.
std::vector<RowInsert> LeadersLayout::left_inserts() const {
    std::vector<RowInsert> out;
    for (std::size_t s = 0; s < kPlaceEnds.size(); ++s) {
        out.push_back({.before = kPlaceEnds[s],
                       .first = kPlaceEnds[s] - 5,
                       .last = kPlaceEnds[s],
                       .count = leader_down(s + 1) - leader_down(s)});
    }
    return out;
}

// The stars of the display have no pattern: so many rows are taken that none is seen more than twice.
std::vector<RowInsert> LeadersLayout::right_inserts() const {
    const RowInsert grid{.before = kGridCut, .first = kGridCut - kFleetsCellStepY, .last = kGridCut, .count = upper()};
    const RowInsert stars{.before = kStarsCut, .first = 45, .last = kStarsCut, .count = upper()};
    return {page == 0 ? grid : stars, {.before = kMapCut, .first = 360, .last = kMapCut, .count = down() - upper()}};
}

// The boxes beside the system display and at the right end.
render::Rect LeadersLayout::posts_box() const noexcept {
    if (panel() < kPostsFrom * kFleetsCellStepX) {
        return {};
    }
    return {kBoxesEnd + rows_growth + kBoxGap, kLeaderBoxAt.y, panel() - kBoxGap, 189 + upper()};
}

render::Rect LeadersLayout::card_box() const noexcept {
    return card == 0 ? render::Rect{}
                     : render::Rect{kBoxesEnd + right() + kBoxGap, kLeaderBoxAt.y, card - kBoxGap, 426 + down()};
}

// Cells per page, rows for a number of ships, where a cell and the map are.
std::int32_t LeadersLayout::ships() const noexcept {
    return columns * grid_rows();
}

std::int32_t LeadersLayout::rows_of(std::size_t ships) const noexcept {
    return (static_cast<std::int32_t>(ships) + columns - 1) / columns;
}

render::Point LeadersLayout::cell_at(std::int32_t cell) const noexcept {
    return {kLeaderGridAt.x + rows_growth + (cell % columns) * kFleetsCellStepX,
            kLeaderGridAt.y + (cell / columns) * kFleetsCellStepY};
}

FleetsMapLayout LeadersLayout::map() const noexcept {
    // The stars go apart as the box grows; their markers and the frame keep their size.
    FleetsMapLayout m = kLeaderFleetMap;
    m.box.x += rows_growth;
    m.box.w += panel();
    m.divisor_x = 506000 / m.box.w;
    m.box.y += upper();
    m.box.h += down() - upper();
    m.divisor_y = 400000 / m.box.h;
    return m;
}

// Where the leaders picture is cut, by row and page.
std::vector<PictureBand> LeadersLayout::bands(std::size_t shown) const {
    const std::int32_t grid = extra() - rows_growth;
    const std::int32_t map = panel();
    const ColumnInsert rows{.at = 280, .count = rows_growth, .from = 110, .length = 160};
    // The grid gets copies of its fourth column of cells, the system display more of its stars.
    // Beside the posts it keeps its size; their box is painted into the gap.
    const bool posts = shown == 1 && posts_box().w > 0;
    const ColumnInsert box = shown == 0 ? ColumnInsert{.at = 548, .count = map, .from = 486, .length = 62}
                             : posts    ? ColumnInsert{.at = kBoxesEnd, .count = map, .from = 300, .length = 2}
                                        : ColumnInsert{.at = 465, .count = map, .from = 315, .length = 150};
    const ColumnInsert middle_part{.at = 466, .count = map, .from = 440, .length = 20};
    const ColumnInsert tabs{.at = 157, .count = rows_growth, .from = 155};
    const ColumnInsert top = shown == 0 ? ColumnInsert{.at = 548, .count = grid, .from = 486, .length = 62}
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

// The wide and tall leaders picture, with the hire bar lengthened.
render::Framebuffer8 make_wide_leaders_picture(const render::Sprite& background, const render::Sprite& box,
                                               const render::Sprite* bar, const render::Sprite* frame, std::size_t page,
                                               const LeadersLayout& layout) {
    render::Framebuffer8 original(kScreenSize, 0);
    render::draw_sprite(original, background, {0, 0}, &kWholeScreen);
    render::draw_sprite(original, box, kLeaderBoxAt, &kWholeScreen);
    const std::vector<PictureBand> bands = layout.bands(page);
    const std::int32_t split = kHalves + layout.rows_growth;
    const RowInsert rail{.before = 300, .first = 260, .last = 300, .count = layout.down()};
    // The pipe between the halves has a joint beside the end of each place: its new rows come in above it.
    constexpr std::int32_t kPipe = 3, kAboveJoint = 9;
    std::vector<RowInsert> pipe = layout.left_inserts();
    for (RowInsert& i : pipe) {
        i.before -= kAboveJoint;
        i.first = 320;
        i.last = 336;
    }
    const std::array<PictureZone, 5> zones{{{0, kRail, {rail}},
                                            {kRail, split - kPipe, layout.left_inserts()},
                                            {split - kPipe, split, pipe},
                                            {split, layout.width - kRail, layout.right_inserts()},
                                            {layout.width - kRail, layout.width, {rail}}}};
    render::Framebuffer8 out =
        make_tall_picture(make_wide_picture(original, bands, layout.width), zones, layout.height);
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
            out.put({kReturnCut + layout.rows_growth + x, kLeaderHireBarAt.y + layout.down() + y}, line.at({from, y}));
        }
    }
    return out;
}

// The help areas of the larger screen, with the empty cells added.
ScreenHelp LeadersLayout::help(bool ship_page, std::span<const int> skill_lines, std::size_t ships) const {
    ScreenHelp out = help::leaders(ship_page, skill_lines, ships);
    if (original_size()) {
        return out;
    }
    constexpr std::int16_t kEmptyPlace = 333, kSystemDisplay = 315, kReturn = 326;
    std::erase_if(out.areas, [](const HelpArea& a) { return a.record == kEmptyPlace; });
    const std::vector<RowInsert> left_rows = left_inserts();
    const std::vector<RowInsert> right_rows = right_inserts();
    for (HelpArea& a : out.areas) {
        if (a.x2 <= kHalves) {
            const std::int32_t gap =
                row_shift(left_rows, a.y2 + 3) - row_shift(left_rows, a.y2);  // of a leader's place
            tall_area(a, left_rows);
            a.y2 = static_cast<std::int16_t>(a.y2 + gap);
        } else {
            tall_area(a, right_rows);
        }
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
