// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "wide_stage.hpp"

#include <algorithm>
#include <cstddef>
#include <utility>
#include <vector>

#include "openmoo2/app/app.hpp"
#include "openmoo2/ui/mod_panels.hpp"
#include "openmoo2/ui/pointer.hpp"
#include "openmoo2/ui/screen_stack.hpp"
#include "sharp_layer.hpp"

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
            for (std::int32_t n = 0; index != 0 && n < pointer.factor * pointer.factor; ++n) {
                const render::Point to{pointer.at.x + x * pointer.factor + n % pointer.factor,
                                       pointer.at.y + y * pointer.factor + n / pointer.factor};
                if (to.x < 0 || to.y < 0 || to.x >= picture.size.w || to.y >= picture.size.h) {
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
}

}  // namespace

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
render::ScalingSettings run_scaling(const Options& options, Widescreen setting, bool fills_height,
                                    int picture_size) noexcept {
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
    s.zoom = fills_height ? 0 : picture_size;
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
    if (presentation.chosen) {
        return presentation.logical;  // even, and never below 640x480 (render::picture_steps)
    }
    return {render::widescreen_canvas_width(presentation.logical),
            render::widescreen_canvas_height(presentation.logical)};
}

int picture_step(render::Size area, const Options& options, Widescreen setting, int chosen,
                 const ShowsMore& shows_more) {
    if (chosen <= 0) {
        return 0;
    }
    const auto at = [&](int step) {
        return render::compute_presentation(area, run_scaling(options, setting, false, step));
    };
    const render::Presentation wanted = at(chosen);
    if (!wanted.chosen) {
        return 0;
    }
    int out = 0;
    render::Size than = wide_canvas(options, setting, at(0));
    for (int step = render::picture_steps(area).largest; step >= wanted.scale; --step) {
        const render::Presentation p = at(step);
        if (!p.chosen) {
            continue;  // that is the automatic size
        }
        if (!shows_more(p.logical, than, out == 0)) {
            break;
        }
        out = step;
        than = p.logical;
    }
    return out;
}

OwnStep own_step(render::Size area, const Options& options, Widescreen setting, int chosen, const ui::OwnSize& wanted) {
    if (!uses_wide_stage(options, setting) || options.canvas_width > 0) {
        return {};
    }
    const auto at = [&](int step) {
        return render::compute_presentation(area, run_scaling(options, setting, false, step));
    };
    // All sizes of this window, the largest dots first; "fill" is no whole step and comes before them all.
    std::vector<int> sizes;
    if (at(0).scale == 0) {
        sizes.push_back(0);
    }
    const render::PictureSteps steps = render::picture_steps(area);
    for (int step = steps.largest; step >= steps.smallest && step > 0; --step) {
        sizes.push_back(step);
    }
    if (sizes.empty()) {
        return {};
    }
    const auto fits = [&](int step) {
        const render::Size canvas = at(step).logical;
        return step > 0 && (chosen > 0 ? step <= chosen : canvas.w >= wanted.least.w && canvas.h >= wanted.least.h);
    };
    const auto found = std::ranges::find_if(sizes, fits);
    // Too small for it: as large as everything else. Finer than there is: the finest.
    const std::ptrdiff_t first = found != sizes.end() ? found - sizes.begin() : chosen > 0 ? std::ssize(sizes) - 1 : 0;
    const std::ptrdiff_t place = std::clamp<std::ptrdiff_t>(first + wanted.finer, 0, std::ssize(sizes) - 1);
    return {sizes[static_cast<std::size_t>(place)], place > 0, place + 1 < std::ssize(sizes),
            static_cast<int>(place - first)};
}

std::int32_t box_factor(render::Size area, const Options& options, Widescreen setting, int picture_size) noexcept {
    const auto scale = [&](int size) {
        return render::compute_presentation(area, run_scaling(options, setting, false, size)).scale;
    };
    const std::int32_t shown = scale(picture_size);
    // "Fill" is softened and has no whole step of its own: the largest one of the window stands for it (#1117).
    const std::int32_t whole = scale(0);
    const std::int32_t today = whole == 0 && setting == Widescreen::fill ? render::picture_steps(area).largest : whole;
    return shown > 0 ? std::max(today / shown, 1) : 1;
}

bool scene_changes_scale(render::Size area, const Options& options, Widescreen setting, int picture_size) noexcept {
    return uses_wide_stage(options, setting) &&
           render::compute_presentation(area, run_scaling(options, setting, true)) !=
               render::compute_presentation(area, run_scaling(options, setting, false, picture_size));
}

bool pointer_has_moved(const render::Presentation& before, const render::Presentation& now, bool other_window,
                       bool wide) noexcept {
    return now != before && (before.chosen || now.chosen || (other_window && wide));
}

bool PointerNews::tell(ui::ScreenStack& stack, render::Point at, bool outside) {
    if (!wanted_ || stack.fading()) {
        return false;
    }
    wanted_ = false;
    ui::InputEvent moved;
    moved.type = ui::InputEvent::Type::mouse_move;
    moved.pos = at;
    moved.rests = true;
    stack.handle(moved);
    if (std::exchange(guess_, false) || outside) {
        stack.pointer_left();
    }
    return true;
}

// Where the picture of the screens stands on the stage.
render::Point picture_origin(render::Size stage, render::Size picture, std::int32_t strip) noexcept {
    return {strip + (stage.w - strip - picture.w) / 2, (stage.h - picture.h) / 2};
}

// Builds the stage: the picture, what is around it, and the pointer on top.
const render::Rgba32Image& WideStage::compose(const ui::Surface& surface, render::Size stage, ui::Backdrop* backdrop,
                                              std::int32_t fade_level, const std::optional<Pointer>& pointer,
                                              bool framed, ui::ModPanels* panels) {
    const render::Point at = picture_origin(stage, surface.pixels().size(), panels != nullptr ? panels->strip() : 0);
    const render::Rect hole{at.x, at.y, surface.width(), surface.height()};
    const formats::Palette palette = surface.rgb_palette(fade_level);
    if (canvas_.size() != stage) {
        canvas_.resize(stage);
    }
    canvas_.blit(surface.pixels(), at);
    render::to_rgba32(canvas_, palette, picture_);
    if (stage != surface.pixels().size()) {
        static const render::Rgba32Image kNone{};
        const render::Rgba32Image& around = backdrop != nullptr ? backdrop->picture(stage, hole, framed) : kNone;
        if (around.size == stage) {
            render::draw_surround(picture_, around, hole, fade_level);
        } else {
            render::draw_surround(picture_, picture_, hole, 0);  // black
        }
    }
    if (panels != nullptr) {
        panels->draw_strip(picture_, fade_level);
    }
    if (pointer && pointer->images != nullptr) {
        if (pointer->percent == 100) {
            draw_pointer_rgba(picture_, *pointer, palette);
        } else {
            lay_pointer(picture_, *pointer, palette, 0, 0, 1);
        }
    }
    return picture_;
}

}  // namespace openmoo2::app
