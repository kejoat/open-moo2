// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/wide_paintings.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <vector>

#include "openmoo2/ui/tall_picture.hpp"
#include "openmoo2/ui/wide_lists.hpp"

namespace openmoo2::ui {
namespace {

// ---- the main menu's painting ---------------------------------------------------------------------------------

constexpr std::int32_t kSpaceTop = 38, kSpaceBottom = 445;  // the rows inside the frame
// The way from the top to the bottom between the ships and the station: through black space, round the nebula, which
// stays whole at the left, and along the lower edge of the station's arm, which points at the ships.
constexpr std::array<render::Point, 18> kCut{{{373, 0},
                                              {373, 165},
                                              {342, 178},
                                              {342, 239},
                                              {294, 240},
                                              {296, 249},
                                              {299, 250},
                                              {311, 254},
                                              {323, 257},
                                              {337, 260},
                                              {345, 263},
                                              {349, 268},
                                              {349, 298},
                                              {345, 300},
                                              {325, 310},
                                              {312, 315},
                                              {297, 318},
                                              {297, 480}}};
// The arm hides a piece of the nebula. In the left part this piece is filled from the rows above and below it.
constexpr std::int32_t kArmTop = 240, kArmBottom = 264, kArmLeft = 294, kArmRight = 342;
// A piece of the painting with nothing but stars, and the squares of it that fill the new space.
constexpr render::Rect kStars{490, 345, 108, 80};
constexpr std::int32_t kSquare = 12;
// The device at the bottom stands in front of the painting from row 432 on. Where it goes away, the space goes on and
// the foot of the station, which ended there, gets these rows from its own last ones.
constexpr std::int32_t kDeviceTop = 432, kDeviceLeft = 160, kDeviceRight = 480;
constexpr std::int32_t kDeviceBodyLeft = 182, kDeviceBodyRight = 460;

// The lower edge of the arm in a column.
std::int32_t arm_end(std::int32_t x) noexcept {
    std::int32_t y = kArmTop + 1;
    while (y < kArmBottom && menu_painting_cut(y) <= x) {
        ++y;
    }
    return y;
}

// Squares of the star piece from changing places, the same ones for every call.
class StarSquares {
public:
    StarSquares(const render::Framebuffer8& painting, std::int32_t width)
        : painting_(&painting), columns_(width / kSquare + 1) {
        std::uint32_t seed = 1;
        const auto next = [&seed](std::int32_t below) {
            seed = seed * 1103515245U + 12345U;
            return static_cast<std::int32_t>((seed >> 16U) % static_cast<std::uint32_t>(below));
        };
        const std::int32_t rows = kScreenSize.h / kSquare + 1;
        for (std::int32_t n = 0; n < rows * columns_; ++n) {
            const std::int32_t x = kStars.x + next(kStars.w - kSquare);
            from_.push_back({x, kStars.y + next(kStars.h - kSquare)});
        }
    }
    [[nodiscard]] std::uint8_t at(std::int32_t x, std::int32_t y) const {
        const render::Point from = from_[static_cast<std::size_t>(y / kSquare * columns_ + x / kSquare)];
        return painting_->at({from.x + x % kSquare, from.y + y % kSquare});
    }

private:
    const render::Framebuffer8* painting_;
    std::int32_t columns_;
    std::vector<render::Point> from_{};
};

}  // namespace

// The menu's place on a wide canvas.
MainMenuPlaces MainMenuPlaces::for_width(std::int32_t canvas_width) noexcept {
    return {.width = std::max(canvas_width / 2 * 2, kScreenSize.w)};
}

ScreenHelp MainMenuPlaces::help() const {
    ScreenHelp out = help::main_menu();
    for (HelpArea& a : out.areas) {
        a.x1 = static_cast<std::int16_t>(a.x1 + menu_x());
        a.x2 = static_cast<std::int16_t>(a.x2 + menu_x());
    }
    return out;
}

// The column where the painting is cut apart, by row.
std::int32_t menu_painting_cut(std::int32_t y) noexcept {
    std::size_t to = 1;
    while (to + 1 < kCut.size() && y >= kCut.at(to).y) {
        ++to;
    }
    const render::Point a = kCut.at(to - 1);
    const render::Point b = kCut.at(to);
    return a.x + (b.x - a.x) * (y - a.y) / (b.y - a.y);
}

// The painting pulled apart along the cut, with stars in the new space.
render::Framebuffer8 make_wide_menu_painting(const render::Framebuffer8& picture, const render::Framebuffer8& painting,
                                             std::int32_t width) {
    const std::int32_t extra = width - kScreenSize.w;
    const std::int32_t half = extra / 2;
    // The frame is the one of the new-game screens; the rows between the rails are painted below.
    const std::array<PictureBand, 2> rails{{{0,
                                             kSpaceTop,
                                             {{.at = 130, .count = half, .from = 99, .length = 31},
                                              {.at = 509, .count = extra - half, .from = 509, .length = 29}}},
                                            {kSpaceBottom,
                                             kScreenSize.h,
                                             {{.at = 135, .count = half, .from = 118, .length = 17},
                                              {.at = 490, .count = extra - half, .from = 490, .length = 16}}}}};
    render::Framebuffer8 out = make_wide_picture(picture, rails, width);
    const StarSquares stars(painting, width);
    for (std::int32_t y = kSpaceTop; y < kSpaceBottom; ++y) {
        const std::int32_t cut = menu_painting_cut(y);
        const bool device_row = y >= kDeviceTop;
        for (std::int32_t x = 0; x < width; ++x) {
            const std::int32_t right = x - extra;
            const std::int32_t device = x - half;
            std::uint8_t c = 0;
            if (device_row && device >= kDeviceBodyLeft && device < kDeviceBodyRight) {
                c = picture.at({device, y});
            } else if (x < cut) {
                c = device_row && x >= kDeviceLeft ? stars.at(x, y) : picture.at({x, y});
            } else if (right >= cut) {
                const bool hidden = device_row && right < kDeviceRight;
                c = hidden ? painting.at({right, 2 * kDeviceTop - 1 - y}) : picture.at({right, y});
            } else if (y >= kArmTop && y < kArmBottom && x >= kArmLeft && x < kArmRight) {
                const std::int32_t end = arm_end(x);
                c = painting.at({x, y < (kArmTop + end) / 2 ? 2 * kArmTop - 1 - y : 2 * end - 1 - y});
            } else {
                c = stars.at(x, y);
            }
            out.put({x, y}, c);
        }
    }
    return out;
}

// ---- score and hall of fame -------------------------------------------------------------------------------------

// Places of the score screens on a wide canvas.
ScorePlaces ScorePlaces::for_width(std::int32_t canvas_width) noexcept {
    return for_canvas({canvas_width, kScreenSize.h});
}

ScorePlaces ScorePlaces::for_canvas(render::Size canvas) noexcept {
    return {.width = std::max(canvas.w / 2 * 2, kScreenSize.w), .height = std::max(canvas.h, kScreenSize.h)};
}

// The wide score background; a table also gets wider columns.
render::Framebuffer8 make_wide_score_background(const render::Framebuffer8& picture, const ScorePlaces& places,
                                                bool table) {
    const std::int32_t extra = places.extra();
    const std::int32_t half = extra / 2;
    constexpr std::int32_t kPlateLeft = 162, kPlateRight = 478;  // the plate of the title is cut beside the lettering
    const auto middle = [extra](std::int32_t top, std::int32_t bottom, std::int32_t from, std::int32_t length) {
        return PictureBand{top, bottom, {{.at = 320, .count = extra, .from = from, .length = length}}};
    };
    PictureBand field = middle(130, 416, 320, 1);
    if (table) {
        field.inserts = {{.at = 200, .count = places.leader_growth(), .from = 200, .length = 60},
                         {.at = 320, .count = places.race_growth(), .from = 320, .length = 30},
                         {.at = 400, .count = places.level_growth(), .from = 400, .length = 40},
                         {.at = 470, .count = places.points_growth(), .from = 470, .length = 20}};
    }
    const std::array<PictureBand, 7> bands{{middle(0, 36, 252, 140),
                                            {36,
                                             78,
                                             {{.at = kPlateLeft, .count = half, .from = 159, .length = 5},
                                              {.at = kPlateRight, .count = extra - half, .from = 474, .length = 5}}},
                                            middle(78, 96, 225, 190),
                                            middle(96, 130, 248, 143),
                                            field,
                                            middle(416, 433, 214, 103),
                                            {433,
                                             kScreenSize.h,
                                             {{.at = 154, .count = half, .from = 132, .length = 22},
                                              {.at = 507, .count = extra - half, .from = 507, .length = 23}}}}};
    render::Framebuffer8 out = make_wide_picture(picture, bands, places.width);
    // The inner part of the title's plate has no plain columns: its new columns show the same metal from the strip
    // below the plate, up and down again.
    constexpr std::int32_t kInnerTop = 43, kInnerBottom = 70, kStripTop = 79, kStripRows = 17;
    constexpr std::int32_t kStripLeft = 225, kStripColumns = 190;
    for (std::int32_t y = kInnerTop; y < kInnerBottom; ++y) {
        const std::int32_t k = y - kInnerTop;
        const std::int32_t row = kStripTop + (k < kStripRows ? k : 2 * kStripRows - 1 - k);
        for (std::int32_t n = 0; n < half; ++n) {
            out.put({kPlateLeft + n, y}, picture.at({kStripLeft + n % kStripColumns, row}));
        }
        for (std::int32_t n = 0; n < extra - half; ++n) {
            out.put({kPlateRight + half + n, y}, picture.at({kStripLeft + n % kStripColumns, row}));
        }
    }
    return out;
}

namespace {

// The wall below the statues' feet has no row that could be repeated. Its new rows show the strip of the same wall
// below the title's plate, turned upright: lanes beside each other, every second one mirrored so that they join, each
// begun at another place so that no repetition is seen.
constexpr render::Rect kWallStrip{225, 80, 190, 14};

// Fills `to`; the lanes are counted from column `first`.
void draw_wall(render::Framebuffer8& out, const render::Framebuffer8& picture, render::Rect to, std::int32_t first) {
    constexpr std::int32_t kLaneStep = 67, kStart = 20;
    for (std::int32_t x = to.x; x < to.x + to.w; ++x) {
        const std::int32_t lane = (x - first) / kWallStrip.h;
        const std::int32_t in_lane = (x - first) % kWallStrip.h;
        const std::int32_t row = kWallStrip.y + (lane % 2 == 0 ? in_lane : kWallStrip.h - 1 - in_lane);
        for (std::int32_t y = 0; y < to.h; ++y) {
            out.put({x, to.y + y}, picture.at({kWallStrip.x + (y + lane * kLaneStep + kStart) % kWallStrip.w, row}));
        }
    }
}

// The cuts of the table's lines for some columns. All lines but the first have plain rows above and below the number
// and the knob of the dividers. The statues' hands reach into the first one, so the caller names the cut in its upper
// part (its `count` is filled in here).
std::vector<RowInsert> line_cuts(const ScorePlaces& places, RowInsert first) {
    constexpr std::int32_t kFirstTop = 131, kPitch = 29;
    std::vector<RowInsert> out;
    for (std::int32_t n = 0; n < ScorePlaces::kLines; ++n) {
        const std::int32_t top = kFirstTop + kPitch * n;
        const std::int32_t above = places.line_top_growth(n);
        out.push_back(n == 0 ? first : RowInsert{.before = top + 3, .first = top + 2, .last = top + 3});
        out.back().count = above;
        out.push_back(
            {.before = top + 20, .first = top + 19, .last = top + 20, .count = places.line_growth(n) - above});
    }
    return out;
}

}  // namespace

// Pipes, edges, table and wall have cuts of their own, where they are plain. The statues stay at the title, which their
// hands hold; the corners go down.
render::Framebuffer8 make_large_score_background(const render::Framebuffer8& picture, const ScorePlaces& places,
                                                 bool table) {
    const render::Framebuffer8 wide = make_wide_score_background(picture, places, table);
    const std::int32_t down = places.down();
    if (down == 0) {
        return wide;
    }
    const std::int32_t w = places.width;
    constexpr std::int32_t kFeet = 420, kShadow = 401;  // below the feet; above the shadow of the right corner
    const auto plain = [down](std::int32_t before, std::int32_t length) {
        return std::vector<RowInsert>{{.before = before, .first = before - length, .last = before, .count = down}};
    };
    std::vector<PictureZone> zones{
        {0, 28, plain(257, 36)}, {28, 40, plain(373, 24)}, {40, 114, plain(kFeet, 1)}, {114, 135, plain(277, 17)}};
    if (table) {
        // The first line: the statue's arm left of its number, the number, the divider, the fields, the other hand.
        zones.push_back({135, 145, line_cuts(places, {.before = 151, .first = 150, .last = 151})});
        zones.push_back({145, 156, line_cuts(places, {.before = 138, .first = 151, .last = 152})});
        zones.push_back({156, 162, line_cuts(places, {.before = 136, .first = 149, .last = 150})});
        zones.push_back({162, w - 160, line_cuts(places, {.before = 135, .first = 134, .last = 135})});
        zones.push_back({w - 160, w - 135, line_cuts(places, {.before = 140, .first = 139, .last = 140})});
    } else {
        zones.push_back({135, w - 135, plain(300, 1)});
    }
    zones.push_back({w - 135, w - 113, plain(280, 26)});
    zones.push_back({w - 113, w - 53, plain(kFeet, 1)});
    zones.push_back({w - 53, w - 45, plain(kShadow, 1)});
    zones.push_back({w - 45, w - 28, plain(372, 21)});
    zones.push_back({w - 28, w, plain(260, 40)});
    render::Framebuffer8 out = make_tall_picture(wide, zones, places.height);
    draw_wall(out, picture, {40, kFeet, 74, down}, 40);
    draw_wall(out, picture, {w - 113, kFeet, 60, down}, w - 113);
    draw_wall(out, picture, {w - 53, kShadow, 8, down}, w - 113);
    return out;
}

}  // namespace openmoo2::ui
