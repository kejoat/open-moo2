// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The galaxy map on a canvas wider than 640 columns (issue #164, docs/design/widescreen.md): where the parts of the
// original's screen go and how its frame picture is continued. The picture is cut at plain places and the gaps are
// filled with columns from beside the cut, so no ornament is stretched. At 640 columns everything is the original's.
#include <cstdint>
#include <memory>
#include <vector>

#include "openmoo2/render/framebuffer.hpp"
#include "openmoo2/render/geometry.hpp"
#include "openmoo2/render/sprite.hpp"

namespace openmoo2::ui {

// Places of the galaxy map screen on a canvas of any width.
struct MapLayout {
    std::int32_t width = 640;  // canvas columns, even, at least 640

    // The layout of a canvas of `canvas_width` columns (odd or too small values are corrected).
    [[nodiscard]] static MapLayout for_width(std::int32_t canvas_width) noexcept;

    [[nodiscard]] std::int32_t extra() const noexcept { return width - 640; }
    // The map window inside the frame, inclusive.
    [[nodiscard]] render::ClipRect area() const noexcept { return {22, 22, 527 + extra(), 421}; }
    // How far the original's pixel (x, y) moved to the right.
    [[nodiscard]] std::int32_t shift(render::Point at) const noexcept;
    // Where a rectangle of the original's screen is now: a button of the bar also becomes wider, parts of the right
    // panel only move.
    [[nodiscard]] render::Rect place(render::Rect original) const noexcept;
    // For canvas row `y` the original's column every canvas column shows, -1 = nothing (the map window).
    [[nodiscard]] std::vector<std::int32_t> columns(std::int32_t y) const;
};

// The frame picture continued to the layout's width, with the pixels that stay transparent marked.
struct WideFrame {
    std::int32_t width = 0;
    render::Framebuffer8 pixels;
    std::vector<std::uint8_t> opaque;  // one byte per pixel, row-major
};
[[nodiscard]] WideFrame make_wide_frame(const render::Sprite& frame, const MapLayout& layout,
                                        render::Point corner = {});
// A picture that covers a part of the frame with its corner at `corner` (a pressed button), widened as the frame is
// there: a picture of the whole canvas, to be drawn at (0, 0).
[[nodiscard]] render::Sprite make_wide_part(const render::Sprite& part, const MapLayout& layout, render::Point corner);
void draw_wide_frame(render::Framebuffer8& fb, const WideFrame& frame) noexcept;

// How far the 640 column frame of a popup that belongs to the map column `star_x` moves from the centred position
// (Screen::set_frame_shift), so that its box comes to lie beside the star instead of over it.
[[nodiscard]] std::int32_t map_frame_shift(std::int32_t canvas_width, std::int32_t star_x) noexcept;

}  // namespace openmoo2::ui
