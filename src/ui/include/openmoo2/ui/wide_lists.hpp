// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The colonies list and the planets list on a canvas wider than 640 columns (issue #164, docs/design/widescreen.md):
// where every part of the original's screens goes, the columns that are added, and how the background pictures are
// continued. The pictures are cut at plain places; the gaps are filled with columns of the same picture, and a new
// table column is put together from the parts of an original one. At 640 columns everything is the original's.
// More than 480 rows (issue #438, docs/design/tall-screens.md) give more lines of the list; what is left over goes to
// the boxes below (colonies) or makes the lines higher (planets).
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

#include "openmoo2/render/framebuffer.hpp"
#include "openmoo2/render/geometry.hpp"
#include "openmoo2/render/sprite.hpp"
#include "openmoo2/ui/help_areas.hpp"
#include "openmoo2/ui/tall_picture.hpp"

namespace openmoo2::ui {

// ---- continuing a picture ---------------------------------------------------------------------------------------

// `count` new columns before column `at` of a 640 column picture, filled with its columns from .. from + length - 1,
// repeated.
struct ColumnInsert {
    std::int32_t at = 0;
    std::int32_t count = 0;
    std::int32_t from = 0;
    std::int32_t length = 1;
};
// Rows top .. bottom - 1 and their insertions, ordered by `at`.
struct PictureBand {
    std::int32_t top = 0;
    std::int32_t bottom = 0;
    std::vector<ColumnInsert> inserts{};
};
// The picture's column for every column of the wider one.
[[nodiscard]] std::vector<std::int32_t> inserted_columns(std::span<const ColumnInsert> inserts);
// `bands` cover the rows 0..479; `width` is the width they all give.
[[nodiscard]] render::Framebuffer8 make_wide_picture(const render::Sprite& picture, std::span<const PictureBand> bands,
                                                     std::int32_t width);
// The same from a 640x480 picture that is already put together.
[[nodiscard]] render::Framebuffer8 make_wide_picture(const render::Framebuffer8& original,
                                                     std::span<const PictureBand> bands, std::int32_t width);
// A picture with holes from itself drawn over colour 0 and over colour 1: what differs is a hole.
[[nodiscard]] render::Sprite make_holed_sprite(const render::Framebuffer8& on_zero, const render::Framebuffer8& on_one);

// Up to this size the lists and the fleets screen look good; on a larger canvas they stand in the middle.
inline constexpr render::Size kLargestListCanvas{1280, 720};
// At a size of the picture chosen by the player (#454) a list fills the window, however large. But it takes one only
// when it has more entries than lines, and enough to fill at least three quarters of the new ones (Screen::shows_more).
// Their number when it was opened counts: so the size does not change under the pointer when a restriction or another
// fleet is chosen.
class OpeningCount {
public:
    // `now`: how many entries there are, only asked the first time.
    template <class Count>
    [[nodiscard]] bool fills(std::size_t lines, std::size_t than, Count now) const {
        if (!first_) {
            first_ = now();
        }
        return *first_ > than && *first_ * 4 >= lines * 3;
    }

private:
    mutable std::optional<std::size_t> first_{};
};

// ---- the colonies list ------------------------------------------------------------------------------------------

// The added columns, in screen order: they stand between the scientists and the building column.
enum class ColonyColumn : std::uint8_t { population, morale, food, industry, pollution, science, bc };

// Columns of the colonies list on a canvas of any width.
struct ColoniesListLayout {
    // One column and its place.
    struct Column {
        ColonyColumn what = ColonyColumn::population;
        std::int32_t x = 0;  // from the line at its left to the one at its right
        std::int32_t w = 0;
    };
    std::int32_t width = 640;
    std::int32_t height = 480;
    std::int32_t name_growth = 0;                      // how much wider the name column is
    std::array<std::int32_t, 3> pop_x{101, 236, 378};  // job columns: farmers, workers, scientists
    std::array<std::int32_t, 3> pop_limit{236, 378, 512};
    std::vector<Column> columns{};
    std::int32_t queue_x = 512;
    std::int32_t queue_growth = 0;

    bool extra_sorts = false;  // Remake (#436): three more sort buttons

    // Odd or too small widths are corrected.
    [[nodiscard]] static ColoniesListLayout for_width(std::int32_t canvas_width, bool extra_sorts = false);
    [[nodiscard]] static ColoniesListLayout for_canvas(render::Size canvas, bool extra_sorts = false);
    [[nodiscard]] bool original_size() const noexcept { return width == 640 && height == 480; }

    // Rows: the sort bar and RETURN move down by down(), the boxes above them by the new lines only, the stars of the
    // small map stay in the middle of their box.
    [[nodiscard]] std::int32_t down() const noexcept { return height - 480; }
    [[nodiscard]] std::size_t rows() const noexcept;  // visible lines
    [[nodiscard]] std::int32_t boxes_down() const noexcept;
    [[nodiscard]] std::int32_t map_down() const noexcept { return boxes_down() + (down() - boxes_down()) / 2; }
    [[nodiscard]] std::int32_t bar_height() const noexcept;  // the scroll thumb's track
    [[nodiscard]] std::int32_t buy_y(std::size_t row) const noexcept;
    [[nodiscard]] std::size_t buy_picture(std::size_t row) const noexcept;  // of the original's ten
    [[nodiscard]] std::vector<RowInsert> row_inserts() const;
    // The bar holds all ten sort buttons at once; otherwise a click on its plate changes the set.
    [[nodiscard]] bool sorts_in_one_row() const noexcept;
    // Where the original's button stands on the widened bar (the background picture is cut there).
    [[nodiscard]] std::int32_t spread_sort_x(std::size_t button) const noexcept;
    // What stands right of the building text (BUY, the scroll bar, the map, the readout, RETURN) moves by this much.
    [[nodiscard]] std::int32_t extra() const noexcept { return width - 640; }
    [[nodiscard]] const Column* column(ColonyColumn what) const noexcept;
    [[nodiscard]] std::int32_t sort_x(std::size_t button) const noexcept;
    [[nodiscard]] std::vector<PictureBand> bands() const;
    // The original's help areas at their new places.
    [[nodiscard]] ScreenHelp help() const;
};
// The background at the layout's size.
[[nodiscard]] render::Framebuffer8 make_colonies_picture(const render::Sprite& picture,
                                                         const ColoniesListLayout& layout);

// ---- the planets list -------------------------------------------------------------------------------------------

// The added columns stand right of the size column.
enum class PlanetColumn : std::uint8_t { distance, special, owner };
inline constexpr std::size_t kPlanetFacts = 5;  // the original's columns: planet, climate, gravity, minerals, size

// Columns of the planets list on a canvas of any width.
struct PlanetsListLayout {
    struct Column {
        PlanetColumn what = PlanetColumn::distance;
        std::int32_t x = 0;
        std::int32_t w = 0;
    };
    std::int32_t width = 640;
    std::int32_t height = 480;
    std::array<std::int32_t, kPlanetFacts> growth{};
    std::array<std::int32_t, kPlanetFacts> centre{61, 140, 217, 311, 386};
    std::vector<Column> columns{};

    [[nodiscard]] static PlanetsListLayout for_width(std::int32_t canvas_width);
    [[nodiscard]] static PlanetsListLayout for_canvas(render::Size canvas);
    [[nodiscard]] bool original_size() const noexcept { return width == 640 && height == 480; }

    // Rows: whole new lines first, what is left makes all lines a little higher. The small map gets all new rows; what
    // stands below it moves down by down().
    [[nodiscard]] std::int32_t down() const noexcept { return height - 480; }
    [[nodiscard]] std::size_t rows() const noexcept;                           // visible lines
    [[nodiscard]] std::int32_t row_delta(std::size_t row) const noexcept;      // from the first line; rows() = the end
    [[nodiscard]] std::int32_t row_growth(std::size_t row) const noexcept;     // how much higher the line is
    [[nodiscard]] std::int32_t content_delta(std::size_t row) const noexcept;  // of what stands in the line
    [[nodiscard]] std::int32_t track() const noexcept;                         // the scroll track's length
    // Where the stars of the small map lie: with the canvas's columns, never higher than the galaxy's proportions.
    [[nodiscard]] render::Rect map_box() const noexcept;
    [[nodiscard]] std::vector<RowInsert> table_inserts() const;
    [[nodiscard]] std::vector<RowInsert> bar_inserts() const;
    [[nodiscard]] std::vector<RowInsert> panel_inserts() const;
    // The scroll bar and the panel at the right move by this much.
    [[nodiscard]] std::int32_t extra() const noexcept { return width - 640; }
    [[nodiscard]] const Column* column(PlanetColumn what) const noexcept;
    [[nodiscard]] std::vector<PictureBand> bands() const;
    [[nodiscard]] ScreenHelp help() const;
};
[[nodiscard]] render::Framebuffer8 make_planets_picture(const render::Sprite& picture, const PlanetsListLayout& layout);

}  // namespace openmoo2::ui
