// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The colonies list and the planets list on a canvas wider than 640 columns (issue #164, docs/design/widescreen.md):
// where every part of the original's screens goes, the columns that are added, and how the background pictures are
// continued. The pictures are cut at plain places; the gaps are filled with columns of the same picture, and a new
// table column is put together from the parts of an original one. At 640 columns everything is the original's.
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
    std::int32_t name_growth = 0;                      // how much wider the name column is
    std::array<std::int32_t, 3> pop_x{101, 236, 378};  // job columns: farmers, workers, scientists
    std::array<std::int32_t, 3> pop_limit{236, 378, 512};
    std::vector<Column> columns{};
    std::int32_t queue_x = 512;
    std::int32_t queue_growth = 0;

    bool extra_sorts = false;  // Remake (#436): three more sort buttons

    // Odd or too small widths are corrected.
    [[nodiscard]] static ColoniesListLayout for_width(std::int32_t canvas_width, bool extra_sorts = false);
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
    std::array<std::int32_t, kPlanetFacts> growth{};
    std::array<std::int32_t, kPlanetFacts> centre{61, 140, 217, 311, 386};
    std::vector<Column> columns{};

    [[nodiscard]] static PlanetsListLayout for_width(std::int32_t canvas_width);
    // The scroll bar and the panel at the right move by this much.
    [[nodiscard]] std::int32_t extra() const noexcept { return width - 640; }
    [[nodiscard]] const Column* column(PlanetColumn what) const noexcept;
    [[nodiscard]] std::vector<PictureBand> bands() const;
    [[nodiscard]] ScreenHelp help() const;
};

}  // namespace openmoo2::ui
