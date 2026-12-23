// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The scenes on a planet's ground on a canvas wider than 640 columns (issue #164, docs/design/widescreen.md): the
// landing of a colony ship and the ground combat. The landscape goes on at both sides as on the colony screen
// (ui/wide_landscape.hpp). On a higher one it stands at the bottom and the sky gets the new rows; the title and the
// boxes stay at the top. At 640x480 everything is the original's.
#include <cstdint>

#include "openmoo2/render/geometry.hpp"
#include "openmoo2/ui/help_areas.hpp"
#include "openmoo2/ui/surface.hpp"
#include "openmoo2/ui/wide_landscape.hpp"

namespace openmoo2::ui {

// Where the parts of such a scene are: the drawing, the help and the boxes read the same one.
struct ScenePlaces {
    std::int32_t width = 640;
    std::int32_t rows = 0;  // more than 480

    // Odd widths and too small sizes are corrected. for_width: with 480 rows.
    [[nodiscard]] static ScenePlaces for_canvas(render::Size canvas) noexcept;
    [[nodiscard]] static ScenePlaces for_width(std::int32_t width) noexcept {
        return for_canvas({width, kScreenSize.h});
    }
    [[nodiscard]] std::int32_t extra() const noexcept { return width - kScreenSize.w; }
    [[nodiscard]] bool original() const noexcept { return extra() == 0 && rows == 0; }
    // The original's landscape with everything that stands on it or above it moves by this much.
    [[nodiscard]] std::int32_t middle() const noexcept { return extra() / 2; }
    [[nodiscard]] render::Point landscape() const noexcept { return {middle(), rows}; }
    // Ground combat: the attackers (side 0) with their box keep their place at the left edge, the defenders at the
    // right one. New troops so come in at the edges of the window, as in the original.
    [[nodiscard]] std::int32_t side_x(std::size_t side) const noexcept { return side == 0 ? 0 : extra(); }
    [[nodiscard]] ScreenHelp ground_help() const;
};

}  // namespace openmoo2::ui
