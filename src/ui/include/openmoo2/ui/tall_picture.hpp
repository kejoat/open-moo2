// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Pictures with more than 480 rows (issue #438, docs/design/tall-screens.md): a picture is cut at plain rows and the
// gap is filled with rows of the same picture, nothing is scaled. The partner of ColumnInsert and PictureBand
// (ui/wide_lists.hpp) with rows and columns exchanged; the tall picture is made from the wide one. Drawing, clicks and
// help areas take their places from the same cuts.
#include <cstdint>
#include <span>
#include <vector>

#include "openmoo2/render/framebuffer.hpp"
#include "openmoo2/render/geometry.hpp"
#include "openmoo2/render/sprite.hpp"
#include "openmoo2/ui/help_areas.hpp"
#include "openmoo2/ui/surface.hpp"

namespace openmoo2::ui {

// `count` new rows before row `before`, filled with the rows first .. last - 1, repeated. They are counted back from
// the cut: the last new row is always last - 1, so a pattern that goes on at the cut has no step there.
struct RowInsert {
    std::int32_t before = 0;
    std::int32_t first = 0;
    std::int32_t last = 1;
    std::int32_t count = 0;
};
// The columns left .. right - 1 and their insertions, ordered by `before`.
struct PictureZone {
    std::int32_t left = 0;
    std::int32_t right = 0;
    std::vector<RowInsert> inserts{};
};

// The picture's row for every row of the taller one; `height` = rows of the picture.
[[nodiscard]] std::vector<std::int32_t> inserted_rows(std::span<const RowInsert> inserts, std::int32_t height);
// `zones` cover all columns of the picture; `height` is the height they all give. Without new rows the picture itself.
[[nodiscard]] render::Framebuffer8 make_tall_picture(const render::Framebuffer8& picture,
                                                     std::span<const PictureZone> zones, std::int32_t height);

// How many new rows lie above a row of the original picture: it moves down by as many.
[[nodiscard]] std::int32_t row_shift(std::span<const RowInsert> inserts, std::int32_t row) noexcept;
// A button or help area at its new place; one with a cut inside grows.
[[nodiscard]] render::Rect tall_rect(render::Rect rect, std::span<const RowInsert> inserts) noexcept;
void tall_area(HelpArea& area, std::span<const RowInsert> inserts) noexcept;
// Rows first .. last - 1 (one period of a pattern) before row `before`, begun with `first`: the pattern goes on from
// above without a step and what stands below the cut moves.
void add_continued_rows(std::vector<RowInsert>& out, RowInsert rows);
// A picture with holes and one cut (rows of the sprite), made taller while it is drawn. Leaves no clip.
void draw_tall_sprite(Surface& surface, const render::Sprite& sprite, render::Point at, const RowInsert& insert);

}  // namespace openmoo2::ui
