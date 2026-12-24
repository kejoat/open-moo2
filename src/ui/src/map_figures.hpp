// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Where the small figures of the overlays stand at a star or a fleet of the galaxy map (#890): at their usual place
// while that is whole in the map's window, else where there is room around the star. Pure rectangles, no pictures.
#include <cstdint>
#include <span>
#include <vector>

#include "openmoo2/render/geometry.hpp"
#include "openmoo2/ui/surface.hpp"

namespace openmoo2::ui {

// A star as the figures see it.
struct FigureStar {
    render::Point centre{};
    std::int32_t half = 0;  // half the width of its picture
    render::Rect name{};    // its name; without one an empty box where it would begin
};

class MapFigures {
public:
    // `area`: the map's window; `rather_not`: icons, signs and names, which a moved figure covers only when it must.
    MapFigures(const render::ClipRect& area, std::vector<render::Rect> rather_not);

    // The top left corner of a figure of `size` at a star whose usual corner is `usual`. A star outside of the window
    // keeps the usual place: its figure slides out with it.
    [[nodiscard]] render::Point at_star(const FigureStar& star, render::Size size, render::Point usual);
    // The same for a figure at an icon of a fleet.
    [[nodiscard]] render::Point at_icon(const render::Rect& icon, render::Size size, render::Point usual);

private:
    [[nodiscard]] bool whole(const render::Rect& box) const noexcept;
    [[nodiscard]] render::Point take(render::Size size, render::Point usual, std::span<const render::Point> others,
                                     std::span<const render::Rect> own);

    render::ClipRect area_{};
    std::vector<render::Rect> rather_not_{};
    std::vector<render::Rect> taken_{};  // the figures placed so far: those at their usual places
    std::vector<render::Rect> moved_{};  // and the others
};

}  // namespace openmoo2::ui
