// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/map_layout.hpp"

#include <algorithm>
#include <array>
#include <cstddef>

#include "openmoo2/ui/screen.hpp"

namespace openmoo2::ui {
namespace {

// Rows of the frame picture: the rail above the map window, the button bar below it.
constexpr std::int32_t kMapTopRow = 22;
constexpr std::int32_t kBarTopRow = 422;
constexpr std::int32_t kPanelColumn = 527;  // the right panel starts here

// The top rail is plain on both sides of its centre ornament.
constexpr std::int32_t kRailCutLeft = 140;
constexpr std::int32_t kRailCutRight = 460;

// The six buttons of the bar. Rows with lettering are cut left and right of it, where the plate is plain in every row;
// all other rows once, at a place of the ribbed part that continues well with the kRibTile columns before it. The
// columns were chosen by comparing columns of the picture as the screen shows it.
struct ButtonCut {
    std::int32_t plate_left;
    std::int32_t plate_right;
    std::int32_t ribs;
};
constexpr std::array<ButtonCut, 6> kButtons = {
    {{17, 80, 53}, {91, 155, 123}, {172, 225, 207}, {315, 378, 355}, {394, 449, 430}, {478, 517, 502}}};
constexpr std::int32_t kRibTile = 14;  // three ribs
constexpr std::int32_t kLetterTop = 442;
constexpr std::int32_t kLetterBottom = 451;

// Additional columns of button k: the three left of ZOOM share one half of the extra width, the three right of it the
// other half, so ZOOM stays under the ornament of the top rail.
std::int32_t button_growth(std::int32_t extra, std::size_t k) noexcept {
    const std::int32_t half = extra / 2;
    const auto i = static_cast<std::int32_t>(k % 3);
    return half * (i + 1) / 3 - half * i / 3;
}

// Columns added into one row of the frame picture.
struct Insert {
    std::int32_t at = 0;     // the new columns come before this one
    std::int32_t count = 0;  // how many
    std::int32_t tile = 1;   // filled with this many columns left of `at`, repeated; 0 = nothing (transparent)
};

// Where the wide map screen takes new columns, by row.
std::vector<Insert> inserts(std::int32_t extra, std::int32_t y) {
    if (y < kMapTopRow) {
        return {{kRailCutLeft, extra / 2, 1}, {kRailCutRight, extra - extra / 2, 1}};
    }
    if (y < kBarTopRow) {
        return {{kPanelColumn, extra, 0}};
    }
    std::vector<Insert> out;
    const bool letters = y >= kLetterTop && y <= kLetterBottom;
    for (std::size_t k = 0; k < kButtons.size(); ++k) {
        const std::int32_t n = button_growth(extra, k);
        const ButtonCut& b = kButtons.at(k);
        if (letters) {
            out.push_back({b.plate_left, n / 2, 1});
            out.push_back({b.plate_right, n - n / 2, 1});
        } else {
            out.push_back({b.ribs, n, kRibTile});
        }
    }
    return out;
}

}  // namespace

// The layout for a canvas width, even and not below the original's.
MapLayout MapLayout::for_width(std::int32_t canvas_width) noexcept {
    return {.width = std::max(canvas_width / 2 * 2, kScreenSize.w)};
}

// How far a point of the original moves right in the wide frame.
std::int32_t MapLayout::shift(render::Point at) const noexcept {
    if (extra() == 0) {
        return 0;
    }
    if (at.y >= kMapTopRow && at.y < kBarTopRow) {
        return at.x >= kPanelColumn ? extra() : 0;
    }
    if (at.y < kMapTopRow) {
        return (at.x >= kRailCutLeft ? extra() / 2 : 0) + (at.x >= kRailCutRight ? extra() - extra() / 2 : 0);
    }
    std::int32_t moved = 0;
    for (std::size_t k = 0; k < kButtons.size(); ++k) {
        if (at.x >= kButtons.at(k).ribs) {
            moved += button_growth(extra(), k);
        }
    }
    return moved;
}

render::Rect MapLayout::place(render::Rect r) const noexcept {
    const std::int32_t left = shift({r.x, r.y});
    const std::int32_t right = shift({r.x + r.w - 1, r.y});
    return {r.x + left, r.y, r.w + right - left, r.h};
}

// For each wide column of a row the source column, -1 for none.
std::vector<std::int32_t> MapLayout::columns(std::int32_t y) const {
    std::vector<std::int32_t> out;
    out.reserve(static_cast<std::size_t>(width));
    std::int32_t next = 0;
    const auto copy_to = [&](std::int32_t end) {
        for (; next < end; ++next) {
            out.push_back(next);
        }
    };
    for (const Insert& i : inserts(extra(), y)) {
        copy_to(i.at);
        for (std::int32_t n = 0; n < i.count; ++n) {
            out.push_back(i.tile == 0 ? -1 : i.at - i.tile + n % i.tile);
        }
    }
    copy_to(kScreenSize.w);
    return out;
}

// The frame picture stretched to the wide canvas, with its transparency.
WideFrame make_wide_frame(const render::Sprite& frame, const MapLayout& layout, render::Point corner) {
    // A pixel is transparent when two drawings over different grounds differ there.
    render::Framebuffer8 on_zero(kScreenSize, 0);
    render::Framebuffer8 on_one(kScreenSize, 1);
    render::draw_sprite(on_zero, frame, corner, &kWholeScreen);
    render::draw_sprite(on_one, frame, corner, &kWholeScreen);
    WideFrame out;
    out.width = layout.width;
    out.pixels.resize({layout.width, kScreenSize.h});
    out.opaque.assign(out.pixels.pixels().size(), 0);
    for (std::int32_t y = 0; y < kScreenSize.h; ++y) {
        const auto zero = on_zero.row(y);
        const auto one = on_one.row(y);
        const auto to = out.pixels.row(y);
        const std::vector<std::int32_t> from = layout.columns(y);
        for (std::size_t x = 0; x < from.size() && x < to.size(); ++x) {
            if (from[x] < 0) {
                continue;
            }
            const auto c = static_cast<std::size_t>(from[x]);
            to[x] = zero[c];
            out.opaque[static_cast<std::size_t>(y) * to.size() + x] = zero[c] == one[c] ? 1 : 0;
        }
    }
    return out;
}

// The same as a sprite of runs.
render::Sprite make_wide_part(const render::Sprite& part, const MapLayout& layout, render::Point corner) {
    const WideFrame wide = make_wide_frame(part, layout, corner);
    render::Sprite out;
    out.size = wide.pixels.size();
    const auto pixels = wide.pixels.pixels();
    for (std::int32_t y = 0; y < out.size.h; ++y) {
        const std::size_t row = static_cast<std::size_t>(y) * static_cast<std::size_t>(out.size.w);
        for (std::int32_t x = 0; x < out.size.w; ++x) {
            const std::size_t i = row + static_cast<std::size_t>(x);
            if (wide.opaque[i] == 0) {
                continue;
            }
            if (x == 0 || wide.opaque[i - 1] == 0) {
                out.runs.push_back({.row = y,
                                    .skip_from = x,
                                    .column = x,
                                    .offset = static_cast<std::uint32_t>(out.bytes.size()),
                                    .count = 0});
            }
            ++out.runs.back().count;
            out.bytes.push_back(pixels[i]);
        }
    }
    return out;
}

// Draws the opaque pixels of the wide frame.
void draw_wide_frame(render::Framebuffer8& fb, const WideFrame& frame) noexcept {
    if (fb.size() != frame.pixels.size()) {
        return;
    }
    const auto to = fb.pixels();
    const auto from = frame.pixels.pixels();
    for (std::size_t i = 0; i < to.size(); ++i) {
        if (frame.opaque[i] != 0) {
            to[i] = from[i];
        }
    }
}

// Where the original's 640 columns go on a wide map so that a star's box stays free.
std::int32_t map_frame_shift(std::int32_t canvas_width, std::int32_t star_x) noexcept {
    // The boxes stand at the right end of the original's map window for a star in its left half and at the left end
    // otherwise (popup_origin, fleet_panel_layout). The widest box leaves the columns 22..179 or 370..527 free.
    constexpr std::int32_t kStarLeft = 150;
    constexpr std::int32_t kStarRight = 400;
    const std::int32_t room = canvas_width - kScreenSize.w;
    if (room <= 0) {
        return 0;
    }
    const bool box_right = star_x - kStarLeft <= room;
    const std::int32_t left = std::clamp(star_x - (box_right ? kStarLeft : kStarRight), 0, room);
    return left - frame_left(canvas_width, 0);
}

}  // namespace openmoo2::ui
