// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The Remake's four further sort keys of the colonies list (#436, #466, docs/design/comfort-features.md): morale,
// growth, distance from the capital and the people. Where their buttons stand, which buttons the bar shows, the
// pictures made for them and which people a colony counts for.
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>

#include "openmoo2/render/geometry.hpp"
#include "openmoo2/render/sprite.hpp"
#include "openmoo2/sim/colonies_list_view.hpp"

namespace openmoo2::ui {

struct ColoniesListArt;
struct ColoniesListLayout;
struct ColoniesListTexts;
class Surface;

// Widths of the buttons "morale", "growth", "distance", "people".
inline constexpr std::array<std::int32_t, 4> kExtraSortWidth{62, 70, 80, 62};
// Their widths where all buttons share one row, on a canvas with room for wide letters: as far apart as the original's.
inline constexpr std::array<std::int32_t, 4> kRowSortWidth{58, 78, 88, 58};
// The same on a narrower canvas, with narrower letters: shared out by the widths of the words in both languages
// (#1131).
inline constexpr std::array<std::int32_t, 4> kNarrowSortWidth{46, 63, 66, 43};
// Columns a button is at least wider than its word, half of them on each side: neighbouring words never touch.
inline constexpr std::int32_t kSortWordRoom = 6;
// Columns beyond 640 from which one row holds the wide ones (canvas 916 and wider).
inline constexpr std::int32_t kBoldRowNeed = 276;
// Columns a wide canvas needs to show all eleven buttons in one row.
inline constexpr std::int32_t kAllSortsNeed = 212;
// The bar's plate with the word "sort": where the row is too short, a click on it shows the other set of buttons.
inline constexpr render::Rect kListSortPlate{8, 445, 80, 26};

// The left edge of a button on a canvas `extra` columns wider than 640: all eleven in one row (0..10), or one of the
// four further ones alone on the bar (0..3).
[[nodiscard]] std::int32_t one_row_sort_x(std::size_t button, std::int32_t extra) noexcept;
[[nodiscard]] std::int32_t page_sort_x(std::size_t further, std::int32_t extra) noexcept;

// Whether the bar shows this button; `more` = the player has turned to the second set.
[[nodiscard]] bool sort_shown(std::size_t button, const ColoniesListLayout& layout, bool more) noexcept;

// The picture of a button: in one row the original's own ones are those without their background and the further
// ones are the wide or, below `kBoldRowNeed`, the narrow ones.
[[nodiscard]] const std::shared_ptr<const render::Sprite>& sort_picture(const ColoniesListArt& art, std::size_t button,
                                                                        const ColoniesListLayout& layout,
                                                                        bool lit) noexcept;

// The word on one of the four further buttons (0..3).
[[nodiscard]] std::string_view further_sort_word(std::size_t further, bool german) noexcept;

// Makes the pictures of the four further buttons (normal and selected) from the "name" button's lit picture and our
// lettering, and those for the one row. Needs the palette, the fonts and the original's buttons; without them nothing
// happens.
void make_extra_sort_buttons(ColoniesListArt& art);

// The background picture carries the words of the seven buttons: wipes the bar's dark field where other buttons or
// places are wanted. `extra` = columns beyond 640, `down` = rows beyond 480.
void clear_sort_bar(Surface& surface, std::int32_t extra, std::int32_t down = 0);

// The small arrow on the plate, shown with the second set: a click there leads back.
void draw_more_sorts_mark(Surface& surface, std::int32_t down = 0);

// The people a colony counts for in the sort by people (#466): the largest group of its inhabitants; equal groups: the
// own people, else the smaller race number (natives and androids after the races). `name` is what the player reads.
struct ColonyPeople {
    bool own = true;
    std::string name{};
};
[[nodiscard]] ColonyPeople colony_people(const sim::ColoniesListView& view, const sim::ColoniesListRow& row,
                                         const ColoniesListTexts& texts);

}  // namespace openmoo2::ui
