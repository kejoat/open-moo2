// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The Remake's three further sort keys of the colonies list (#436, docs/design/comfort-features.md): morale, growth and
// distance from the capital. Where their buttons stand, which buttons the bar shows and the pictures made for them.
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>

#include "openmoo2/render/geometry.hpp"
#include "openmoo2/render/sprite.hpp"

namespace openmoo2::ui {

struct ColoniesListArt;
struct ColoniesListLayout;
class Surface;

// Widths of the buttons "morale", "growth", "distance".
inline constexpr std::array<std::int32_t, 3> kExtraSortWidth{62, 70, 80};
// Columns a wide canvas needs to show all ten buttons in one row.
inline constexpr std::int32_t kAllSortsNeed = 212;
// The bar's plate with the word "sort": where the row is too short, a click on it shows the other set of buttons.
inline constexpr render::Rect kListSortPlate{8, 445, 80, 26};

// The left edge of a button on a canvas `extra` columns wider than 640: all ten in one row (0..9), or one of the
// three further ones alone on the bar (0..2).
[[nodiscard]] std::int32_t one_row_sort_x(std::size_t button, std::int32_t extra) noexcept;
[[nodiscard]] std::int32_t page_sort_x(std::size_t further, std::int32_t extra) noexcept;

// Whether the bar shows this button; `more` = the player has turned to the second set.
[[nodiscard]] bool sort_shown(std::size_t button, const ColoniesListLayout& layout, bool more) noexcept;

// The picture of a button: in one row the original's own ones are those without their background.
[[nodiscard]] const std::shared_ptr<const render::Sprite>& sort_picture(const ColoniesListArt& art, std::size_t button,
                                                                        bool one_row, bool lit) noexcept;

// Makes the pictures of the three further buttons (normal and selected) from the "name" button's lit picture and the
// game's font, and those for the one row. Needs the palette, the fonts and the original's buttons; without them nothing
// happens.
void make_extra_sort_buttons(ColoniesListArt& art);

// The background picture carries the words of the seven buttons: wipes the bar's dark field where other buttons or
// places are wanted. `extra` = columns beyond 640.
void clear_sort_bar(Surface& surface, std::int32_t extra);

// The small arrow on the plate, shown with the second set: a click there leads back.
void draw_more_sorts_mark(Surface& surface);

}  // namespace openmoo2::ui
