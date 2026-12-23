// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/wide_scenes.hpp"

#include <algorithm>

namespace openmoo2::ui {

// Places of a scene on a larger canvas.
ScenePlaces ScenePlaces::for_canvas(render::Size canvas) noexcept {
    return {.width = std::max(canvas.w / 2 * 2, kScreenSize.w), .rows = std::max(canvas.h - kScreenSize.h, 0)};
}

// The help areas of the ground combat, pushed apart; the boxes stay at the top.
ScreenHelp ScenePlaces::ground_help() const {
    ScreenHelp out = help::ground_combat();
    for (HelpArea& a : out.areas) {
        const bool everything = a.x1 == 0;
        const bool defence = a.x1 > kScreenSize.w / 2;
        a.x1 = static_cast<std::int16_t>(a.x1 + (defence ? side_x(1) : 0));
        a.x2 = static_cast<std::int16_t>(a.x2 + (defence || everything ? extra() : 0));
        a.y2 = static_cast<std::int16_t>(a.y2 + (everything ? rows : 0));
    }
    return out;
}

}  // namespace openmoo2::ui
