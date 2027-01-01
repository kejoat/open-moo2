// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Widescreen presentation (issue #164, docs/design/widescreen.md): which scaling a run uses, and the finished picture
// of the window: the screen in the middle, the star field around it, the mouse pointer on top.
#include <cstdint>
#include <functional>
#include <optional>

#include "openmoo2/app/options.hpp"
#include "openmoo2/core/comfort_settings.hpp"
#include "openmoo2/formats/palette_entry.hpp"
#include "openmoo2/render/framebuffer.hpp"
#include "openmoo2/render/scaling.hpp"
#include "openmoo2/ui/backdrop.hpp"
#include "openmoo2/ui/screen.hpp"
#include "openmoo2/ui/surface.hpp"

namespace openmoo2::ui {
class ModPanels;
class ScreenStack;
}  // namespace openmoo2::ui

namespace openmoo2::app {

// True when the run follows the widescreen setting or --canvas-width. Runs with scripted input or screenshots keep the
// original's 640x480 unless --canvas-width asks for more, so their coordinates never depend on a window or a setting.
[[nodiscard]] bool uses_wide_stage(const Options& options, Widescreen setting) noexcept;

// The scaling of the run with the current setting; `fills_height`: the visible screen asks for the whole height of the
// window (ui::Screen::fills_height). `picture_size`: the step of picture_step(); it counts with Widescreen::crisp and
// Widescreen::fill (#1117) and not for screens that fill the height.
[[nodiscard]] render::ScalingSettings run_scaling(const Options& options, Widescreen setting, bool fills_height = false,
                                                  int picture_size = 0) noexcept;

// The size of the picture for one screen (#454): from the automatic one (0) down to `chosen`, the step the player chose
// (ComfortSettings::picture_size), as long as every step shows more of the screen than the one before. `area`: what the
// picture is laid out for. `shows_more(canvas, than, than_automatic)`: the screen's answer
// (ui::ScreenStack::shows_more).
using ShowsMore = std::function<bool(render::Size canvas, render::Size than, bool than_automatic)>;
[[nodiscard]] int picture_step(render::Size area, const Options& options, Widescreen setting, int chosen,
                               const ShowsMore& shows_more);

// The step for a screen with a size of its own (ui::Screen::own_size, #1726), and whether the window has a larger and a
// finer one. Without a size chosen by the player (`chosen` 0) it begins with the largest whole step that gives such a
// canvas; in a window that is too small for it with the automatic size.
struct OwnStep {
    int step = 0;  // 0 = the automatic size
    bool larger = false;
    bool finer = false;
    int steps = 0;  // of those asked for (ui::OwnSize::finer): so many the window has
    friend bool operator==(const OwnStep&, const OwnStep&) = default;
};
[[nodiscard]] OwnStep own_step(render::Size area, const Options& options, Widescreen setting, int chosen,
                               const ui::OwnSize& wanted);

// The largest picture a wide screen gets in a window with this presentation, columns and rows
// (docs/design/widescreen.md, tall-screens.md): how much of it a screen uses says ui::Screen::largest_canvas. The
// automatic scale ends at render::kMaxWideWidth columns, a step chosen by the player gives all of them.
[[nodiscard]] render::Size wide_canvas(const Options& options, Widescreen setting,
                                       const render::Presentation& presentation) noexcept;

// How many dots of the picture a dot of a box over it takes (ui::BoxScale): boxes keep the automatic size, as far as
// that is a whole multiple of the size the player has chosen, and are never larger. `area`: what the picture is laid
// out for.
[[nodiscard]] std::int32_t box_factor(render::Size area, const Options& options, Widescreen setting,
                                      int picture_size) noexcept;

// Whether a painted scene (ui::Screen::fills_height) can have another scale than the screen beside it, which may be
// shown at `picture_size`, the size the player chose: then a hard cut between them gets a fade-out.
[[nodiscard]] bool scene_changes_scale(render::Size area, const Options& options, Widescreen setting,
                                       int picture_size) noexcept;

// Tells the screen on top where the pointer is when the picture has got another size under a hand that rests (#454).
// During a fade the screen stack passes nothing on, so the news waits for its end.
class PointerNews {
public:
    // `window`: the window itself has changed, so the place is a guess until the pointer moves.
    void size_changed(bool window = false) noexcept {
        wanted_ = true;
        guess_ = guess_ || window;
    }
    // Every frame, with the pointer's place in the picture as it is now. True: the screen has heard of it. A guess, or
    // the last place of a pointer `outside` the window, scrolls nothing (ui::Screen::pointer_left).
    bool tell(ui::ScreenStack& stack, render::Point at, bool outside = false);

private:
    bool wanted_ = false;
    bool guess_ = false;
};

// Whether the screens have to hear where a resting pointer is after another layout: with a size of the picture the
// player has chosen, and in another window with a wide picture (#1556). Classic and "Widescreen: Off" wait for a move.
[[nodiscard]] bool pointer_has_moved(const render::Presentation& before, const render::Presentation& now,
                                     bool other_window, bool wide) noexcept;

// Top-left corner of a picture in the middle of a stage, or of what the panels of mods leave of it: they have the first
// `strip` columns (ui::ModPanels).
[[nodiscard]] render::Point picture_origin(render::Size stage, render::Size picture, std::int32_t strip = 0) noexcept;

// Puts together the picture of a widescreen window.
class WideStage {
public:
    struct Pointer {
        const formats::PaletteEntry* images = nullptr;
        int number = 0;
        render::Point at{};       // stage pixel
        std::int32_t factor = 1;  // stage pixels per pixel of the pointer: it has the dots of the boxes (#454)
        int percent = 100;        // the size the player has chosen (#2425)
        std::int32_t hot = 0;     // the point that clicks (ui::Screen::pointer_hot)
    };
    // `fade_level` 0..10 as ScreenStack::fade_level(); `backdrop` null = black around the screen; `framed`: the screen
    // is a painted scene and stands in a frame (ui::Screen::framed). `panels`: beside the screen, null = none.
    [[nodiscard]] const render::Rgba32Image& compose(const ui::Surface& surface, render::Size stage,
                                                     ui::Backdrop* backdrop, std::int32_t fade_level,
                                                     const std::optional<Pointer>& pointer, bool framed = false,
                                                     ui::ModPanels* panels = nullptr);

private:
    render::Framebuffer8 canvas_;
    render::Rgba32Image picture_;
};

}  // namespace openmoo2::app
