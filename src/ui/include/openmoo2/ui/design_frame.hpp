// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The frames of the Remake's boxes on the ship design screen (#2989, #2990): put together at run time from the pictures
// of the player's own weapon box, so the boxes for special systems, shields and computers look like it and no picture
// of the game is in this repository.
#include <cstdint>

#include "openmoo2/render/geometry.hpp"
#include "openmoo2/render/sprite.hpp"
#include "openmoo2/ui/native_look.hpp"

namespace openmoo2::ui {

// The lower end of a box without arcs and modifications: the metal strip below the list, with room for a button where
// the weapon box has its filters, and the lower edge.
inline constexpr std::int32_t kDesignStripHeight = 51;
[[nodiscard]] PixelImage make_design_strip(const render::Sprite& weapon_top, const render::Sprite& weapon_bottom);
// The upper end of the weapon box with the title of the box for special systems.
[[nodiscard]] PixelImage make_design_top(const render::Sprite& weapon_top, const render::Sprite& system_top);

// A square frame of `side` columns and rows, black inside, in the same metal; and the black part of it.
[[nodiscard]] PixelImage make_design_window(const render::Sprite& weapon_top, const render::Sprite& weapon_middle,
                                            const render::Sprite& weapon_bottom, std::int32_t side);
[[nodiscard]] constexpr render::Rect design_window_inside(std::int32_t side) noexcept {
    return {13, 11, side - 27, side - 22};
}

}  // namespace openmoo2::ui
