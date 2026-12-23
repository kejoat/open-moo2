// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The fleets screen on a canvas wider than 640 columns (issue #164, docs/design/widescreen.md): the grid gets as many
// more columns of ships as fit, the map, the ship data and the buttons keep their size. Everything that depends on the
// width is here; the picture is continued as for the lists (ui/wide_lists.hpp). At 640 columns it is the original's.
// More than 480 rows (issue #438) give more rows of ships and a longer data panel; the buttons stay at the bottom.
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#include "openmoo2/render/framebuffer.hpp"
#include "openmoo2/render/geometry.hpp"
#include "openmoo2/render/sprite.hpp"
#include "openmoo2/ui/help_areas.hpp"
#include "openmoo2/ui/wide_lists.hpp"

namespace openmoo2::ui {

// Covers `to` with the pattern of a plain metal plate: the rows of the `strips` of the 640x480 picture `original` under
// each other, each strip begun at another column, so that the repetition does not show. `first` = the strip to start
// with.
void fill_with_plate(render::Framebuffer8& out, const render::Framebuffer8& original, render::Rect to,
                     std::span<const render::Rect> strips, std::int32_t first);

// Places of the fleets screen on a wide canvas.
struct FleetsLayout {
    std::int32_t width = 640;
    std::int32_t height = 480;
    std::int32_t columns = 4;  // of the grid
    std::int32_t grid_x = 0;   // the grid's way to the right: half of what the columns leave; a plate fills it

    // Odd or too small widths are corrected.
    [[nodiscard]] static FleetsLayout for_width(std::int32_t canvas_width);
    [[nodiscard]] static FleetsLayout for_canvas(render::Size canvas);
    [[nodiscard]] bool original_size() const noexcept { return width == 640 && height == 480; }
    // The buttons move down by down(), the end of the grid and of its scroll bar by grid_down().
    [[nodiscard]] std::int32_t down() const noexcept { return height - 480; }
    [[nodiscard]] std::int32_t grid_rows() const noexcept;
    [[nodiscard]] std::int32_t grid_down() const noexcept;
    [[nodiscard]] std::int32_t track() const noexcept;           // the scroll track's length
    [[nodiscard]] std::vector<RowInsert> panel_inserts() const;  // map and data panel
    [[nodiscard]] std::vector<RowInsert> grid_inserts() const;   // grid and buttons
    // The scroll bar, SCRAP and RETURN move by this much; ALL and LEADERS stay.
    [[nodiscard]] std::int32_t extra() const noexcept { return width - 640; }
    // RELOCATE and the two switches.
    [[nodiscard]] std::int32_t middle() const noexcept { return extra() / 2; }
    [[nodiscard]] std::int32_t ships() const noexcept;                      // cells of the grid
    [[nodiscard]] std::int32_t rows_of(std::size_t ships) const noexcept;   // grid rows that many ships need
    [[nodiscard]] render::Point cell_at(std::int32_t cell) const noexcept;  // top-left corner
    [[nodiscard]] std::int32_t grid_middle() const noexcept;                // the column in the middle of the grid
    [[nodiscard]] std::vector<PictureBand> bands() const;
    // `shown`: how many cells of the grid show a ship.
    [[nodiscard]] ScreenHelp help(std::size_t shown) const;

    friend bool operator==(const FleetsLayout&, const FleetsLayout&) = default;
};

// The background of the fleets screen in the layout's size.
[[nodiscard]] render::Framebuffer8 make_wide_fleets_picture(const render::Sprite& picture, const FleetsLayout& layout);

}  // namespace openmoo2::ui
