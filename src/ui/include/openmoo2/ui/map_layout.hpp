// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The galaxy map on a canvas larger than 640x480 (issues #164 and #503, docs/design/widescreen.md and
// docs/design/tall-screens.md): where the parts of the original's screen go and how its frame picture is continued. The
// picture is cut at plain places and the gaps are filled with columns or rows from beside the cut, so no ornament is
// stretched. At 640x480 everything is the original's.
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

#include "openmoo2/render/framebuffer.hpp"
#include "openmoo2/render/geometry.hpp"
#include "openmoo2/render/sprite.hpp"
#include "openmoo2/ui/map_bar.hpp"
#include "openmoo2/ui/tall_picture.hpp"

namespace openmoo2::ui {

// The largest canvas of the map and what lies on it: any window, the number only bounds the memory.
inline constexpr render::Size kMapLargestCanvas{4096, 4096};

// Places of the galaxy map screen on a canvas of any size.
struct MapLayout {
    std::int32_t width = 640;   // canvas columns, even, at least 640
    std::int32_t height = 480;  // canvas rows, at least 480
    bool long_bar = false;      // the bar has DESIGN and CODEX, too (#1892, map_bar.hpp); the original's has not

    // The layout of a canvas (an odd width and too small values are corrected); for_width: with 480 rows.
    [[nodiscard]] static MapLayout for_canvas(render::Size canvas) noexcept;
    [[nodiscard]] static MapLayout for_width(std::int32_t canvas_width) noexcept {
        return for_canvas({canvas_width, 480});
    }

    [[nodiscard]] std::int32_t extra() const noexcept { return width - 640; }
    [[nodiscard]] std::int32_t extra_rows() const noexcept { return height - 480; }
    [[nodiscard]] bool original() const noexcept { return extra() == 0 && extra_rows() == 0; }
    // The map window inside the frame, inclusive.
    [[nodiscard]] render::ClipRect area() const noexcept { return {22, 22, 527 + extra(), 421 + extra_rows()}; }
    // How far the original's pixel (x, y) moved to the right.
    [[nodiscard]] std::int32_t shift(render::Point at) const noexcept;
    // Where the original's pixel is now, both ways.
    [[nodiscard]] render::Point moved(render::Point at) const noexcept;
    // Where a rectangle of the original's screen is now: a button of the bar also becomes wider, parts of the right
    // panel only move.
    [[nodiscard]] render::Rect place(render::Rect original) const noexcept;
    // The field of a new button of the bar; an empty one without them.
    [[nodiscard]] render::Rect bar_button(BarButton button) const noexcept;
    // Button `k` of the bar from the left (0..5, on a long bar 0..7) as it is painted: a slanted plate with
    // round upper corners between its joints, every dot of it 1. Null for a button that is not there.
    struct BarShape {
        render::Rect area{};
        std::shared_ptr<const render::Sprite> plate{};

        // The moving face inside this outline, from the two pictures in canvas coordinates. Some presses move
        // only the letters on a recessed plate. Zero means dark, 1..3 the steps of the soft edge.
        [[nodiscard]] BarShape moving_face(const render::Framebuffer8& frame, const render::Sprite& pressed,
                                           render::Point at, bool letters = false) const;
    };
    [[nodiscard]] BarShape bar_shape(std::size_t k) const;
    // For canvas row `y` the original's column every canvas column shows, -1 = nothing (the map window). The rows of a
    // long bar are not made of columns alone (BarParts::bar). `pressed`: the button of the bar (0..5) that is down in
    // the picture; its lettering stands lower.
    [[nodiscard]] std::vector<std::int32_t> columns(std::int32_t y,
                                                    std::optional<std::size_t> pressed = std::nullopt) const;
    // Where the new rows come in, by columns of the widened frame picture.
    [[nodiscard]] std::vector<PictureZone> zones() const;
    friend bool operator==(const MapLayout&, const MapLayout&) = default;
};

// The frame picture continued to the layout's size, with the pixels that stay transparent marked.
struct WideFrame {
    render::Framebuffer8 pixels;
    std::vector<std::uint8_t> opaque;  // one byte per pixel, row-major
};
[[nodiscard]] WideFrame make_wide_frame(const render::Sprite& frame, const MapLayout& layout);
// The same with a long bar in it (BarParts::bar).
[[nodiscard]] WideFrame make_wide_frame(const render::Sprite& frame, const MapLayout& layout, const PixelImage& bar);
// The half of a long bar with a button that is down, as a picture to be drawn at (0, 0) like that of make_wide_part.
[[nodiscard]] render::Sprite make_bar_part(const PixelImage& bar, const MapLayout& layout, bool right_half);
// A picture that covers a part of the frame with its corner at `corner` (a pressed button), widened as the frame is
// there: a picture of the whole canvas, to be drawn at (0, 0). `field`: the original's field of the button that is
// down in it; its word has sunk and is cut elsewhere than those of its neighbours.
[[nodiscard]] render::Sprite make_wide_part(const render::Sprite& part, const MapLayout& layout, render::Point corner,
                                            render::Rect field = {});
void draw_wide_frame(render::Framebuffer8& fb, const WideFrame& frame) noexcept;

// How far the 640x480 frame of a popup that belongs to the map point `star` moves from the centred position
// (Screen::set_frame_shift), so that its box comes to lie beside the star instead of over it, and on a taller canvas
// above or below it.
[[nodiscard]] render::Point map_frame_shift(render::Size canvas, render::Point star) noexcept;
// On which side of its star or fleet such a box stands.
struct MapBoxSide {
    bool right = false, below = false;
    bool operator==(const MapBoxSide&) const = default;
};
// The same for a box that is to stand on this side, as far as the canvas has the room.
[[nodiscard]] render::Point map_frame_shift(render::Size canvas, render::Point star, MapBoxSide side) noexcept;

}  // namespace openmoo2::ui
