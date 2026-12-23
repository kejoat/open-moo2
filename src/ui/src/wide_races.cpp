// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/wide_races.hpp"

#include <algorithm>
#include <array>
#include <span>
#include <vector>

#include "openmoo2/ui/surface.hpp"
#include "openmoo2/ui/wide_lists.hpp"

namespace openmoo2::ui {
namespace {

// Rows of the background picture.
constexpr std::int32_t kRail = 10;                             // above the title
constexpr std::int32_t kLettersTop = 21, kLettersBottom = 32;  // of the title
constexpr std::int32_t kPanels = 44;                           // the panels begin
constexpr std::int32_t kStripRows = 14;                        // of the spy mode buttons
constexpr std::array<std::int32_t, 4> kLeftStrips{126, 233, 338, 445};
constexpr std::array<std::int32_t, 3> kRightStrips{126, 233, 338};
constexpr std::int32_t kBonusTop = 366, kBonusBottom = 386;      // the spy and agent values
constexpr std::int32_t kButtonsTop = 420, kButtonsBottom = 464;  // the four buttons and RETURN
constexpr std::int32_t kBottomRail = 470;
constexpr std::int32_t kButtonsEnd = 520;                      // the line between the four buttons and RETURN
constexpr std::array<std::int32_t, 3> kSpaces{147, 254, 360};  // the spaces between the plates end before these
constexpr render::Rect kStripes{345, 392, 150, 12};            // an empty part of the plate above the buttons

// Whether a row lies in a strip of buttons.
bool in_strip(std::span<const std::int32_t> strips, std::int32_t y) {
    return std::ranges::any_of(strips, [y](std::int32_t top) { return y >= top && y < top + kStripRows; });
}

// Where one row of the races picture is cut.
std::vector<ColumnInsert> inserts_of(std::int32_t y, const RacesPlaces& p) {
    const std::int32_t half = p.half();
    const std::int32_t rest = p.extra() - half;
    if (y < kRail) {
        return {{342, p.extra(), 172, 170}};
    }
    if (y >= kBottomRail) {
        return {{320, p.extra(), 177, 143}};
    }
    if (y < kPanels) {  // the plate of the title beside the lettering
        const bool letters = y >= kLettersTop && y < kLettersBottom;
        return {{200, half, 190, letters ? 20 : 240}, {440, rest, letters ? 425 : 200, letters ? 25 : 240}};
    }
    // The strip of the spy mode buttons is cut between the buttons, the plates anywhere.
    const auto strip = [&](std::int32_t left, std::int32_t count) {
        return std::array<ColumnInsert, 2>{
            {{left + 75, count / 2, left + 69, 6}, {left + 148, count - count / 2, left + 142, 6}}};
    };
    std::vector<ColumnInsert> out;
    if (in_strip(kLeftStrips, y)) {
        const auto left = strip(121, half);
        out.assign(left.begin(), left.end());
    } else {
        out.push_back({280, half, 145, 135});
    }
    if (in_strip(kRightStrips, y)) {
        const auto right = strip(333, rest);
        out.insert(out.end(), right.begin(), right.end());
    } else if (y >= kBonusTop && y < kBonusBottom) {
        out.push_back({500, rest / 2, 430, 70});
        out.push_back({605, rest - rest / 2, 535, 70});
    } else if (y >= kButtonsTop && y < kButtonsBottom) {
        out.push_back({kButtonsEnd, rest, 345, 1});  // filled below
    } else {
        out.push_back({500, rest, 345, 155});
    }
    return out;
}

// The wide and tall races picture.
render::Framebuffer8 make_wide(const render::Framebuffer8& original, const RacesPlaces& p) {
    std::vector<PictureBand> bands;
    for (std::int32_t y = 0; y < kScreenSize.h; ++y) {
        bands.push_back({y, y + 1, inserts_of(y, p)});
    }
    render::Framebuffer8 out = make_wide_picture(original, bands, p.width);
    // Between the four buttons and RETURN the plate above them goes on.
    for (std::int32_t y = kButtonsTop; y < kButtonsBottom; ++y) {
        const std::int32_t row = kStripes.y + (y - kButtonsTop) % kStripes.h;
        for (std::int32_t x = 0; x < p.extra() - p.half(); ++x) {
            out.put({kButtonsEnd + p.half() + x, y}, original.at({kStripes.x + x % kStripes.w, row}));
        }
    }
    // The pipes at both edges have rings of their own: they become longer where they are plain.
    constexpr std::int32_t kPipe = 13;
    const std::array<PictureZone, 3> zones{
        {{0, kPipe, {{.before = 290, .first = 270, .last = 290, .count = p.down()}}},
         {kPipe, p.width - kPipe, p.inserts()},
         {p.width - kPipe, p.width, {{.before = 207, .first = 185, .last = 207, .count = p.down()}}}}};
    return make_tall_picture(out, zones, p.height);
}

}  // namespace

// Places of the wide races screen and its help areas.
RacesPlaces RacesPlaces::for_width(std::int32_t canvas_width) noexcept {
    return {.width = std::max(canvas_width / 2 * 2, kScreenSize.w)};
}

RacesPlaces RacesPlaces::for_canvas(render::Size canvas) noexcept {
    RacesPlaces p = for_width(canvas.w);
    p.height = std::max(canvas.h, kScreenSize.h);
    return p;
}

// The rows of the uppermost space are plain, the lower two have marks: all get their new rows from it.
std::vector<RowInsert> RacesPlaces::inserts() const {
    std::vector<RowInsert> out;
    for (std::size_t k = 0; k < kSpaces.size(); ++k) {
        const std::int32_t before = kSpaces[k];
        out.push_back({.before = before, .first = 144, .last = 147, .count = panel_y(k + 1) - panel_y(k)});
    }
    return out;
}

ScreenHelp RacesPlaces::help() const {
    ScreenHelp out = help::races();
    const std::vector<RowInsert> rows = inserts();
    for (HelpArea& a : out.areas) {
        tall_area(a, rows);
        const bool right = a.x1 >= kScreenSize.w / 2;
        const bool to_edge = a.x2 == kScreenSize.w - 1;
        a.x1 = static_cast<std::int16_t>(a.x1 + (right ? half() : 0));
        a.x2 = static_cast<std::int16_t>(a.x2 + (to_edge ? extra() : half()));
    }
    return out;
}

// The wide background with its holes kept.
render::Sprite make_wide_races_background(const render::Sprite& background, const RacesPlaces& places) {
    const auto over = [&](std::uint8_t ground) {
        render::Framebuffer8 original(kScreenSize, ground);
        render::draw_sprite(original, background, {0, 0}, &kWholeScreen);
        return make_wide(original, places);
    };
    return make_holed_sprite(over(0), over(1));
}

}  // namespace openmoo2::ui
