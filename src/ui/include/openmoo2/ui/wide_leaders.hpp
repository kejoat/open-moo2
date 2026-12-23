// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The leaders screen on a canvas wider than 640 columns (issue #164, docs/design/widescreen.md): wider rows for the
// leaders, the rest goes to the right half, where the ship grid gets more columns. The system display and the star map
// keep their size in the middle of wider boxes. At 640 columns everything is the original's.
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#include "openmoo2/render/framebuffer.hpp"
#include "openmoo2/render/geometry.hpp"
#include "openmoo2/render/sprite.hpp"
#include "openmoo2/ui/fleets_screen.hpp"
#include "openmoo2/ui/help_areas.hpp"
#include "openmoo2/ui/wide_lists.hpp"

namespace openmoo2::ui {

// Places of the leaders screen on a wide canvas.
struct LeadersLayout {
    std::int32_t width = 640;
    std::int32_t columns = 5;      // of the ship grid
    std::int32_t rows_growth = 0;  // how much wider the leaders' rows are; HIRE, POOL and DISMISS move by it

    // Odd or too small widths are corrected.
    [[nodiscard]] static LeadersLayout for_width(std::int32_t canvas_width);
    // The scroll bar, the right arrow and RETURN move by this much.
    [[nodiscard]] std::int32_t extra() const noexcept { return width - 640; }
    // The system display, the star map and the lines of text.
    [[nodiscard]] std::int32_t middle() const noexcept { return (rows_growth + extra()) / 2; }
    [[nodiscard]] std::int32_t ships() const noexcept;                      // cells of the grid
    [[nodiscard]] std::int32_t rows_of(std::size_t ships) const noexcept;   // grid rows that many ships need
    [[nodiscard]] render::Point cell_at(std::int32_t cell) const noexcept;  // top-left corner
    [[nodiscard]] FleetsMapLayout map() const noexcept;
    // `page`: 0 ship officers, 1 colony leaders.
    [[nodiscard]] std::vector<PictureBand> bands(std::size_t page) const;
    [[nodiscard]] ScreenHelp help(bool ship_page, std::span<const int> skill_lines, std::size_t ships) const;

    friend bool operator==(const LeadersLayout&, const LeadersLayout&) = default;
};

// The background with the box of `page` in the layout's width. `bar` is the picture with an empty line for text: it
// fills the gap between DISMISS and RETURN.
[[nodiscard]] render::Framebuffer8 make_wide_leaders_picture(const render::Sprite& background,
                                                             const render::Sprite& box, const render::Sprite* bar,
                                                             std::size_t page, const LeadersLayout& layout);

}  // namespace openmoo2::ui
