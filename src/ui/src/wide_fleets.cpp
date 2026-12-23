// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/wide_fleets.hpp"

#include <algorithm>
#include <array>

#include "openmoo2/ui/fleets_screen.hpp"
#include "openmoo2/ui/surface.hpp"

namespace openmoo2::ui {
namespace {

// Where the picture is cut. Between the two cuts of a button row lies the part that stays in the middle.
constexpr std::int32_t kGridCut = 341;           // left of the grid's frame
constexpr std::int32_t kCellCut = 530;           // the line before the fourth column of cells
constexpr std::int32_t kGridEnd = 596;           // right of the grid's frame
constexpr std::int32_t kOrderCuts[2]{431, 540};  // beside RELOCATE
constexpr std::int32_t kLowCuts[2]{416, 556};    // beside the switches
// Rows.
constexpr std::int32_t kGridTop = 52, kGridBottom = 358;
constexpr std::int32_t kOrdersTop = 376, kOrdersBottom = 413;
constexpr std::int32_t kLowTop = 428, kLowBottom = 461;
// The metal plate below the grid where no button lies on it.
constexpr std::array<render::Rect, 2> kPlate{{{345, 361, 275, 15}, {345, 413, 275, 14}}};

// Moves a help area sideways.
void move_area(HelpArea& a, std::int32_t by) {
    a.x1 = static_cast<std::int16_t>(a.x1 + by);
    a.x2 = static_cast<std::int16_t>(a.x2 + by);
}

}  // namespace

// Fills a gap with strips of the plate, shifted so the repeat does not show.
void fill_with_plate(render::Framebuffer8& out, const render::Framebuffer8& original, render::Rect to,
                     std::span<const render::Rect> strips, std::int32_t first) {
    constexpr std::int32_t kShift = 97;  // columns between the starts of two strips
    std::int32_t strip = first;
    for (std::int32_t y = 0; y < to.h; ++strip) {
        const render::Rect& from = strips[static_cast<std::size_t>(strip) % strips.size()];
        for (std::int32_t k = 0; k < from.h && y < to.h; ++k, ++y) {
            for (std::int32_t x = 0; x < to.w; ++x) {
                out.put({to.x + x, to.y + y}, original.at({from.x + (strip * kShift + x) % from.w, from.y + k}));
            }
        }
    }
}

// Extra width becomes more grid columns; the rest centres the grid.
FleetsLayout FleetsLayout::for_width(std::int32_t canvas_width) {
    FleetsLayout l;
    l.width = std::max(canvas_width / 2 * 2, kScreenSize.w);
    const std::int32_t more = l.extra() / kFleetsCellStepX;
    l.columns += more;
    l.grid_x = (l.extra() - more * kFleetsCellStepX) / 2;
    return l;
}

FleetsLayout FleetsLayout::for_canvas(render::Size canvas) {
    FleetsLayout l = for_width(canvas.w);
    l.height = std::max(canvas.h, kScreenSize.h);
    return l;
}

std::int32_t FleetsLayout::grid_rows() const noexcept {
    return kFleetsGridRows + down() / kFleetsCellStepY;
}

std::int32_t FleetsLayout::grid_down() const noexcept {
    return down() / kFleetsCellStepY * kFleetsCellStepY;
}

std::int32_t FleetsLayout::track() const noexcept {
    return kFleetsTrack + grid_down();
}

std::vector<RowInsert> FleetsLayout::panel_inserts() const {
    return {{.before = 440, .first = 380, .last = 440, .count = down()}};
}

// Whole rows of cells; the plate below them takes the rest.
std::vector<RowInsert> FleetsLayout::grid_inserts() const {
    return {{.before = 292, .first = 232, .last = 292, .count = grid_down()},
            {.before = 372, .first = 361, .last = 372, .count = down() - grid_down()}};
}

// Cells per page, rows for a number of ships, and where a cell is.
std::int32_t FleetsLayout::ships() const noexcept {
    return columns * grid_rows();
}

std::int32_t FleetsLayout::rows_of(std::size_t ships) const noexcept {
    return (static_cast<std::int32_t>(ships) + columns - 1) / columns;
}

render::Point FleetsLayout::cell_at(std::int32_t cell) const noexcept {
    return {kFleetsCellLeft + grid_x + (cell % columns) * kFleetsCellStepX,
            kFleetsCellTop + (cell / columns) * kFleetsCellStepY};
}

std::int32_t FleetsLayout::grid_middle() const noexcept {
    return kFleetsCellLeft + grid_x + columns * kFleetsCellStepX / 2;
}

// Where the fleets picture is cut, by row.
std::vector<PictureBand> FleetsLayout::bands() const {
    const std::int32_t all = extra();
    const std::int32_t half = middle();
    const std::int32_t cells = (columns - kFleetsGridColumns) * kFleetsCellStepX;
    const auto beside = [&](const std::int32_t (&cuts)[2]) {
        return std::vector<ColumnInsert>{{.at = cuts[0], .count = half, .from = cuts[0], .length = 189},
                                         {.at = cuts[1], .count = all - half, .from = 345, .length = 195}};
    };
    // The gaps of these rows get their plate afterwards: the rows beside the buttons are too short to be continued.
    const auto buttons = [&](const std::int32_t (&cuts)[2]) {
        return std::vector<ColumnInsert>{{.at = cuts[0], .count = half, .from = cuts[0]},
                                         {.at = cuts[1], .count = all - half, .from = cuts[1]}};
    };
    return {{0,
             9,
             {{.at = 129, .count = half, .from = 125, .length = 7},
              {.at = 523, .count = all - half, .from = 511, .length = 24}}},
            // The title's plate, left and right of the lettering.
            {9,
             46,
             {{.at = 164, .count = half, .from = 162, .length = 4},
              {.at = 456, .count = all - half, .from = 453, .length = 6}}},
            {46, kGridTop, {{.at = 440, .count = all, .from = 430, .length = 11}}},
            {kGridTop,
             kGridBottom,
             {{.at = kGridCut, .count = grid_x, .from = kGridCut},
              {.at = kCellCut, .count = cells, .from = kCellCut - kFleetsCellStepX, .length = kFleetsCellStepX},
              {.at = kGridEnd, .count = all - cells - grid_x, .from = kGridEnd}}},
            {kGridBottom, kOrdersTop, beside(kOrderCuts)},
            {kOrdersTop, kOrdersBottom, buttons(kOrderCuts)},
            {kOrdersBottom, kLowTop, beside(kOrderCuts)},
            {kLowTop, kLowBottom, buttons(kLowCuts)},
            {kLowBottom, 470, beside(kOrderCuts)},
            {470, 480, {{.at = 580, .count = all, .from = 405, .length = 175}}}};
}

// The wide fleets picture.
render::Framebuffer8 make_wide_fleets_picture(const render::Sprite& picture, const FleetsLayout& layout) {
    const std::vector<PictureBand> bands = layout.bands();
    render::Framebuffer8 out = make_wide_picture(picture, bands, layout.width);
    render::Framebuffer8 original(kScreenSize, 0);
    render::draw_sprite(original, picture, {0, 0}, &kWholeScreen);
    const std::int32_t all = layout.extra();
    const std::int32_t half = layout.middle();
    const std::int32_t cells = (layout.columns - kFleetsGridColumns) * kFleetsCellStepX;
    constexpr std::int32_t kGridHeight = kGridBottom - kGridTop;
    constexpr std::int32_t kOrdersHeight = kOrdersBottom - kOrdersTop;
    constexpr std::int32_t kLowHeight = kLowBottom - kLowTop;
    const std::array<render::Rect, 6> gaps{
        {{kGridCut, kGridTop, layout.grid_x, kGridHeight},
         {kOrderCuts[0], kOrdersTop, half, kOrdersHeight},
         {kLowCuts[0], kLowTop, half, kLowHeight},
         {kGridEnd + layout.grid_x + cells, kGridTop, all - cells - layout.grid_x, kGridHeight},
         {kOrderCuts[1] + half, kOrdersTop, all - half, kOrdersHeight},
         {kLowCuts[1] + half, kLowTop, all - half, kLowHeight}}};
    for (std::size_t k = 0; k < gaps.size(); ++k) {
        fill_with_plate(out, original, gaps[k], kPlate, static_cast<std::int32_t>(k));
    }
    if (layout.down() == 0) {
        return out;
    }
    const std::vector<RowInsert> grid = layout.grid_inserts();
    const std::array<PictureZone, 2> zones{{{.left = 0, .right = kGridCut, .inserts = layout.panel_inserts()},
                                            {.left = kGridCut, .right = layout.width, .inserts = grid}}};
    out = make_tall_picture(out, zones, layout.height);
    // The plate has no pattern to repeat: strips of it fill the new rows and the gaps beside the longer grid.
    for (const std::size_t k : {std::size_t{0}, std::size_t{3}}) {
        render::Rect gap = gaps[k];
        gap.h += layout.grid_down();
        fill_with_plate(out, original, gap, kPlate, static_cast<std::int32_t>(k));
    }
    constexpr std::int32_t kPlateLeft = 345, kPlateWidth = 275;
    fill_with_plate(out, original,
                    {kPlateLeft, grid.back().before + layout.grid_down(), kPlateWidth + all, grid.back().count}, kPlate,
                    1);
    return out;
}

// The help areas of the wide screen, with the empty cells added.
ScreenHelp FleetsLayout::help(std::size_t shown) const {
    ScreenHelp out = help::fleets(shown);
    if (original_size()) {
        return out;
    }
    constexpr std::int16_t kEmptyPlace = 360;
    std::erase_if(out.areas, [](const HelpArea& a) { return a.record == kEmptyPlace; });
    for (HelpArea& a : out.areas) {
        tall_area(a, a.x1 < kGridCut ? panel_inserts() : grid_inserts());
        if (a.x1 == kFleetsRelocateAt.x || a.x1 == kFleetsSupportAt.x || a.x1 == kFleetsCombatAt.x) {
            move_area(a, middle());
        } else if (a.x1 == 456) {  // RETURN: the original's area reaches under the switches, whose own come first
            a.x1 = static_cast<std::int16_t>(kFleetsReturnAt.x + extra());
            a.x2 = static_cast<std::int16_t>(a.x2 + extra());
        } else if (a.x1 >= kFleetsScrapAt.x) {
            move_area(a, extra());
        }
    }
    for (auto cell = static_cast<std::int32_t>(shown); cell < ships(); ++cell) {
        const render::Point at = cell_at(cell);
        out.areas.push_back({.record = kEmptyPlace,
                             .x1 = static_cast<std::int16_t>(at.x - 3),
                             .y1 = static_cast<std::int16_t>(at.y - 1),
                             .x2 = static_cast<std::int16_t>(at.x + kFleetsCellStepX - 4),
                             .y2 = static_cast<std::int16_t>(at.y + kFleetsCellStepY - 2)});
    }
    return out;
}

}  // namespace openmoo2::ui
