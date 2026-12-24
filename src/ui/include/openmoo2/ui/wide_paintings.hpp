// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The main menu, the score screen and the hall of fame on a canvas wider than 640 columns (issue #164,
// docs/design/widescreen.md), the last two also on a taller one (issue #544, docs/design/tall-screens.md): where their
// parts stand and how the player's own pictures are continued. At 640x480 everything is the original's.
#include <cstdint>

#include "openmoo2/render/framebuffer.hpp"
#include "openmoo2/render/geometry.hpp"
#include "openmoo2/render/scaling.hpp"
#include "openmoo2/ui/help_areas.hpp"
#include "openmoo2/ui/surface.hpp"

namespace openmoo2::ui {

// ---- main menu --------------------------------------------------------------------------------------------------

// The menu goes to the right edge. The painting stands whole in the middle (menu_space.hpp); one we do not know is cut:
// title and ships keep their place at the left edge, the station goes with the menu.
struct MainMenuPlaces {
    std::int32_t width = kScreenSize.w;
    bool middle = false;  // the painting stands in the middle
    [[nodiscard]] static MainMenuPlaces for_width(std::int32_t canvas_width) noexcept;
    [[nodiscard]] std::int32_t extra() const noexcept { return width - kScreenSize.w; }
    // The buttons and the version stand at the original's place plus this, the credits with the ships.
    [[nodiscard]] std::int32_t menu_x() const noexcept { return extra(); }
    [[nodiscard]] std::int32_t credits_x() const noexcept { return middle ? extra() / 2 : 0; }
    [[nodiscard]] ScreenHelp help() const;
};
// The first column of `y` that belongs to the station; the ships and the nebula are left of it.
[[nodiscard]] std::int32_t menu_painting_cut(std::int32_t y) noexcept;
// The painting in two parts, with more of its own space between them, in a wider frame. `picture` is what the parts
// show (640x480, the menu's screen or only the painting), `painting` the bare painting, whose stars fill the space.
[[nodiscard]] render::Framebuffer8 make_wide_menu_painting(const render::Framebuffer8& picture,
                                                           const render::Framebuffer8& painting, std::int32_t width);

// ---- score and hall of fame -------------------------------------------------------------------------------------

// With more rows than this the spaces are larger than what they part.
inline constexpr render::Size kScoreLargestCanvas{render::kMaxWideWidth, 600};

// Both statues stay at the edges of the canvas; the field between them becomes wider and higher.
struct ScorePlaces {
    std::int32_t width = kScreenSize.w;
    std::int32_t height = kScreenSize.h;
    [[nodiscard]] static ScorePlaces for_width(std::int32_t canvas_width) noexcept;
    [[nodiscard]] static ScorePlaces for_canvas(render::Size canvas) noexcept;
    [[nodiscard]] std::int32_t extra() const noexcept { return width - kScreenSize.w; }
    [[nodiscard]] std::int32_t down() const noexcept { return height - kScreenSize.h; }
    // The lines of the score grow up to this many columns, as longer rows of dots are hard to follow, and stand in the
    // middle of the field.
    static constexpr std::int32_t kMostGrowth = 200;
    [[nodiscard]] std::int32_t growth() const noexcept { return extra() < kMostGrowth ? extra() : kMostGrowth; }
    [[nodiscard]] std::int32_t left() const noexcept { return 144 + (extra() - growth()) / 2; }
    [[nodiscard]] std::int32_t right() const noexcept { return left() + 356 + growth(); }
    // Column of the picture of eliminated empire `n` of `count`. Up to eight stand 44 apart, as in the original. More
    // (Remake) fill the line: where it is too short they lie on each other like cards, date and most of the face free.
    [[nodiscard]] std::int32_t eliminated_x(std::int32_t n, std::int32_t count) const noexcept {
        constexpr std::int32_t kPitch = 44, kPicture = 43, kInOriginal = 8;
        const std::int32_t way = right() - left() + 4 - kPicture;
        return left() - 4 + (count <= kInOriginal || way >= (count - 1) * kPitch ? n * kPitch : way * n / (count - 1));
    }
    // The hall of fame: by how much the columns of the table are wider.
    [[nodiscard]] std::int32_t leader_growth() const noexcept { return extra() * 45 / 100; }
    [[nodiscard]] std::int32_t race_growth() const noexcept { return extra() * 20 / 100; }
    [[nodiscard]] std::int32_t level_growth() const noexcept { return extra() * 20 / 100; }
    [[nodiscard]] std::int32_t points_growth() const noexcept {
        return extra() - leader_growth() - race_growth() - level_growth();
    }
    [[nodiscard]] std::int32_t race_x() const noexcept { return 292 + leader_growth(); }
    [[nodiscard]] std::int32_t level_x() const noexcept { return 364 + leader_growth() + race_growth(); }
    [[nodiscard]] std::int32_t points_right() const noexcept { return 501 + extra(); }
    // The new rows are shared out evenly: how many are used up after `n` of `parts`.
    [[nodiscard]] std::int32_t rows_after(std::int32_t n, std::int32_t parts) const noexcept {
        return down() * n / parts;
    }
    // The hall of fame: by how much line `n` (0..9) of the table is higher, and how many of these rows lie above its
    // text, so that it stands in the middle.
    static constexpr std::int32_t kLines = 10;
    [[nodiscard]] std::int32_t line_growth(std::int32_t n) const noexcept {
        return rows_after(n + 1, kLines) - rows_after(n, kLines);
    }
    [[nodiscard]] std::int32_t line_top_growth(std::int32_t n) const noexcept { return line_growth(n) / 2; }
    // The row at which the text of line `n` begins.
    [[nodiscard]] std::int32_t line_y(std::int32_t n) const noexcept {
        return 135 + 29 * n + rows_after(n, kLines) + line_top_growth(n);
    }
};
// `table`: the picture has the hall of fame's table in its field, the score's is empty.
[[nodiscard]] render::Framebuffer8 make_wide_score_background(const render::Framebuffer8& picture,
                                                              const ScorePlaces& places, bool table);
// The same with more columns and rows.
[[nodiscard]] render::Framebuffer8 make_large_score_background(const render::Framebuffer8& picture,
                                                               const ScorePlaces& places, bool table);

}  // namespace openmoo2::ui
