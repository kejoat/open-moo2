// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/design_frame.hpp"

#include <algorithm>
#include <array>
#include <cstddef>

namespace openmoo2::ui {
namespace {

using render::Point;
using render::Rect;

// Copies a part of one picture into another; what is open in it changes nothing.
void copy_part(PixelImage& to, Point at, const PixelImage& from, const Rect& part) {
    for (std::int32_t y = 0; y < part.h; ++y) {
        for (std::int32_t x = 0; x < part.w; ++x) {
            if (const std::int16_t v = from.at(part.x + x, part.y + y); v != PixelImage::kClear) {
                to.set(at.x + x, at.y + y, v);
            }
        }
    }
}

// Bare metal of the title's plate, above and below its letters, in turn and each time from another column, so that the
// repetition is not seen.
void fill_bare(PixelImage& to, const Rect& area, const PixelImage& top) {
    constexpr std::array<Rect, 2> kMetal{{{84, 35, 446, 8}, {84, 13, 446, 7}}};
    constexpr std::int32_t kShift = 41;
    std::int32_t y = 0;
    for (std::size_t n = 0; y < area.h; ++n) {
        const Rect& from = kMetal.at(n % kMetal.size());
        for (std::int32_t row = 0; row < from.h && y < area.h; ++row, ++y) {
            for (std::int32_t x = 0; x < area.w; ++x) {
                const std::int32_t column = (area.x + x + static_cast<std::int32_t>(n) * kShift) % from.w;
                to.set(area.x + x, area.y + y, top.at(from.x + column, from.y + row));
            }
        }
    }
}

}  // namespace

PixelImage make_design_strip(const render::Sprite& weapon_top, const render::Sprite& weapon_bottom) {
    constexpr std::int32_t kStrip = 38;  // rows of the metal with its edges; below it the weapon box goes on
    constexpr Rect kFilters{97, 7, 436, 29};
    const PixelImage low = to_pixels(weapon_bottom);
    PixelImage out({low.size.w, kDesignStripHeight});
    copy_part(out, {0, 0}, low, {0, 0, low.size.w, kStrip});
    fill_bare(out, kFilters, to_pixels(weapon_top));
    constexpr std::int32_t kEdge = kDesignStripHeight - kStrip;
    copy_part(out, {0, kStrip}, low, {0, low.size.h - kEdge, low.size.w, kEdge});
    return out;
}

PixelImage make_design_top(const render::Sprite& weapon_top, const render::Sprite& system_top) {
    constexpr Rect kPlate{76, 13, 470, 26};  // with the letters, inside the corners; a row lower on the weapon box
    PixelImage out = to_pixels(weapon_top);
    copy_part(out, {kPlate.x, kPlate.y + 1}, to_pixels(system_top), kPlate);
    return out;
}

PixelImage make_design_window(const render::Sprite& weapon_top, const render::Sprite& weapon_middle,
                              const render::Sprite& weapon_bottom, std::int32_t side) {
    constexpr std::int32_t kLeft = 13, kRight = 14, kLower = 12;  // how thick the edges are
    constexpr Rect kPipe{0, 0, 0, 8}, kLine{0, 47, 0, 4};         // rows of the upper end
    const PixelImage top = to_pixels(weapon_top);
    const PixelImage middle = to_pixels(weapon_middle);
    const PixelImage low = to_pixels(weapon_bottom);
    PixelImage out({side, side});
    const Rect inside = design_window_inside(side);
    for (std::int32_t y = 0; y < inside.h; ++y) {
        for (std::int32_t x = 0; x < inside.w; ++x) {
            out.set(inside.x + x, inside.y + y, 0);
        }
    }
    // The left half comes from the left end of the box, the right half from its right end.
    const auto rows = [&](const PixelImage& from, const Rect& part, std::int32_t y) {
        const std::int32_t half = side / 2;
        copy_part(out, {0, y}, from, {0, part.y, half, part.h});
        copy_part(out, {half, y}, from, {from.size.w - (side - half), part.y, side - half, part.h});
    };
    for (std::int32_t y = kPipe.h + kLine.h; y < side - kLower && middle.size.h > 0; ++y) {
        const std::int32_t from = y % middle.size.h;
        copy_part(out, {0, y}, middle, {0, from, kLeft, 1});
        copy_part(out, {side - kRight, y}, middle, {middle.size.w - kRight, from, kRight, 1});
    }
    rows(top, kPipe, 0);
    rows(top, kLine, kPipe.h);
    rows(low, {0, low.size.h - kLower, 0, kLower}, side - kLower);
    return out;
}

}  // namespace openmoo2::ui
