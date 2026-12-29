// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// A true-colour scene with the 256-colour screen, the pointer and the fade over it.
#include "scene_stage.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <vector>

#include "openmoo2/render/true_colour.hpp"
#include "sharp_layer.hpp"

namespace openmoo2::app {
namespace {

// The part of the scene that shows through a pixel, from its colours over the two hole colours; and the pixel's own
// colour. Both drawings equal: nothing shows through.
struct Glass {
    std::array<std::uint8_t, 4> pixel{};  // colours multiplied by its cover, then the cover
};

Glass glass_of(const formats::Rgb& a, const formats::Rgb& b, const formats::Rgb& hole_a, const formats::Rgb& hole_b) {
    const int apart = (hole_b.r - hole_a.r) + (hole_b.g - hole_a.g) + (hole_b.b - hole_a.b);
    const int here = (b.r - a.r) + (b.g - a.g) + (b.b - a.b);
    const int through = apart <= 0 ? 0 : std::clamp(255 * here / apart, 0, 255);
    const auto own = [&](int of, int hole) {
        return static_cast<std::uint8_t>(std::clamp(of - (hole * through / 255), 0, 255));
    };
    return {{own(a.r, hole_a.r), own(a.g, hole_a.g), own(a.b, hole_a.b), static_cast<std::uint8_t>(255 - through)}};
}

}  // namespace

SceneArea scene_area(const render::Presentation& p, render::Size window, render::Size picture) {
    SceneArea out;
    out.place = render::intersect(p.dest, {0, 0, window.w, window.h});
    if (out.place.empty() || p.logical.w <= 0 || p.logical.h <= 0) {
        return {};
    }
    // Whole numbers: the painted picture has the window's own pixels, unless there are too many of them.
    const double pixels = static_cast<double>(out.place.w) * out.place.h;
    const double part = pixels > kMostScenePixels ? std::sqrt(kMostScenePixels / pixels) : 1;
    out.frame.area = {std::max(static_cast<std::int32_t>(std::lround(out.place.w * part)), 1),
                      std::max(static_cast<std::int32_t>(std::lround(out.place.h * part)), 1)};
    const render::Point origin = picture_origin(p.logical, picture);
    out.frame.scale = part * p.dest.h / p.logical.h;
    // The place is a whole number of pixels, so across it a dot can be a little wider than it is high: over a small
    // picture that adds up to some pixels. The middle of the screen stands where the pointer has it (#1551).
    const double middle = origin.x + (picture.w / 2.0);
    out.frame.left =
        ((p.dest.x - out.place.x + (middle * p.dest.w / p.logical.w)) * part) - (picture.w / 2.0 * out.frame.scale);
    out.frame.top = ((p.dest.y - out.place.y) * part) + (origin.y * out.frame.scale);
    return out;
}

SceneStage::Shown SceneStage::compose(const ui::TrueScene& scene, const ui::SceneFrame& frame,
                                      const ui::Surface& second, std::int32_t fade_level,
                                      const std::optional<WideStage::Pointer>& pointer, render::Point origin) {
    const formats::Palette palette = second.rgb_palette();
    const Made now{.scene = scene.number,
                   .frame = frame,
                   .fade = fade_level,
                   .palette = palette,
                   .pointer = pointer && pointer->images != nullptr ? pointer->number : -1,
                   .at = pointer ? pointer->at : render::Point{},
                   .pointer_percent = pointer ? pointer->percent : 100};
    const auto same = [](const render::Framebuffer8& a, const render::Framebuffer8& b) {
        return a.size() == b.size() && std::ranges::equal(a.pixels(), b.pixels());
    };
    if (made_ && now.scene == last_.scene && now.frame == last_.frame && now.fade == last_.fade &&
        now.pointer == last_.pointer && now.at == last_.at && now.pointer_percent == last_.pointer_percent &&
        now.palette == last_.palette && same(first_, old_first_) && same(second.pixels(), old_second_)) {
        return {.picture = &picture_, .fresh = false};
    }
    // The scene, and over it what the screens drew.
    picture_ = *scene.picture;
    if (first_.size() == second.pixels().size()) {
        const auto a = first_.pixels();
        const auto b = second.pixels().pixels();
        const formats::Rgb hole_a = palette.colors[scene.holes[0]];
        const formats::Rgb hole_b = palette.colors[scene.holes[1]];
        render::Rgba32Image screen;
        screen.size = first_.size();
        screen.bytes.resize(a.size() * 4);
        for (std::size_t i = 0; i < a.size(); ++i) {
            const Glass glass = a[i] == scene.holes[0] && b[i] == scene.holes[1]
                                    ? Glass{}
                                    : glass_of(palette.colors[a[i]], palette.colors[b[i]], hole_a, hole_b);
            std::ranges::copy(glass.pixel, screen.bytes.begin() + static_cast<std::ptrdiff_t>(i * 4));
        }
        lay_sharp(picture_, screen, frame.left, frame.top, frame.scale);
    }
    if (now.pointer >= 0) {
        lay_pointer(picture_, *pointer, palette, frame.left - (origin.x * frame.scale),
                    frame.top - (origin.y * frame.scale), frame.scale);
    }
    render::dim(picture_, fade_level);
    old_first_ = first_;
    old_second_ = second.pixels();
    last_ = now;
    made_ = true;
    return {.picture = &picture_, .fresh = true};
}

}  // namespace openmoo2::app
