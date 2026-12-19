// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The build screen on a canvas wider than 640 columns (issue #164, docs/design/widescreen.md): a wider building list,
// which shows a long list in two columns, a wider panel in the middle (description, queue) and a wider ship list. The
// buttons keep their size. The frame is continued with its own rails, the landscape behind it with its mirror image.
// At 640 columns everything is the original's.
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
    // The entry at a point of the list's field (it may lie behind the last one), none beside the field.
    [[nodiscard]] std::optional<std::size_t> entry_at(render::Point p) const noexcept;
};

struct BuildLayout {
    std::int32_t width = 640;
    // How much wider the building list, the middle panel and the ship list are.
    std::int32_t left = 0;
    std::int32_t middle = 0;
    std::int32_t right = 0;

    // Odd or too small widths are corrected.
    [[nodiscard]] static BuildLayout for_width(std::int32_t canvas_width);
    [[nodiscard]] std::int32_t extra() const noexcept { return width - 640; }
    // The original's positions of the middle panel move by this much, those of the ship list and of the buttons by:
    [[nodiscard]] std::int32_t panel_x() const noexcept { return left; }
    [[nodiscard]] std::int32_t ships_x() const noexcept { return left + middle; }
    [[nodiscard]] std::int32_t buttons_x() const noexcept { return left + middle + right / 2; }
    // Column of the landscape's left edge: its middle stays behind the middle panel.
    [[nodiscard]] std::int32_t landscape_x() const noexcept { return left + middle / 2; }

    // Boxes over the screen stand over the middle panel too: Screen::set_frame_shift.
    [[nodiscard]] std::int32_t box_shift() const noexcept { return landscape_x() - extra() / 2; }

    [[nodiscard]] BuildListPlace buildings(std::size_t count) const noexcept;
    [[nodiscard]] BuildListPlace ships(std::size_t count) const noexcept;
    [[nodiscard]] std::vector<PictureBand> bands() const;
    // The original's help areas at their new places.
    [[nodiscard]] ScreenHelp help() const;

    friend bool operator==(const BuildLayout&, const BuildLayout&) = default;
};

// The style of a whole list. The original takes a smaller font for a long list and the next smaller one while a name
// is too wide. On a wide canvas the largest font that fits the pitch and the width is taken, with one pixel between
// the letters instead of two before a smaller one. `style` gives the colours and the outline.
[[nodiscard]] render::TextStyle build_list_style(const render::FontSet& fonts, render::TextStyle style,
                                                 const BuildListPlace& place, std::span<const std::string> names,
                                                 bool wide);

// The frame in the layout's width. Its holes stay holes.
[[nodiscard]] render::Sprite make_wide_build_frame(const render::Sprite& frame, const BuildLayout& layout);

// Puts the 640 column landscape into the wide `surface` and continues it at both sides with the mirror image of
// `bare`, the landscape without buildings, so that no building is seen twice. The colours are taken over too.
void place_wide_landscape(Surface& surface, const Surface& landscape, const render::Framebuffer8& bare,
                          const BuildLayout& layout);

}  // namespace openmoo2::ui
