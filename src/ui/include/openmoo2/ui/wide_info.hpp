// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The information screen and the race report on a canvas wider than 640 columns (issue #164,
// docs/design/widescreen.md): the plates at the left keep their size, the green field with the pages becomes wider.
// Lists stand in several columns where they have more than one page. At 640 columns everything is the original's.
// More than 480 rows (#505) make the green field higher: longer lists, a higher graph, more race cards.
#include <cstddef>
#include <cstdint>

#include "openmoo2/render/geometry.hpp"
#include "openmoo2/render/sprite.hpp"
#include "openmoo2/ui/tall_picture.hpp"

namespace openmoo2::ui {

// The technology lists, which both screens have: by how much the original's positions move.
struct TechnologyPlaces {
    std::int32_t extra = 0;
    std::int32_t down = 0;  // new rows: the lists are longer, the lower arrow and the tabs stand lower
    std::int32_t list = 0;  // how much wider the list is; the details beside it move by as much
    int columns = 1;        // of the list: every column is a page of the original's

    // `pages`: of the longest list in the original's layout.
    [[nodiscard]] static TechnologyPlaces for_width(std::int32_t canvas_width, int pages) noexcept;
    // `pages`: of the longest list in the rows of the canvas.
    [[nodiscard]] static TechnologyPlaces for_canvas(render::Size canvas, int pages) noexcept;
    [[nodiscard]] std::int32_t details() const noexcept { return extra - list; }  // how much wider these are
    [[nodiscard]] std::int32_t column_x(int column) const noexcept { return (206 + list) / columns * column; }
    // The page of the screen and its column for a page of the original's layout; both count pages from 1.
    [[nodiscard]] int shown_page(int page) const noexcept { return (page - 1) / columns + 1; }
    [[nodiscard]] int column_of(int page) const noexcept { return (page - 1) % columns; }

    friend bool operator==(const TechnologyPlaces&, const TechnologyPlaces&) = default;
};

// The other pages of the information screen.
struct InfoPlaces {
    std::int32_t width = 640;
    std::int32_t height = 480;
    bool codex = false;  // the button CODEX stands beside RETURN (info_codex.hpp)

    // Odd or too small widths are corrected.
    [[nodiscard]] static InfoPlaces for_width(std::int32_t canvas_width) noexcept;
    [[nodiscard]] static InfoPlaces for_canvas(render::Size canvas) noexcept;
    [[nodiscard]] bool original_size() const noexcept { return width == 640 && height == 480; }
    // New rows: the buttons below the field, RETURN and the legend of the income move by this.
    [[nodiscard]] std::int32_t down() const noexcept { return height - 480; }
    [[nodiscard]] std::int32_t extra() const noexcept { return width - 640; }
    // Titles, buttons in the middle; RETURN and what else stands at the right edge moves by extra().
    [[nodiscard]] std::int32_t middle() const noexcept { return extra() / 2; }

    // The graph: 35 steps of the time axis over this many columns.
    [[nodiscard]] std::int32_t graph() const noexcept { return 350 + extra(); }
    // The highest value of a curve stands this many rows above the axis.
    [[nodiscard]] std::int32_t graph_height() const noexcept { return 250 + down(); }

    // Race statistics: two rows of cards, or three, at most eight cards altogether.
    [[nodiscard]] std::int32_t card_columns() const noexcept;
    [[nodiscard]] std::size_t cards() const noexcept { return static_cast<std::size_t>(card_rows() * card_columns()); }
    [[nodiscard]] std::int32_t card_rows() const noexcept;
    [[nodiscard]] std::int32_t card_step() const noexcept { return (366 + down()) / card_rows(); }  // from row to row
    [[nodiscard]] std::int32_t card_pitch() const noexcept { return (392 + extra()) / card_columns(); }

    // Turn summary: the width of a message.
    [[nodiscard]] std::int32_t message_width() const noexcept { return 345 + extra(); }

    // Reference: the lists of categories and topics, a topic's text, the entries of a category and the chosen one.
    [[nodiscard]] std::int32_t half() const noexcept { return extra() / 2; }
    [[nodiscard]] std::int32_t topic_text() const noexcept;  // the width of the text, which stands in the middle
    // `pages`: of the category in the original's layout, `columns`: of its list.
    [[nodiscard]] int entry_columns(std::size_t pages) const noexcept;
    [[nodiscard]] std::int32_t entries(int columns) const noexcept;     // how much wider the list is
    [[nodiscard]] std::int32_t entry_text(int columns) const noexcept;  // the width of the text

    friend bool operator==(const InfoPlaces&, const InfoPlaces&) = default;
};

// The two screens differ in the plates at the left.
enum class InfoFrame : std::uint8_t { information, report };
// New rows of a screen's left side: of its lowest plate.
[[nodiscard]] RowInsert info_left_insert(InfoFrame frame, std::int32_t count) noexcept;
// The frame of either screen in the canvas's size. Its holes stay holes.
[[nodiscard]] render::Sprite make_wide_info_background(const render::Sprite& background, render::Size canvas,
                                                       InfoFrame frame);

inline constexpr render::Size kInfoLargest{1280, 720};  // of the information screen and the race report

}  // namespace openmoo2::ui
