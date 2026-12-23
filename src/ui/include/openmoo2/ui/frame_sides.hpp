// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Screens of 640x480 whose background goes on at both sides of a wider canvas (issue #164, docs/design/widescreen.md
// "The screens of a new game"). The screen is drawn at its usual coordinates into the 640x480 frame in the middle;
// afterwards every pixel that shows the bare background is replaced by the wide one, and what the screen has drawn over
// it stays. So clicks, hover, help and texts need no second set of places, and the frame's ends can move outwards.
#include <cstdint>
#include <functional>
#include <memory>
#include <vector>

#include "openmoo2/render/framebuffer.hpp"
#include "openmoo2/render/geometry.hpp"
#include "openmoo2/render/sprite.hpp"
#include "openmoo2/ui/surface.hpp"

namespace openmoo2::ui {

// What a screen puts left and right of itself on a wide canvas.
class FrameSides {
public:
    using Paint = std::function<void(Surface&)>;  // the bare background of the screen, at 640x480
    using Widen = std::function<render::Framebuffer8(const render::Framebuffer8& bare, std::int32_t width)>;
    // `kept`: places of the screen (640x480) that are its own in every pixel. Nothing is drawn before it is needed.
    FrameSides(Paint paint, Widen widen, std::vector<render::Rect> kept = {});

    // `surface` is wider than 640 columns and holds the finished screen from column `left` on.
    void put_around(Surface& surface, std::int32_t left) const;

private:
    Paint paint_;
    Widen widen_;
    std::vector<render::Rect> kept_;
    mutable render::Framebuffer8 bare_;
    mutable render::Framebuffer8 wide_;
};

// The frame of pipes round the green grid (the screens of a new game, the multi-player screens, the Rules window) for
// `width` columns. Its corners stand at the edges of the canvas, the device at the bottom in the middle; the rails
// between them go on with their own ribs and the grid with its own lines. Columns 130..508 above, 92..545 in the field
// and the device with its cables below keep their places relative to the middle.
enum class PipeDevice : std::uint8_t {
    plain,
    buttons  // the custom race screen: two buttons beside the device stay there too
};
[[nodiscard]] render::Framebuffer8 make_wide_pipe_frame(const render::Framebuffer8& bare, std::int32_t width,
                                                        PipeDevice device = PipeDevice::plain);
// The sides of a screen on that frame; `frame` is drawn first, `cover` (may be null) over it at `cover_at`.
[[nodiscard]] FrameSides pipe_frame_sides(std::shared_ptr<const render::Sprite> frame,
                                          PipeDevice device = PipeDevice::plain,
                                          std::shared_ptr<const render::Sprite> cover = nullptr,
                                          render::Point cover_at = {});

}  // namespace openmoo2::ui
