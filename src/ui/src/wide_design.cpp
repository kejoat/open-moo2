// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/wide_design.hpp"

#include <algorithm>
#include <array>
#include <span>
#include <vector>

#include "openmoo2/ui/surface.hpp"
#include "openmoo2/ui/wide_lists.hpp"

namespace openmoo2::ui {
namespace {

constexpr std::int32_t kTotalWidth = 96;   // of an added column
constexpr std::int32_t kTotalsFrom = 200;  // extra columns from which there are two of them
constexpr std::int32_t kModsLeft = 466;    // the original's modifications begin here
constexpr std::int32_t kMostPlate = 60;    // a plate of the bottom row does not grow further
constexpr std::int32_t kMostGap = 24;      // nor the gaps between its parts

// The background picture.
constexpr std::int32_t kLettersTop = 27, kLettersBottom = 37;      // of the title
constexpr std::int32_t kTitleLeftCut = 284, kTitleRightCut = 570;  // beside the lettering
constexpr std::int32_t kBarTop = 440, kBarBottom = 467;            // the two plates and the buttons
constexpr std::int32_t kCostCut = 100, kFreeCut = 290;             // inside the two plates
// The bare metal left of the plate with the free space and of the three buttons.
constexpr std::array<std::int32_t, 4> kMetalCuts{150, 365, 452, 538};

// Moves a help area sideways and widens it.
void move_area(HelpArea& a, std::int32_t left, std::int32_t right) {
    a.x1 = static_cast<std::int16_t>(a.x1 + left);
    a.x2 = static_cast<std::int16_t>(a.x2 + right);
}

// Fills a part of the wide picture with bare metal of the original, row after row from the given places, each time
// from another column so that the repetition is not seen.
void fill_metal(render::Framebuffer8& picture, const render::Framebuffer8& original, const render::Rect& to,
                std::span<const render::Rect> metal) {
    std::int32_t y = to.y;
    for (std::size_t n = 0; y < to.y + to.h; ++n) {
        const render::Rect& from = metal[n % metal.size()];
        const std::int32_t shift = static_cast<std::int32_t>(n) * 41 + to.x;
        for (std::int32_t row = 0; row < from.h && y < to.y + to.h; ++row, ++y) {
            for (std::int32_t k = 0; k < to.w; ++k) {
                picture.put({to.x + k, y}, original.at({from.x + (shift + k) % from.w, from.y + row}));
            }
        }
    }
}

// Columns added at one place of the design screen.
struct Gap {
    std::int32_t at = 0;  // the original's column
    std::int32_t count = 0;
};

// The design screen's picture stretched to the wide canvas.
render::Framebuffer8 make_wide(const render::Framebuffer8& original, const DesignPlaces& p) {
    const std::int32_t e = p.extra();
    const std::array<Gap, 2> title{{{kTitleLeftCut, e / 2}, {kTitleRightCut, e - e / 2}}};
    const std::array<Gap, 4> bar{{{kMetalCuts[0], p.free_x() - p.plate()},
                                  {kMetalCuts[1], p.clear_x() - p.free_x() - p.plate()},
                                  {kMetalCuts[2], p.cancel_x() - p.clear_x()},
                                  {kMetalCuts[3], p.build_x() - p.cancel_x()}}};
    const ColumnInsert rail{.at = 211, .count = e, .from = 211, .length = 105};
    // The plates and the buttons, the metal above and below them: cut at the same places.
    const auto bottom_row = [&](std::int32_t from, std::int32_t length, bool metal) {
        return std::vector<ColumnInsert>{{kCostCut, p.plate(), metal ? from : 90, metal ? length : 10},
                                         {bar[0].at, bar[0].count, from, length},
                                         {kFreeCut, p.plate(), metal ? from : 275, metal ? length : 15},
                                         {bar[1].at, bar[1].count, from, length},
                                         {bar[2].at, bar[2].count, from, length},
                                         {bar[3].at, bar[3].count, from, length}};
    };
    const std::vector<PictureBand> bands{
        {0, 10, {rail}},
        {10, kLettersTop, {{300, title[0].count, 300, 250}, {560, title[1].count, 310, 250}}},
        {kLettersTop, kLettersBottom, {{title[0].at, title[0].count, 300, 1}, {title[1].at, title[1].count, 300, 1}}},
        {kLettersBottom, 44, {{300, title[0].count, 300, 250}, {560, title[1].count, 310, 250}}},
        {44, 156, {{410, p.shield_x(), 262, 148}, {600, e - p.shield_x(), 443, 157}}},
        {156, 284, {{320, e, 186, 130}}},
        {284, 304, {{320, e, 237, 320}}},
        {304, 434, {{320, e, 186, 130}}},
        {434, kBarTop, bottom_row(30, 300, true)},
        {kBarTop, kBarBottom, bottom_row(150, 1, false)},
        {kBarBottom, 471, bottom_row(30, 300, true)},
        {471, 480, {{290, e, 50, 240}}}};
    render::Framebuffer8 out = make_wide_picture(original, bands, p.width);
    // Where a band has no plain columns the gap is bare metal.
    constexpr std::array<render::Rect, 2> kTitleMetal{{{300, 18, 255, 7}, {300, 38, 255, 4}}};
    constexpr std::array<render::Rect, 2> kBarMetal{{{24, 436, 320, 3}, {24, 469, 320, 2}}};
    std::int32_t moved = 0;
    for (const Gap& gap : title) {
        fill_metal(out, original, {gap.at + moved, kLettersTop, gap.count, kLettersBottom - kLettersTop}, kTitleMetal);
        moved += gap.count;
    }
    const std::array<std::int32_t, 4> before{p.plate(), p.free_x() + p.plate(), p.clear_x(), p.cancel_x()};
    for (std::size_t k = 0; k < bar.size(); ++k) {
        fill_metal(out, original, {bar[k].at + before[k], kBarTop, bar[k].count, kBarBottom - kBarTop}, kBarMetal);
    }
    return out;
}

}  // namespace

// How the extra width is shared between names, figures, modifications and totals.
DesignPlaces DesignPlaces::for_width(std::int32_t canvas_width) noexcept {
    DesignPlaces p;
    p.width = std::max(canvas_width / 2 * 2, kScreenSize.w);
    p.totals = p.extra() >= kTotalsFrom;
    const std::int32_t room = p.extra() - (p.totals ? 2 * kTotalWidth : 0);
    p.names = room * 3 / 10;
    p.figures = room * 4 / 10 / (p.totals ? 6 : 4);
    p.mods = room - p.names - p.figures * (p.totals ? 6 : 4);
    return p;
}

DesignPlaces DesignPlaces::for_canvas(render::Size canvas) noexcept {
    DesignPlaces p = for_width(canvas.w);
    p.height = std::max(canvas.h, kScreenSize.h);
    return p;
}

// Plain rows of the two lists: the stripes behind them repeat every other row.
std::vector<RowInsert> DesignPlaces::inserts() const {
    return {{.before = 272, .first = 262, .last = 272, .count = specials_y()},
            {.before = 415, .first = 403, .last = 415, .count = down() - specials_y()}};
}

// Where the columns, plates and buttons move to.
std::int32_t DesignPlaces::total_x(std::int32_t column) const noexcept {
    const std::int32_t cell = kTotalWidth + figures;
    return kModsLeft + names + 4 * figures + cell * column + cell / 2;
}

std::int32_t DesignPlaces::descriptions_x() const noexcept {
    return std::min(extra() / 4, 80);
}

std::int32_t DesignPlaces::plate() const noexcept {
    return std::min(extra() / 6, kMostPlate);
}

std::int32_t DesignPlaces::free_x() const noexcept {
    return plate() + std::min(extra() / 16, kMostGap);
}

std::int32_t DesignPlaces::clear_x() const noexcept {
    return extra() - 2 * std::min(extra() / 16, kMostGap);
}

std::int32_t DesignPlaces::cancel_x() const noexcept {
    return extra() - std::min(extra() / 16, kMostGap);
}

// As far from CLEAR as that is from CANCEL, or in the middle of the gap where it is narrow.
std::optional<render::Point> DesignPlaces::fill_at() const noexcept {
    constexpr std::int32_t kFrom = 800;
    constexpr std::int32_t kPlateEnd = 361;  // of the plate with the free space
    const std::int32_t clear = kDesignFillPart.x + clear_x();
    const std::int32_t free = kPlateEnd + free_x() + plate();
    if (width < kFrom || clear - free < kDesignFillPart.w) {
        return std::nullopt;
    }
    const std::int32_t gap = cancel_x() - clear_x() + kMetalCuts[2] - kMetalCuts[1] - kDesignFillPart.w;
    const std::int32_t x = clear - gap - kDesignFillPart.w;
    return render::Point{x - free < gap ? (free + clear - kDesignFillPart.w) / 2 : x, kDesignFillPart.y + down()};
}

// The help areas moved with the screen's parts.
ScreenHelp DesignPlaces::help(std::size_t weapons, std::size_t specials) const {
    ScreenHelp out = help::ship_design(weapons, specials);
    if (original_size()) {
        return out;
    }
    const std::vector<RowInsert> rows = inserts();
    // In the order of the original's table: name, drive, shield, size list, picture, hull space, weapons, special
    // systems, CLEAR, CANCEL, BUILD, cost, free space.
    const std::array<std::array<std::int32_t, 2>, 13> by{{{0, 0},
                                                          {0, shield_x()},
                                                          {shield_x(), right_x()},
                                                          {0, 0},
                                                          {0, 0},
                                                          {0, 0},
                                                          {0, right_x()},
                                                          {0, right_x()},
                                                          {clear_x(), clear_x()},
                                                          {cancel_x(), cancel_x()},
                                                          {build_x(), build_x()},
                                                          {0, plate()},
                                                          {free_x(), free_x() + plate()}}};
    for (std::size_t k = 0; k < std::min(by.size(), out.areas.size()); ++k) {
        move_area(out.areas[k], by[k][0], by[k][1]);
        tall_area(out.areas[k], rows);
    }
    return out;
}

// The help areas of a box in the middle.
ScreenHelp DesignPlaces::box_help(ScreenHelp box) const {
    const std::int32_t left = extra() / 2;
    const std::int32_t top = down() / 2;
    for (HelpArea& a : box.areas) {  // what is beside the box reaches to the edges of the window
        move_area(a, a.x1 == 0 ? 0 : left, a.x2 == kScreenSize.w - 1 ? extra() : left);
        a.y1 = static_cast<std::int16_t>(a.y1 + (a.y1 == 0 ? 0 : top));
        a.y2 = static_cast<std::int16_t>(a.y2 + (a.y2 == kScreenSize.h - 1 ? down() : top));
    }
    for (render::Rect& r : box.own) {
        r.x += left;
        r.y += top;
    }
    return box;
}

// The larger background with its holes kept.
render::Sprite make_wide_design_background(const render::Sprite& background, const DesignPlaces& places) {
    const auto over = [&](std::uint8_t ground) {
        render::Framebuffer8 original(kScreenSize, ground);
        render::draw_sprite(original, background, {0, 0}, &kWholeScreen);
        // The frame at the left has a mark beside the end of the weapons: it is cut above it.
        constexpr std::int32_t kFrame = 18;
        std::vector<RowInsert> frame = places.inserts();
        frame.front() = {.before = 222, .first = 178, .last = 222, .count = places.specials_y()};
        const std::array<PictureZone, 2> zones{{{0, kFrame, frame}, {kFrame, places.width, places.inserts()}}};
        return make_tall_picture(make_wide(original, places), zones, places.height);
    };
    return make_holed_sprite(over(0), over(1));
}

}  // namespace openmoo2::ui
