// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// What stands around a 640-column screen on a larger canvas.
#include "openmoo2/ui/frame_sides.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <utility>

#include "openmoo2/ui/tall_picture.hpp"
#include "openmoo2/ui/wide_lists.hpp"

namespace openmoo2::ui {

// How the background is painted and made larger.
FrameSides::FrameSides(Paint paint, Widen widen) : paint_(std::move(paint)), widen_(std::move(widen)) {}

// Makes the larger background when the size is a new one.
void FrameSides::fit(render::Size picture, FrameRows rows) const {
    rows_ = rows;
    if (picture == size_) {
        return;
    }
    size_ = picture;
    if (picture == kScreenSize) {
        large_ = {};
        return;
    }
    Surface bare;
    paint_(bare);
    large_ = widen_(bare.pixels(), picture);
}

// The part of the background that lies behind the screen.
void FrameSides::paint(Surface& surface) const {
    if (large_.width() == 0) {
        paint_(surface);
        return;
    }
    const std::int32_t last = std::min(surface.height(), rows_.height(size_.h));
    for (std::int32_t y = 0; y < last; ++y) {
        const auto from = std::as_const(large_)
                              .row(rows_.in_picture(y, size_.h))
                              .subspan(static_cast<std::size_t>(left()), static_cast<std::size_t>(kScreenSize.w));
        std::ranges::copy(from, surface.pixels().row(y).begin());
    }
}

// The background, then every row of the screen at its place.
void FrameSides::put_around(Surface& surface, const render::Framebuffer8& screen) const {
    if (large_.width() == 0) {
        return;
    }
    surface.pixels().blit(large_, {0, 0});
    for (std::int32_t y = 0; y < screen.height(); ++y) {
        std::ranges::copy(screen.row(y), surface.pixels().row(rows_.in_picture(y, size_.h)).begin() + left());
    }
}

// The original's pipe frame made wider by repeating parts of it.
render::Framebuffer8 make_wide_pipe_frame(const render::Framebuffer8& bare, std::int32_t width, PipeDevice device) {
    constexpr std::int32_t kGrid = 42;  // columns from one bright line of the grid to the next
    constexpr std::int32_t kGridLeft = 92, kGridRight = 546;
    const std::int32_t extra = width - kScreenSize.w;
    const std::int32_t half = extra / 2;
    const bool buttons = device == PipeDevice::buttons;
    const std::int32_t rail = buttons ? 441 : 443;  // the first row of the lower rails
    // The new columns at the left end with the line that comes before column 92, those at the right begin after 545.
    const std::int32_t phase = kGridLeft + (kGrid - half % kGrid) % kGrid;
    // From this row on the cables of the bottom device stand above the rails, from column 160 on. There the same grid
    // columns are taken from the one period left of them: the tile begins at `phase` and wraps back to the first line.
    constexpr std::int32_t kDeviceTop = 432;
    const std::int32_t first = std::min(half, kGridLeft + kGrid - phase);
    const ColumnInsert right{.at = kGridRight, .count = extra - half, .from = kGridRight - kGrid, .length = kGrid};
    const std::array<PictureBand, 4> bands{
        {{0,
          38,
          {{.at = 130, .count = half, .from = 99, .length = 31},
           {.at = 509, .count = extra - half, .from = 509, .length = 29}}},
         {38, kDeviceTop, {{.at = kGridLeft, .count = half, .from = phase, .length = kGrid}, right}},
         {kDeviceTop,
          rail,
          {{.at = kGridLeft, .count = first, .from = phase, .length = kGrid},
           {.at = kGridLeft, .count = half - first, .from = kGridLeft, .length = kGrid},
           right}},
         buttons ? PictureBand{rail,
                               kScreenSize.h,
                               {{.at = 71, .count = half, .from = 67, .length = 4},
                                {.at = 574, .count = extra - half, .from = 574, .length = 3}}}
                 : PictureBand{rail,
                               kScreenSize.h,
                               {{.at = 135, .count = half, .from = 118, .length = 17},
                                {.at = 490, .count = extra - half, .from = 490, .length = 16}}}}};
    return make_wide_picture(bare, bands, width);
}

// The side pipes by cuts between their rings; the grid by its period, whatever stands on it below moves down.
render::Framebuffer8 make_tall_pipe_frame(const render::Framebuffer8& wide, std::int32_t height, PipeDevice device) {
    const std::int32_t extra = height - wide.height();
    if (extra <= 0) {
        return wide;
    }
    constexpr std::int32_t kGrid = 42;                   // rows from one bright line of the grid to the next
    constexpr std::int32_t kPattern = 100;               // from this row on 42 rows with nothing but the grid
    constexpr std::int32_t kGridEnd = 380;               // above this row the picture stays as it is
    constexpr std::int32_t kPipe = 39, kPipeRight = 37;  // columns of the pipes at both sides
    const std::int32_t rail = device == PipeDevice::buttons ? 441 : 443;  // the first row of the lower rails
    const std::int32_t right = wide.width() - kPipeRight;
    const std::array<PictureZone, 3> zones{
        {{0, kPipe, {{.before = 250, .first = 227, .last = 250, .count = extra}}},
         {kPipe, right, {{.before = kGridEnd, .first = kGridEnd - kGrid, .last = kGridEnd, .count = extra}}},
         {right, wide.width(), {{.before = 236, .first = 198, .last = 236, .count = extra}}}}};
    render::Framebuffer8 out = make_tall_picture(wide, zones, height);
    const auto grid_row = [&](std::int32_t y) { return wide.row(kPattern + (y - kPattern) % kGrid); };
    for (std::int32_t y = kGridEnd; y < rail + extra; ++y) {
        const auto grid = grid_row(y);
        const auto to = out.row(y);
        // What stands on the grid (the corners' braces, the device's cables) differs from the grid of its old row.
        const std::int32_t old = y - extra;
        const bool below = old >= kGridEnd;
        const auto was = wide.row(below ? old : kGridEnd);
        const auto old_grid = grid_row(below ? old : kGridEnd);
        for (std::int32_t x = kPipe; x < right; ++x) {
            const auto at = static_cast<std::size_t>(x);
            if (!below || was[at] == old_grid[at]) {
                to[at] = grid[at];
            }
        }
    }
    return out;
}

render::Framebuffer8 make_large_pipe_frame(const render::Framebuffer8& bare, render::Size size, PipeDevice device) {
    return make_tall_pipe_frame(make_wide_pipe_frame(bare, size.w, device), size.h, device);
}

// Sides built from the screen's own frame picture.
FrameSides pipe_frame_sides(std::shared_ptr<const render::Sprite> frame, PipeDevice device,
                            std::shared_ptr<const render::Sprite> cover, render::Point cover_at) {
    return {[frame = std::move(frame), cover = std::move(cover), cover_at](Surface& s) {
                if (frame) {
                    s.draw(*frame, {0, 0});
                }
                if (cover) {
                    s.draw(*cover, cover_at);
                }
            },
            [device](const render::Framebuffer8& bare, render::Size size) {
                return make_large_pipe_frame(bare, size, device);
            }};
}

}  // namespace openmoo2::ui
