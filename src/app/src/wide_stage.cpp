// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "wide_stage.hpp"

#include <algorithm>

#include "openmoo2/app/app.hpp"
#include "openmoo2/ui/pointer.hpp"

namespace openmoo2::app {
namespace {

// The pointer pictures are indexed; their pixels are found by drawing them on an empty (index 0) patch.
void draw_pointer_rgba(render::Rgba32Image& picture, const WideStage::Pointer& pointer,
                       const formats::Palette& palette) {
    constexpr auto kSide = static_cast<std::int32_t>(formats::kCursorSize);
    render::Framebuffer8 patch({kSide, kSide}, 0);
    ui::draw_pointer(patch, *pointer.images, pointer.number, {0, 0});
    for (std::int32_t y = 0; y < kSide; ++y) {
        for (std::int32_t x = 0; x < kSide; ++x) {
            const std::uint8_t index = patch.at({x, y});
            const render::Point to{pointer.at.x + x, pointer.at.y + y};
            if (index == 0 || to.x < 0 || to.y < 0 || to.x >= picture.size.w || to.y >= picture.size.h) {
                continue;
            }
            const std::size_t at =
                static_cast<std::size_t>(to.y) * picture.pitch() + static_cast<std::size_t>(to.x) * 4;
            picture.bytes[at] = palette.colors[index].r;
            picture.bytes[at + 1] = palette.colors[index].g;
            picture.bytes[at + 2] = palette.colors[index].b;
        }
    }
}

constexpr std::int32_t kMirrorReach = 240;  // the mirror image is black from here on

// Everything outside of `hole` shows the mirror image of `side`, which stands in the hole.
void draw_mirror(render::Rgba32Image& picture, const render::Framebuffer8& side, const formats::Palette& palette,
                 render::Rect hole) {
    const auto mirrored = [](std::int32_t v, std::int32_t size) {  // the axis is the outer edge of the last pixel
        return v < 0 ? -1 - v : (v >= size ? 2 * size - 1 - v : v);
    };
    const auto away = [](std::int32_t v, std::int32_t size) { return std::max({-v, v - size + 1, 0}); };
    std::size_t at = 0;
    for (std::int32_t y = 0; y < picture.size.h; ++y) {
        for (std::int32_t x = 0; x < picture.size.w; ++x, at += 4) {
            const render::Point p{x - hole.x, y - hole.y};
            const std::int32_t distance = std::max(away(p.x, hole.w), away(p.y, hole.h));
            if (distance == 0) {
                continue;
            }
            const std::int32_t percent = mirror_brightness(distance);
            formats::Rgb c{};
            if (percent > 0) {
                c = palette.colors[side.at({mirrored(p.x, hole.w), mirrored(p.y, hole.h)})];
            }
            picture.bytes[at] = static_cast<std::uint8_t>(c.r * percent / 100);
            picture.bytes[at + 1] = static_cast<std::uint8_t>(c.g * percent / 100);
            picture.bytes[at + 2] = static_cast<std::uint8_t>(c.b * percent / 100);
        }
    }
}

}  // namespace

// Brightness in percent of the mirror image at this distance from the picture.
std::int32_t mirror_brightness(std::int32_t distance) noexcept {
    return std::clamp(100 * (kMirrorReach + 1 - distance) / kMirrorReach, 0, 100);
}

// Whether this run draws a widescreen stage: never in Classic, and in scripted runs only with a given width.
bool uses_wide_stage(const Options& options, Widescreen setting) noexcept {
    if (options.presentation == Presentation::classic) {
        return false;
    }
    if (options.canvas_width > 0) {
        return true;
    }
    const bool scripted =
        options.headless || !options.snap.empty() || !options.snap_at.empty() || !options.input_script.empty();
    return setting != Widescreen::off && (options.canvas_from_window || !scripted);
}

// How the canvas is scaled into the window.
render::ScalingSettings run_scaling(const Options& options, Widescreen setting, bool fills_height) noexcept {
    render::ScalingSettings s = scaling_for(options.presentation);
    if (!uses_wide_stage(options, setting)) {
        s.mode = render::AspectMode::fixed;  // 640x480 as large as whole pixels allow, as in Classic
        return s;
    }
    if (options.canvas_width > 0) {
        s.mode = render::AspectMode::fixed;
        s.fixed_size = {options.canvas_width, std::max(options.canvas_height, render::kClassicSize.h)};
        return s;
    }
    s.mode = render::AspectMode::wide;
    s.fill = setting == Widescreen::fill || fills_height;
    return s;
}

// The canvas of the wide screens; Classic and a run without the setting keep the original's.
render::Size wide_canvas(const Options& options, Widescreen setting,
                         const render::Presentation& presentation) noexcept {
    if (!uses_wide_stage(options, setting)) {
        return render::kClassicSize;
    }
    if (options.canvas_width > 0) {
        return presentation.logical;  // as asked for
    }
    return {
        render::widescreen_canvas_width(presentation.logical),
        options.canvas_from_window ? render::widescreen_canvas_height(presentation.logical) : render::kClassicSize.h};
}

// Where the picture of the screens stands on the stage.
render::Point picture_origin(render::Size stage, render::Size picture, bool at_top) noexcept {
    return {(stage.w - picture.w) / 2, at_top ? 0 : (stage.h - picture.h) / 2};
}

// Builds the stage: the picture, what is around it, and the pointer on top.
const render::Rgba32Image& WideStage::compose(const ui::Surface& surface, render::Size stage, ui::Backdrop* backdrop,
                                              std::int32_t fade_level, const std::optional<Pointer>& pointer,
                                              const render::Framebuffer8* side, bool at_top) {
    const render::Point at = picture_origin(stage, surface.pixels().size(), at_top);
    const render::Rect hole{at.x, at.y, surface.width(), surface.height()};
    const formats::Palette palette = surface.rgb_palette(fade_level);
    if (canvas_.size() != stage) {
        canvas_.resize(stage);
    }
    canvas_.blit(surface.pixels(), at);
    render::to_rgba32(canvas_, palette, picture_);
    if (stage != surface.pixels().size()) {
        if (side != nullptr && side->width() == hole.w && side->height() == hole.h) {
            draw_mirror(picture_, *side, palette, hole);  // the palette holds the fade already
        } else {
            static const render::Rgba32Image kNone{};
            const render::Rgba32Image& around = backdrop != nullptr ? backdrop->picture(stage, hole) : kNone;
            if (around.size == stage) {
                render::draw_surround(picture_, around, hole, fade_level);
            } else {
                render::draw_surround(picture_, picture_, hole, 0);  // black
            }
        }
    }
    if (pointer && pointer->images != nullptr) {
        draw_pointer_rgba(picture_, *pointer, palette);
    }
    return picture_;
}

}  // namespace openmoo2::app
