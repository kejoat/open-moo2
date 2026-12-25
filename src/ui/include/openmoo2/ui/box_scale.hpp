// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Boxes over a picture with smaller dots than the automatic size (#454, docs/design/tall-screens.md "Step 10"): the map
// and the battle show more at a size the player has chosen, a box over them gains nothing. So it keeps the automatic
// size: it is laid out and drawn on a picture of its own with larger dots, which lies over the whole one.
#include <cstdint>
#include <functional>

#include "openmoo2/render/geometry.hpp"

namespace openmoo2::ui {

class Surface;

// How the two pictures lie over each other. Without a chosen size they are the same one.
struct BoxScale {
    std::int32_t factor = 1;         // dots of the whole picture per dot of a box, in both directions
    render::Point corner{};          // where the boxes' picture begins in the whole one
    render::Size picture{640, 480};  // the size of the boxes' picture, in its own dots

    // The boxes' picture in the middle of `whole`; `factor` below 2 = the same picture.
    [[nodiscard]] static BoxScale over(render::Size whole, std::int32_t factor) noexcept;
    // The boxes' dot at a dot of the whole picture.
    [[nodiscard]] render::Point to_box(render::Point whole) const noexcept;
    // Every dot of a box a rectangle of the whole picture touches.
    [[nodiscard]] render::Rect to_box(render::Rect whole) const noexcept;
    // The other way: the middle of a box's dot, and all of a rectangle.
    [[nodiscard]] render::Point to_whole(render::Point box) const noexcept;
    [[nodiscard]] render::Rect to_whole(render::Rect box) const noexcept;
    friend bool operator==(const BoxScale&, const BoxScale&) = default;
};

// Draws on the boxes' picture over what `whole` holds. `draw` is called twice, over different pictures: what is equal
// or new afterwards it has painted, everything else keeps the smaller dots.
void draw_over(Surface& whole, const BoxScale& scale, const std::function<void(Surface&)>& draw);

}  // namespace openmoo2::ui
