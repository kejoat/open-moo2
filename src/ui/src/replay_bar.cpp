// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/replay_bar.hpp"

#include <algorithm>
#include <numeric>

#include "openmoo2/ui/galaxy_map.hpp"

namespace openmoo2::ui {
namespace {

// The bar of the map in the original's picture: from the left border to the end of the last button.
constexpr render::Rect kBar{0, 427, 540, 50};

// Its left and right end stay as they are; between them one plain column of the plate, or three of its ribs, repeat.
// In the rows with words the ends are cut before the first word and behind the last one.
constexpr std::int32_t kWordTop = 441;
constexpr std::int32_t kWordBottom = 451;
constexpr std::int32_t kPlateLeft = 17;
constexpr std::int32_t kPlateRight = 517;
constexpr std::int32_t kRibsLeft = 53;
constexpr std::int32_t kRibsRight = 502;
constexpr std::int32_t kRibTile = 14;
// Where there is room beside the field, the plate ends there as the buttons beside ZOOM do.
constexpr std::int32_t kZoomLeft = 234;   // behind the last column of the button left of ZOOM
constexpr std::int32_t kZoomRight = 308;  // the first column of the button right of it
constexpr std::int32_t kEndRibs = 19;     // columns of such an end
constexpr std::int32_t kEndPlate = 7;     // the same in the rows with words
constexpr std::int32_t kEndsFrom = 80;    // the least columns beside the field

// The recess of the stardate, at the top of the right panel: the field for the status line is made of it. Its ends
// stay, a plain column between them repeats, and it loses rows of its dark inside.
constexpr render::Rect kDateField{541, 25, 78, 18};
constexpr std::int32_t kFieldEnd = 12;     // columns of an end with its bevel
constexpr std::int32_t kFieldPlain = 14;   // a column without a digit
constexpr std::int32_t kFieldLess = 1;     // rows it is lower here
constexpr std::int32_t kFieldLessAt = 13;  // where they are taken out
constexpr std::int32_t kFieldRim = 2;      // rows of its upper rim; the lower one has three

// The row of buttons: their places in the sockets, and the widths, narrower where the map is not wide.
constexpr std::int32_t kFieldTop = 427;
constexpr std::int32_t kButtonTop = 451;
constexpr std::int32_t kGap = 4;
constexpr std::int32_t kSocketBorder = 6;
constexpr std::array<std::int32_t, kReplayBarButtons - 1> kWide{104, 46, 40, 40, 46, 88, 132};
constexpr std::array<std::int32_t, kReplayBarButtons - 1> kNarrow{96, 44, 38, 38, 44, 84, 116};
constexpr std::int32_t kEnough = 60;  // columns more than the original's that the wide ones need

template <std::size_t N>
constexpr std::int32_t row_width(const std::array<std::int32_t, N>& widths) noexcept {
    return std::accumulate(widths.begin(), widths.end(), kGap * (static_cast<std::int32_t>(N) - 1));
}

// The column of the original's picture that a column of the plate shows; `field`: the columns the field covers.
constexpr std::int32_t plate_column(std::int32_t x, std::int32_t y, std::int32_t extra,
                                    const render::Rect& field) noexcept {
    const bool words = y >= kWordTop && y <= kWordBottom;
    const std::int32_t left = words ? kPlateLeft : kRibsLeft;
    const std::int32_t right = words ? kPlateRight : kRibsRight;
    const std::int32_t end = words ? kEndPlate : kEndRibs;
    const std::int32_t behind = field.x + field.w;
    if (field.x >= kEndsFrom && x < field.x && x >= field.x - end) {
        return kZoomLeft - (field.x - x);
    }
    if (kBar.w + extra - behind >= kEndsFrom && x >= behind && x < behind + end) {
        return kZoomRight + (x - behind);
    }
    if (x < left) {
        return x;
    }
    if (x >= right + extra) {
        return x - extra;
    }
    return words ? left - 1 : left - kRibTile + (x - left) % kRibTile;
}

// The same for the field, from its left end.
constexpr std::int32_t field_column(std::int32_t x, std::int32_t width) noexcept {
    return x < kFieldEnd ? x : (x >= width - kFieldEnd ? x - width + kDateField.w : kFieldPlain);
}

}  // namespace

ReplayBarPlaces ReplayBarPlaces::for_map(const MapLayout& map) noexcept {
    ReplayBarPlaces out;
    const std::int32_t down = map.extra_rows();
    out.bar = {kBar.x, kBar.y + down, kBar.w + map.extra(), kBar.h};
    const auto& widths = map.extra() >= kEnough ? kWide : kNarrow;
    const std::int32_t total = row_width(widths);
    // ZOOM is in the middle of the map's bar, and so is this row.
    const render::Rect zoom = map.place(kZoomInButton);
    const std::int32_t left = zoom.x + zoom.w / 2 - total / 2;
    std::int32_t x = left;
    for (std::size_t i = 0; i < widths.size(); ++i) {
        out.buttons.at(i) = {x, kButtonTop + down, widths.at(i), kMetalButtonHeight};
        x += widths.at(i) + kGap;
    }
    out.field = {left - kSocketBorder, kFieldTop + down, total + 2 * kSocketBorder, kDateField.h - kFieldLess};
    out.line = {out.field.x + kFieldEnd, out.field.y + kFieldRim, out.field.w - 2 * kFieldEnd,
                out.field.h - 2 * kFieldRim - 1};
    out.turn = map.place(kTurnButton);
    out.buttons.back() = {out.turn.x, out.turn.y + (out.turn.h - kMetalButtonHeight) / 2, out.turn.w,
                          kMetalButtonHeight};
    return out;
}

PixelImage make_replay_bar(const render::Sprite& frame, const MapLayout& map) {
    if (!(frame.size == kScreenSize)) {
        return {};
    }
    const PixelImage from = to_pixels(frame);
    const ReplayBarPlaces places = ReplayBarPlaces::for_map(map);
    PixelImage out({places.bar.w, places.bar.h});
    const render::Rect field{places.field.x - places.bar.x, places.field.y - places.bar.y, places.field.w,
                             places.field.h};
    // The plate.
    for (std::int32_t y = 0; y < out.size.h; ++y) {
        for (std::int32_t x = 0; x < out.size.w; ++x) {
            out.set(x, y, from.at(plate_column(x, kBar.y + y, map.extra(), field), kBar.y + y));
        }
    }
    // The field on it.
    for (std::int32_t y = 0; y < field.h; ++y) {
        const std::int32_t row = kDateField.y + (y < kFieldLessAt ? y : y + kFieldLess);
        for (std::int32_t x = 0; x < field.w; ++x) {
            out.set(field.x + x, field.y + y, from.at(kDateField.x + field_column(x, field.w), row));
        }
    }
    return out;
}

void draw_replay_bar(Surface& surface, const PixelImage& picture, const ReplayBarPlaces& places) {
    if (picture.empty()) {
        return;
    }
    render::Framebuffer8& to = surface.pixels();
    for (std::int32_t y = 0; y < picture.size.h; ++y) {
        for (std::int32_t x = 0; x < picture.size.w; ++x) {
            if (const std::int16_t v = picture.at(x, y); v >= 0) {
                to.put({places.bar.x + x, places.bar.y + y}, static_cast<std::uint8_t>(v));
            }
        }
    }
    to.fill_rect(places.turn, 0);  // the button that stands here is lower than TURN: a dark gap above and below it
}

}  // namespace openmoo2::ui
