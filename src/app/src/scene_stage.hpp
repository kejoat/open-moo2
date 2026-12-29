// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// A scene in true colours in the window (#904, docs/design/own-pictures.md, Remake only): the painted scene, over it
// the texts, menus and boxes of the 640x480 screen, the mouse pointer, and the fade. Made with the window's own pixels,
// whatever its width.
#include <array>
#include <cstdint>
#include <optional>

#include "openmoo2/render/framebuffer.hpp"
#include "openmoo2/render/scaling.hpp"
#include "openmoo2/ui/screen.hpp"
#include "openmoo2/ui/surface.hpp"
#include "wide_stage.hpp"

namespace openmoo2::app {

// The most pixels a scene is painted with; a larger window shows it enlarged (4K has 8.3 million).
inline constexpr std::int64_t kMostScenePixels = 12'000'000;

// Where a scene goes in the window, in window pixels, and where the screen stands on it.
struct SceneArea {
    render::Rect place{};
    ui::SceneFrame frame{};
};
// `picture` = the size of the screens' picture on the stage. Empty when the window has no area.
[[nodiscard]] SceneArea scene_area(const render::Presentation& presentation, render::Size window, render::Size picture);

// Puts together the window's picture of a scene.
class SceneStage {
public:
    struct Shown {
        const render::Rgba32Image* picture = nullptr;
        bool fresh = false;  // another picture than that of the last call
    };
    // The screens are drawn twice, with the scene's first and second hole colour; what differs is where the scene shows
    // through, a little or whole. So boxes that only darken what lies below them darken the scene.
    void first_drawing(const ui::Surface& surface) { first_ = surface.pixels(); }
    // `second` = the second drawing. `pointer` stands at a pixel of the stage, `origin` is the screen's place there.
    [[nodiscard]] Shown compose(const ui::TrueScene& scene, const ui::SceneFrame& frame, const ui::Surface& second,
                                std::int32_t fade_level, const std::optional<WideStage::Pointer>& pointer,
                                render::Point origin);
    // The picture it has put together last.
    [[nodiscard]] const render::Rgba32Image& last() const noexcept { return picture_; }
    // Another screen is shown: the next scene starts anew.
    void forget() noexcept { made_ = false; }

private:
    // What the last picture was made of.
    struct Made {
        std::uint64_t scene = 0;
        ui::SceneFrame frame{};
        std::int32_t fade = 0;
        formats::Palette palette{};
        int pointer = 0;
        render::Point at{};
        int pointer_percent = 100;
    };
    render::Framebuffer8 first_;
    render::Framebuffer8 old_first_;
    render::Framebuffer8 old_second_;
    render::Rgba32Image picture_;
    Made last_{};
    bool made_ = false;
};

}  // namespace openmoo2::app
