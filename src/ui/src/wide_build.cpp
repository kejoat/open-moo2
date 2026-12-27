// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/wide_build.hpp"

#include <algorithm>
#include <array>

#include "openmoo2/ui/build_screen.hpp"

namespace openmoo2::ui {
namespace {

// Where the build screen's extra width goes and where the plate is cut.
constexpr std::int32_t kTwoColumns = 190;  // extra columns from which a long building list gets a second column
constexpr std::int32_t kFirstWide = 214;   // 854 columns, the common 16:9 canvas: the shares are chosen for it
constexpr std::int32_t kColumnGap = 10;    // between the two columns of names
constexpr std::int32_t kListBase = 4;      // the font of a list that is neither long nor wide
constexpr std::int32_t kPlateLeft = 483;   // the plate with the buttons is cut here and at kPlateRight
constexpr std::int32_t kPlateRight = 628;
constexpr std::int32_t kPlateTop = 330;
constexpr std::int32_t kPlateBottom = 470;
constexpr std::int32_t kPanelSplit = 293;  // right of the item picture
constexpr std::int32_t kPlainTop = 240;    // rows between which every rail has one shade, beside the open fields
constexpr std::int32_t kPlainBottom = 260;
constexpr std::int32_t kShipsSplit = 470;  // between the middle panel and the ship list

// Rows of the plate that reach from the border to a button: they are continued with their own columns.
// A span of rows.
struct Rows {
    std::int32_t top = 0;
    std::int32_t bottom = 0;
};
constexpr std::array<Rows, 2> kClamps{{{376, 400}, {444, kPlateBottom}}};
// Plain parts of the plate.
constexpr std::array<render::Rect, 2> kPlain{{{500, 333, 110, 7}, {492, 365, 128, 9}}};

// Row distance and font of a list by the number of its entries.
std::int32_t list_pitch(std::size_t count, std::int32_t bottom) {
    // The original's list fit: the space between the first row and the bottom edge over the number of rows, at most
    // the normal pitch.
    const std::int32_t space = bottom - 13 - kBuildListPitch / 3;
    const std::int32_t rows = std::max<std::int32_t>(static_cast<std::int32_t>(count), 1);
    const std::int32_t fit = space / rows;
    return fit > 1 ? std::min(fit, kBuildListPitch) : 1;
}

std::size_t list_font(std::int32_t pitch) {
    const std::int32_t shrink = kBuildListPitch - pitch;
    return static_cast<std::size_t>(kListBase - (shrink == 0 ? 0 : (shrink < 5 ? 2 : 3)));
}

void move_area(HelpArea& a, std::int32_t left, std::int32_t right) {
    a.x1 = static_cast<std::int16_t>(a.x1 + left);
    a.x2 = static_cast<std::int16_t>(a.x2 + right);
}

// Fills rows kPlateTop .. kPlateBottom - 1 of a gap with the plain parts of the plate, each time from another column.
void fill_plate(render::Framebuffer8& picture, const render::Framebuffer8& original, std::int32_t x, std::int32_t w) {
    std::int32_t y = kPlateTop;
    for (std::size_t n = 0; y < kPlateBottom; ++n) {
        const render::Rect& from = kPlain[n % kPlain.size()];
        const std::int32_t shift = static_cast<std::int32_t>(n) * 41;
        for (std::int32_t row = 0; row < from.h && y < kPlateBottom; ++row, ++y) {
            if (std::ranges::any_of(kClamps, [y](const Rows& r) { return y >= r.top && y < r.bottom; })) {
                continue;
            }
            for (std::int32_t k = 0; k < w; ++k) {
                picture.put({x + k, y}, original.at({from.x + (shift + k) % from.w, from.y + row}));
            }
        }
    }
}

}  // namespace

// The place of a list entry, and the entry under a point.
render::Point BuildListPlace::at(std::size_t entry) const noexcept {
    const std::size_t in_column = std::max<std::size_t>(rows, 1);
    return {x + step * static_cast<std::int32_t>(entry / in_column),
            kBuildListTop + pitch * static_cast<std::int32_t>(entry % in_column)};
}

render::Rect BuildListPlace::field(std::size_t entry) const noexcept {
    const render::Point p = at(entry);
    return {p.x, p.y, width + kBuildFieldMore, pitch};
}

std::optional<std::size_t> BuildListPlace::entry_at(render::Point p) const noexcept {
    if (p.x < x || p.x >= x + step * (columns - 1) + width + kBuildFieldMore || p.y < kBuildListTop) {
        return std::nullopt;
    }
    const auto row = static_cast<std::size_t>((p.y - kBuildListTop) / pitch);
    if (columns == 1) {
        return row;
    }
    // Below the rows of a column there is nothing, not the next column.
    const auto column = static_cast<std::size_t>((p.x - x) / step);
    return row < rows ? column * rows + row : static_cast<std::size_t>(columns) * rows;
}

// Splits the extra width over building list, middle panel and ship list.
BuildLayout BuildLayout::for_canvas(render::Size canvas) {
    BuildLayout l;
    l.width = std::max(canvas.w / 2 * 2, kScreenSize.w);
    l.rows = std::max(canvas.h - kScreenSize.h, 0);
    if (l.extra() < kTwoColumns) {  // the names get room to stand in the font the number of rows allows
        l.left = l.extra() / 4;
        l.right = l.extra() / 4;
    } else {
        l.left = 160 + (l.extra() - kFirstWide) * 28 / 100;
        l.right = 28 + (l.extra() - kFirstWide) / 7;
    }
    l.middle = l.extra() - l.left - l.right;
    return l;
}

// The building list; a long one on a wide canvas gets two columns.
BuildListPlace BuildLayout::buildings(std::size_t count) const noexcept {
    BuildListPlace p{.x = kBuildLeftX, .width = kBuildLeftWidth + left, .rows = count};
    if (extra() >= kTwoColumns && list_pitch(count, kBuildListBottom + rows) < kBuildListPitch) {
        p.columns = 2;
        p.rows = (count + 1) / 2;
        p.step = (p.width + kColumnGap) / 2;
        p.width = p.step - kColumnGap;
    }
    p.pitch = list_pitch(p.rows, kBuildListBottom + rows);
    return p;
}

// The ship list.
BuildListPlace BuildLayout::ships(std::size_t count) const noexcept {
    return {.x = kBuildRightX + ships_x(),
            .width = kBuildRightWidth + right,
            .pitch = list_pitch(count, kBuildShipListBottom + rows),
            .rows = count};
}

// Where the build screen's picture is cut, by row.
std::vector<PictureBand> BuildLayout::bands() const {
    // The panels are holes; only the rails above and below them and the lines between the queue's slots are continued.
    const ColumnInsert list{.at = 110, .count = left, .from = 110, .length = 40};
    const ColumnInsert panel{.at = 400, .count = middle, .from = 345, .length = 55};
    const ColumnInsert ship_rows{.at = 580, .count = right, .from = 540, .length = 40};
    const ColumnInsert plate_left{.at = kPlateLeft, .count = right / 2, .from = kPlateLeft, .length = 2};
    // The same metal at both sides: at the right the rows have a bright line.
    const ColumnInsert plate_right{.at = kPlateRight, .count = right - right / 2, .from = kPlateLeft, .length = 2};
    return {{0,
             10,
             {list,
              {.at = 400, .count = middle, .from = 385, .length = 45},
              {.at = 580, .count = right, .from = 564, .length = 32}}},
            {10, kPlateTop, {list, panel, ship_rows}},
            {kPlateTop,
             kPlateBottom,
             {list, {.at = 390, .count = middle, .from = 250, .length = 90}, plate_left, plate_right}},
            {kPlateBottom,
             480,
             {{.at = 110, .count = left, .from = 66, .length = 60},
              {.at = 390, .count = middle, .from = 326, .length = 64},
              {.at = 580, .count = right, .from = 533, .length = 60}}}};
}

// The rails of all three panels are plain at the same height.
std::vector<RowInsert> BuildLayout::cuts() const {
    return {{.before = kPlainBottom, .first = kPlainTop, .last = kPlainBottom, .count = rows}};
}

// The help areas moved with the panels.
ScreenHelp BuildLayout::help() const {
    ScreenHelp out = help::build();
    if (original()) {
        return out;
    }
    const std::vector<RowInsert> tall = cuts();
    for (HelpArea& a : out.areas) {
        const bool lists = a.y1 < kPlateTop;
        a.y1 = static_cast<std::int16_t>(a.y1 + row_shift(tall, a.y1));
        a.y2 = static_cast<std::int16_t>(a.y2 + row_shift(tall, a.y2));
        if (a.x1 < 10) {  // the whole screen
            move_area(a, 0, extra());
        } else if (a.x1 == kBuildLeftX) {
            move_area(a, 0, left);
        } else if (a.x2 < kPanelSplit) {  // the item picture
            move_area(a, panel_x(), panel_x());
        } else if (a.x1 < kShipsSplit) {
            move_area(a, panel_x(), ships_x());
        } else if (lists) {
            move_area(a, ships_x(), extra());
        } else {
            move_area(a, buttons_x(), buttons_x());
        }
    }
    return out;
}

// The font in which the names fit the list.
render::TextStyle build_list_style(const render::FontSet& fonts, render::TextStyle style, const BuildListPlace& place,
                                   std::span<const std::string> names, bool larger) {
    const auto too_wide = [&](const std::string& name) { return render::text_width(fonts, style, name) > place.width; };
    style.font = list_font(place.pitch);
    if (larger) {
        std::size_t font = kListBase;
        while (font > style.font && fonts.faces[font].height + 2 > place.pitch) {
            --font;
        }
        style.font = font;
    }
    while (style.font > 1 && std::ranges::any_of(names, too_wide)) {
        if (larger && !style.hspace && fonts.faces[style.font].hspace > 1) {
            style.hspace = 1;
        } else {
            style.hspace.reset();
            --style.font;
        }
    }
    return style;
}

// The larger frame with its holes kept.
render::Sprite make_wide_build_frame(const render::Sprite& frame, const BuildLayout& layout) {
    // A pixel that shows what was there before is a hole: the frame is drawn over two different colours.
    render::Framebuffer8 on_black(kScreenSize, 0);
    render::Framebuffer8 on_one(kScreenSize, 1);
    render::draw_sprite(on_black, frame, {0, 0}, &kWholeScreen);
    render::draw_sprite(on_one, frame, {0, 0}, &kWholeScreen);
    const std::vector<PictureBand> bands = layout.bands();
    render::Framebuffer8 a = make_wide_picture(on_black, bands, layout.width);
    render::Framebuffer8 b = make_wide_picture(on_one, bands, layout.width);
    const std::int32_t half = layout.right / 2;
    for (render::Framebuffer8* picture : {&a, &b}) {
        fill_plate(*picture, on_black, kPlateLeft + layout.ships_x(), half);
        fill_plate(*picture, on_black, kPlateRight + layout.ships_x() + half, layout.right - half);
    }

    const std::vector<PictureZone> zones{{0, layout.width, layout.cuts()}};
    const std::int32_t height = kScreenSize.h + layout.rows;
    render::Sprite out = make_holed_sprite(make_tall_picture(a, zones, height), make_tall_picture(b, zones, height));
    out.translucent = frame.translucent;
    return out;
}

}  // namespace openmoo2::ui
