// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// What stands left and right of a 640-column screen on a wide canvas.
#include "openmoo2/ui/frame_sides.hpp"

#include <algorithm>
#include <array>
#include <utility>

#include "openmoo2/ui/wide_lists.hpp"

namespace openmoo2::ui {

// How the frame is painted and widened, and which places stay the screen's own.
FrameSides::FrameSides(Paint paint, Widen widen, std::vector<render::Rect> kept)
    : paint_(std::move(paint)), widen_(std::move(widen)), kept_(std::move(kept)) {}

// Fills the columns around, and the bare parts of the screen, from the widened frame.
void FrameSides::put_around(Surface& surface, std::int32_t left) const {
    if (surface.width() <= kScreenSize.w) {
        return;
    }
    if (bare_.width() == 0) {
        Surface s;
        paint_(s);
        bare_ = s.pixels();
    }
    if (wide_.width() != surface.width()) {
        wide_ = widen_(bare_, surface.width());
    }
    const auto own = [&](std::int32_t x, std::int32_t y) {
        return std::ranges::any_of(kept_, [&](const render::Rect& r) { return r.contains({x, y}); });
    };
    for (std::int32_t y = 0; y < kScreenSize.h; ++y) {
        const auto to = surface.pixels().row(y);
        const auto wide = std::as_const(wide_).row(y);
        const auto bare = std::as_const(bare_).row(y);
        for (std::int32_t column = 0; column < surface.width(); ++column) {
            const auto at = static_cast<std::size_t>(column);
            const std::int32_t x = column - left;
            if (x < 0 || x >= kScreenSize.w || (to[at] == bare[static_cast<std::size_t>(x)] && !own(x, y))) {
                to[at] = wide[at];
            }
        }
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
            [device](const render::Framebuffer8& bare, std::int32_t width) {
                return make_wide_pipe_frame(bare, width, device);
            }};
}

}  // namespace openmoo2::ui
