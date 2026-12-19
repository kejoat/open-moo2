// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The colony screen on a canvas wider than 640 columns (issue #164, docs/design/widescreen.md): the panel at the top
// reaches over the whole canvas and gives its extra columns to the planets, the production icons and the colonists. The
// colony stands in the middle of a wider landscape (ui/wide_landscape.hpp), the garrison at the left edge, the officer
// and the buttons at the right edge. At 640 columns everything is the original's.
#include <cstdint>
#include <vector>

#include "openmoo2/render/sprite.hpp"
#include "openmoo2/ui/help_areas.hpp"
#include "openmoo2/ui/wide_lists.hpp"

namespace openmoo2::ui {

// Where the parts of the colony screen are: the drawing, the mouse, the help and the boxes read the same one.
struct ColonyPlaces {
    std::int32_t width = 640;
    // How much wider the three groups of the panel are. The fourth one, the item in production, keeps its size.
    std::int32_t system = 0;
    std::int32_t production = 0;
    std::int32_t colonists = 0;

    // Odd or too small widths are corrected.
    [[nodiscard]] static ColonyPlaces for_width(std::int32_t canvas_width);
    // The places of a screen that shows only the landscape (the build screen), its left edge `left` columns from the
    // canvas's.
    [[nodiscard]] static ColonyPlaces landscape_at(std::int32_t left) noexcept;
    [[nodiscard]] std::int32_t extra() const noexcept { return width - 640; }

    // By how much the original's positions move: the landscape with everything that stands on it or above it ...
    [[nodiscard]] std::int32_t landscape_x() const noexcept { return extra() / 2; }
    // ... the production icons, the morale and the colonists, the button below the colonists ...
    [[nodiscard]] std::int32_t production_x() const noexcept { return system; }
    [[nodiscard]] std::int32_t colonists_x() const noexcept { return system + production; }
    [[nodiscard]] std::int32_t transport_x() const noexcept { return colonists_x() + colonists / 2; }
    // ... and the item in production, the officer, LEADERS and RETURN.
    [[nodiscard]] std::int32_t right_x() const noexcept { return extra(); }

    // Columns of the garrison row: more units stand there one by one.
    [[nodiscard]] std::int32_t garrison_width() const noexcept { return 260 + extra() / 2; }
    // The garrison box opens above the garrison (Screen::set_frame_shift), the box with the colonies in the middle.
    [[nodiscard]] std::int32_t garrison_box_shift() const noexcept { return -landscape_x(); }
    [[nodiscard]] std::int32_t send_box_x() const noexcept;

    [[nodiscard]] std::vector<PictureBand> bands() const;
    // The original's help areas at their new places.
    [[nodiscard]] ScreenHelp help() const;

    friend bool operator==(const ColonyPlaces&, const ColonyPlaces&) = default;
};

// The panel's frame with the plates of LEADERS and RETURN in the layout's width. Its holes stay holes.
[[nodiscard]] render::Sprite make_wide_colony_frame(const render::Sprite& frame, const ColonyPlaces& places);

}  // namespace openmoo2::ui
