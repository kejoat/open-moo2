// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Screens of 640x480 whose background goes on at both sides of a wider canvas (issue #164, docs/design/widescreen.md
// "The screens of a new game") and above and below on a taller one (issue #438, docs/design/tall-screens.md). The
// screen is drawn at its usual coordinates, on the part of the larger background that lies behind it (paint()); its
// rows then go where Screen::frame_rows() says. So clicks, hover, help and texts need no second set of places.
#include <cstdint>
#include <functional>
#include <memory>

#include "openmoo2/render/framebuffer.hpp"
#include "openmoo2/render/geometry.hpp"
#include "openmoo2/render/scaling.hpp"
#include "openmoo2/render/sprite.hpp"
#include "openmoo2/ui/frame_rows.hpp"
#include "openmoo2/ui/surface.hpp"

namespace openmoo2::ui {

// What a screen puts around itself on a larger canvas.
class FrameSides {
public:
    using Paint = std::function<void(Surface&)>;  // the bare background of the screen, at 640x480
    // The same for a larger picture.
    using Widen = std::function<render::Framebuffer8(const render::Framebuffer8& bare, render::Size size)>;
    // Nothing is drawn before it is needed.
    FrameSides(Paint paint, Widen widen);

    // By the screen stack before the screen draws: the size of the picture and where the screen's rows go in it.
    void fit(render::Size picture, FrameRows rows) const;
    // The background is another one now.
    void forget() {
        size_ = kScreenSize;
        large_ = {};
    }
    // The screen's background, for its own draw().
    void paint(Surface& surface) const;
    // Fills `surface`, which has the size given to fit(): the larger background and on it the finished screen.
    void put_around(Surface& surface, const render::Framebuffer8& screen) const;

private:
    // The first column of the screen in the picture.
    [[nodiscard]] std::int32_t left() const noexcept { return (size_.w - kScreenSize.w) / 2; }

    Paint paint_;
    Widen widen_;
    mutable render::Size size_ = kScreenSize;
    mutable FrameRows rows_{};
    mutable render::Framebuffer8 large_;  // the background of the whole picture; empty at 640x480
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
// The same frame with more rows, made from the wide one: both side pipes go on with their own ribs, the grid with its
// own lines down to what stands on the lower rail.
[[nodiscard]] render::Framebuffer8 make_tall_pipe_frame(const render::Framebuffer8& wide, std::int32_t height,
                                                        PipeDevice device = PipeDevice::plain);
[[nodiscard]] render::Framebuffer8 make_large_pipe_frame(const render::Framebuffer8& bare, render::Size size,
                                                         PipeDevice device = PipeDevice::plain);
// The screens with a name plate over the upper rail (rows 0..45) and buttons on the lower one (from row 441 on).
inline constexpr FrameRows kNamePlateRows{.top = 46, .bottom = 440};
// The largest canvas of the screens on this frame: it takes any number of rows.
inline constexpr render::Size kPipeFrameCanvas{render::kMaxWideWidth, 1 << 14};
// The sides of a screen on that frame; `frame` is drawn first, `cover` (may be null) over it at `cover_at`.
[[nodiscard]] FrameSides pipe_frame_sides(std::shared_ptr<const render::Sprite> frame,
                                          PipeDevice device = PipeDevice::plain,
                                          std::shared_ptr<const render::Sprite> cover = nullptr,
                                          render::Point cover_at = {});

}  // namespace openmoo2::ui
