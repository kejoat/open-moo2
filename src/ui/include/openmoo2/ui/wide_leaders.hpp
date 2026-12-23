// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The leaders screen on a canvas wider than 640 columns (#164, #469, docs/design/widescreen.md): wider rows for the
// leaders, more columns for the ship grid, a star map over the whole right half. Beside the system display stands the
// list of posts, and on a very wide canvas a card about one leader at the right end. At 640 columns everything is the
// original's.
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#include "openmoo2/core/comfort_settings.hpp"
#include "openmoo2/render/framebuffer.hpp"
#include "openmoo2/render/geometry.hpp"
#include "openmoo2/render/sprite.hpp"
#include "openmoo2/ui/fleets_screen.hpp"
#include "openmoo2/ui/help_areas.hpp"
#include "openmoo2/ui/wide_lists.hpp"

namespace openmoo2::ui {

// What the Remake adds to the wide screen (#469), as the player has it switched on. Classic: nothing.
struct LeadersExtras {
    bool names = false;  // names on the star map
    bool card = false;
    bool keys = false;  // N and K switch the two
    Language language = Language::english;
    friend bool operator==(const LeadersExtras&, const LeadersExtras&) = default;
};

// Places of the leaders screen on a wide canvas.
struct LeadersLayout {
    std::int32_t width = 640;
    std::int32_t columns = 5;      // of the ship grid
    std::int32_t rows_growth = 0;  // how much wider the leaders' rows are; HIRE, POOL and DISMISS move by it
    std::int32_t card = 0;         // columns of the card at the right end with the gap before it, 0 = no card

    // Odd or too small widths are corrected. `with_card`: the card stands where there is room for it.
    [[nodiscard]] static LeadersLayout for_width(std::int32_t canvas_width, bool with_card = false);
    // RETURN moves by this much.
    [[nodiscard]] std::int32_t extra() const noexcept { return width - 640; }
    // The scroll bar and the right arrow; the card stands right of them.
    [[nodiscard]] std::int32_t right() const noexcept { return extra() - card; }
    // How much wider the star map is than the original's.
    [[nodiscard]] std::int32_t panel() const noexcept { return right() - rows_growth; }
    // The lines of text above and below the star map.
    [[nodiscard]] std::int32_t middle() const noexcept { return (rows_growth + right()) / 2; }
    // The list of posts on the colony page, empty without room for it.
    [[nodiscard]] render::Rect posts_box() const noexcept;
    [[nodiscard]] render::Rect card_box() const noexcept;
    // The system display: at the left beside the posts, else in the middle.
    [[nodiscard]] std::int32_t system() const noexcept { return posts_box().w > 0 ? rows_growth : middle(); }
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
// fills the gap between DISMISS and RETURN. `frame`: the box of the colony page, whose frame the posts and the card
// get.
[[nodiscard]] render::Framebuffer8 make_wide_leaders_picture(const render::Sprite& background,
                                                             const render::Sprite& box, const render::Sprite* bar,
                                                             const render::Sprite* frame, std::size_t page,
                                                             const LeadersLayout& layout);

}  // namespace openmoo2::ui
