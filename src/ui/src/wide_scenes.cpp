// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/wide_scenes.hpp"

#include <algorithm>

namespace openmoo2::ui {

// Places of a battle scene on a wide canvas.
ScenePlaces ScenePlaces::for_width(std::int32_t canvas_width) noexcept {
    return {.width = std::max(canvas_width / 2 * 2, kScreenSize.w)};
}

// The help areas of the ground combat, pushed apart.
ScreenHelp ScenePlaces::ground_help() const {
    ScreenHelp out = help::ground_combat();
    for (HelpArea& a : out.areas) {
        const bool everything = a.x1 == 0;
        const bool defence = a.x1 > kScreenSize.w / 2;
        a.x1 = static_cast<std::int16_t>(a.x1 + (defence ? side_x(1) : 0));
        a.x2 = static_cast<std::int16_t>(a.x2 + (defence || everything ? extra() : 0));
    }
    return out;
}

// The star field repeated across the canvas.
void draw_scene_stars(Surface& surface, const render::Sprite& stars, const ScenePlaces& places) {
    for (std::int32_t x = places.middle() > 0 ? places.middle() - kScreenSize.w : 0; x < surface.width();
         x += kScreenSize.w) {
        surface.draw(stars, {x, 0});
    }
}

}  // namespace openmoo2::ui
