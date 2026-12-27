// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The build screen on a canvas wider than 640 columns (issue #164, docs/design/widescreen.md): a wider building list,
// which shows a long list in two columns, a wider panel in the middle (description, queue) and a wider ship list. The
// buttons keep their size. The frame is continued with its own rails, the landscape behind it is the colony screen's
// (ui/wide_landscape.hpp). New rows (docs/design/tall-screens.md) make both lists and the description higher; the queue
// and the buttons stay at the bottom. At 640x480 everything is the original's.
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "openmoo2/render/framebuffer.hpp"
#include "openmoo2/render/geometry.hpp"
#include "openmoo2/render/sprite.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/ui/help_areas.hpp"
#include "openmoo2/ui/surface.hpp"
#include "openmoo2/ui/tall_picture.hpp"
#include "openmoo2/ui/wide_lists.hpp"

namespace openmoo2::ui {

// Where the rows of one of the two lists are: the drawing and the mouse read the same one.
struct BuildListPlace {
    std::int32_t x = 0;
    std::int32_t width = 0;  // of a name
    std::int32_t pitch = 1;
    std::int32_t columns = 1;
    std::int32_t step = 0;  // from one column to the next
    std::size_t rows = 0;   // in a column

    [[nodiscard]] render::Point at(std::size_t entry) const noexcept;
    [[nodiscard]] render::Rect field(std::size_t entry) const noexcept;  // where a click counts for the entry
    // The entry at a point of the list's field (it may lie behind the last one), none beside the field.
    [[nodiscard]] std::optional<std::size_t> entry_at(render::Point p) const noexcept;
};

// Places of the build screen on a larger canvas.
struct BuildLayout {
    std::int32_t width = 640;
    // How much wider the building list, the middle panel and the ship list are.
    std::int32_t left = 0;
    std::int32_t middle = 0;
    std::int32_t right = 0;
    std::int32_t rows = 0;  // more than 480

    // Odd widths and too small sizes are corrected. for_width: with 480 rows.
    [[nodiscard]] static BuildLayout for_canvas(render::Size canvas);
    [[nodiscard]] static BuildLayout for_width(std::int32_t width) { return for_canvas({width, kScreenSize.h}); }
    [[nodiscard]] std::int32_t extra() const noexcept { return width - 640; }
    [[nodiscard]] bool original() const noexcept { return extra() == 0 && rows == 0; }
    // The original's positions of the middle panel move by this much, those of the ship list and of the buttons by:
    [[nodiscard]] std::int32_t panel_x() const noexcept { return left; }
    [[nodiscard]] std::int32_t ships_x() const noexcept { return left + middle; }
    [[nodiscard]] std::int32_t buttons_x() const noexcept { return left + middle + right / 2; }
    // Column of the landscape's left edge: its middle stays behind the middle panel.
    [[nodiscard]] std::int32_t landscape_x() const noexcept { return left + middle / 2; }
    [[nodiscard]] render::Point landscape() const noexcept { return {landscape_x(), rows}; }
    // The title of the queue, the queue and the buttons move down by:
    [[nodiscard]] std::int32_t bottom_y() const noexcept { return rows; }
    [[nodiscard]] render::Point buttons() const noexcept { return {buttons_x(), bottom_y()}; }

    // Boxes over the screen stand over the middle panel too: Screen::set_frame_shift.
    [[nodiscard]] std::int32_t box_shift() const noexcept { return landscape_x() - extra() / 2; }

    [[nodiscard]] BuildListPlace buildings(std::size_t count) const noexcept;
    [[nodiscard]] BuildListPlace ships(std::size_t count) const noexcept;
    [[nodiscard]] std::vector<PictureBand> bands() const;
    // Where the new rows come in, in every column.
    [[nodiscard]] std::vector<RowInsert> cuts() const;
    // The original's help areas at their new places.
    [[nodiscard]] ScreenHelp help() const;

    friend bool operator==(const BuildLayout&, const BuildLayout&) = default;
};

// The style of a whole list. The original takes a smaller font for a long list and the next smaller one while a name
// is too wide. On a larger canvas the largest font that fits the pitch and the width is taken, with one pixel between
// the letters instead of two before a smaller one. `style` gives the colours and the outline.
[[nodiscard]] render::TextStyle build_list_style(const render::FontSet& fonts, render::TextStyle style,
                                                 const BuildListPlace& place, std::span<const std::string> names,
                                                 bool larger);

// The frame in the layout's size. Its holes stay holes.
[[nodiscard]] render::Sprite make_wide_build_frame(const render::Sprite& frame, const BuildLayout& layout);

}  // namespace openmoo2::ui
