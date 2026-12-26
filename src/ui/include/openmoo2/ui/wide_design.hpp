// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The ship design screen on a canvas wider than 640 columns (issue #164, docs/design/widescreen.md): where its parts
// go, the two columns that are added to the weapon table, and how the background picture is continued. At 640 columns
// everything is the original's. More than 480 rows (#505) make the lists of weapons and special systems longer.
#include <cstdint>
#include <optional>
#include <vector>

#include "openmoo2/render/sprite.hpp"
#include "openmoo2/ui/help_areas.hpp"
#include "openmoo2/ui/tall_picture.hpp"

namespace openmoo2::ui {

inline constexpr render::Size kDesignLargest{1280, 720};

// By how much the original's positions move: the drawing, the mouse and the help read the same one.
struct DesignPlaces {
    std::int32_t width = 640;
    std::int32_t height = 480;
    // The weapon table: how much wider the names, each column of figures and the modifications are, and whether cost
    // and space of all weapons of a row have columns of their own.
    std::int32_t names = 0;
    std::int32_t figures = 0;
    std::int32_t mods = 0;
    bool totals = false;

    // Odd or too small widths are corrected.
    [[nodiscard]] static DesignPlaces for_width(std::int32_t canvas_width) noexcept;
    [[nodiscard]] static DesignPlaces for_canvas(render::Size canvas) noexcept;
    [[nodiscard]] bool original_size() const noexcept { return width == 640 && height == 480; }
    // New rows: the box of the weapons gets half of them, the special systems below it move by that; the bottom row
    // moves by all.
    [[nodiscard]] std::int32_t down() const noexcept { return height - 480; }
    [[nodiscard]] std::int32_t specials_y() const noexcept { return down() / 2; }
    [[nodiscard]] std::vector<RowInsert> inserts() const;
    [[nodiscard]] std::int32_t extra() const noexcept { return width - 640; }

    // The panels: name field, ship picture and size list keep their place; both text panels become wider.
    [[nodiscard]] std::int32_t shield_x() const noexcept { return extra() / 2; }
    [[nodiscard]] std::int32_t right_x() const noexcept { return extra(); }
    // The lines that invite to fill a slot, and the title.
    [[nodiscard]] std::int32_t middle() const noexcept { return extra() / 2; }
    // Weapon table: the columns of figures (0 damage, 1 arc, 2 cost, 3 space) and the modifications.
    [[nodiscard]] std::int32_t figure_x(std::int32_t column) const noexcept {
        return names + figures * column + figures / 2;
    }
    [[nodiscard]] std::int32_t mods_x() const noexcept { return extra() - mods / 2; }
    // Centre of an added column: 0 the cost, 1 the space of all weapons of a row.
    [[nodiscard]] std::int32_t total_x(std::int32_t column) const noexcept;
    // Special systems: the descriptions.
    [[nodiscard]] std::int32_t descriptions_x() const noexcept;
    // The bottom row: both plates become wider, the buttons stand at the right with more room between them.
    [[nodiscard]] std::int32_t plate() const noexcept;
    [[nodiscard]] std::int32_t free_x() const noexcept;  // the plate with the free space
    [[nodiscard]] std::int32_t clear_x() const noexcept;
    [[nodiscard]] std::int32_t cancel_x() const noexcept;
    [[nodiscard]] std::int32_t build_x() const noexcept { return extra(); }
    // The upper left corner of FILL with its metal rim (kDesignFillPart), left of CLEAR (#1053): from 800 columns on,
    // where the plate with the free space leaves room for it.
    [[nodiscard]] std::optional<render::Point> fill_at() const noexcept;

    // The original's help areas at their new places; the boxes over the screen stand in its middle.
    [[nodiscard]] ScreenHelp help(std::size_t weapons, std::size_t specials) const;
    [[nodiscard]] ScreenHelp box_help(ScreenHelp box) const;

    friend bool operator==(const DesignPlaces&, const DesignPlaces&) = default;
};

// CLEAR with its metal rim on the original's background, from which FILL is made, and the button inside the rim.
inline constexpr render::Rect kDesignFillPart{371, 438, 75, 31};
inline constexpr render::Rect kDesignFillButton{3, 5, 68, 23};

// The background in the layout's size. Its holes stay holes.
[[nodiscard]] render::Sprite make_wide_design_background(const render::Sprite& background, const DesignPlaces& places);

}  // namespace openmoo2::ui
