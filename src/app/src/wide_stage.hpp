// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Widescreen presentation (issue #164, docs/design/widescreen.md): which scaling a run uses, and the finished picture
// of the window: the screen in the middle, the star field around it, the mouse pointer on top.
#include <cstdint>
#include <optional>

#include "openmoo2/app/options.hpp"
#include "openmoo2/core/comfort_settings.hpp"
#include "openmoo2/formats/palette_entry.hpp"
#include "openmoo2/render/framebuffer.hpp"
#include "openmoo2/render/scaling.hpp"
#include "openmoo2/ui/backdrop.hpp"
#include "openmoo2/ui/surface.hpp"

namespace openmoo2::app {

// True when the run follows the widescreen setting or --canvas-width. Runs with scripted input or screenshots keep the
// original's 640x480 unless --canvas-width asks for more, so their coordinates never depend on a window or a setting.
[[nodiscard]] bool uses_wide_stage(const Options& options, Widescreen setting) noexcept;

// The scaling of the run with the current setting; `fills_height`: the visible screen asks for the whole height of the
// window (ui::Screen::fills_height).
[[nodiscard]] render::ScalingSettings run_scaling(const Options& options, Widescreen setting,
                                                  bool fills_height = false) noexcept;

// The largest picture a wide screen gets in a window with this presentation. More than 480 rows only with
// --canvas-height or --canvas-width window until every screen can fill them (docs/design/tall-screens.md).
[[nodiscard]] render::Size wide_canvas(const Options& options, Widescreen setting,
                                       const render::Presentation& presentation) noexcept;

// Top-left corner of a picture in the middle of a stage, or with `at_top` at its upper edge
// (ui::Screen::side_picture_at_top).
[[nodiscard]] render::Point picture_origin(render::Size stage, render::Size picture, bool at_top = false) noexcept;

// Brightness in percent of a mirrored painting `distance` pixels away from the painting (1 = beside it): it begins in
// full light, so the edge between the two is not seen, and is dark before the figures in the painting's middle come
// back.
[[nodiscard]] std::int32_t mirror_brightness(std::int32_t distance) noexcept;

// Puts together the picture of a widescreen window.
class WideStage {
public:
    struct Pointer {
        const formats::PaletteEntry* images = nullptr;
        int number = 0;
        render::Point at{};  // stage pixel
    };
    // `fade_level` 0..10 as ScreenStack::fade_level(); `backdrop` null = black around the screen. With `side` (the bare
    // painting of a scene, as large as the surface) its mirror image takes the place of the backdrop. `at_top` as in
    // picture_origin().
    [[nodiscard]] const render::Rgba32Image& compose(const ui::Surface& surface, render::Size stage,
                                                     ui::Backdrop* backdrop, std::int32_t fade_level,
                                                     const std::optional<Pointer>& pointer,
                                                     const render::Framebuffer8* side = nullptr, bool at_top = false);

private:
    render::Framebuffer8 canvas_;
    render::Rgba32Image picture_;
};

}  // namespace openmoo2::app
