// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The main menu, the score screen and the hall of fame on a canvas wider than 640 columns (issue #164,
// docs/design/widescreen.md): where their parts stand and how the player's own pictures are continued. At 640 columns
// everything is the original's.
#include <cstdint>

#include "openmoo2/render/framebuffer.hpp"
#include "openmoo2/render/geometry.hpp"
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

// Both statues stay at the edges of the canvas; the field between them becomes wider.
struct ScorePlaces {
    std::int32_t width = kScreenSize.w;
    [[nodiscard]] static ScorePlaces for_width(std::int32_t canvas_width) noexcept;
    [[nodiscard]] std::int32_t extra() const noexcept { return width - kScreenSize.w; }
    // The lines of the score grow up to this many columns, as longer rows of dots are hard to follow, and stand in the
    // middle of the field.
    static constexpr std::int32_t kMostGrowth = 200;
    [[nodiscard]] std::int32_t growth() const noexcept { return extra() < kMostGrowth ? extra() : kMostGrowth; }
    [[nodiscard]] std::int32_t left() const noexcept { return 144 + (extra() - growth()) / 2; }
    [[nodiscard]] std::int32_t right() const noexcept { return left() + 356 + growth(); }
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
};
// `table`: the picture has the hall of fame's table in its field, the score's is empty.
[[nodiscard]] render::Framebuffer8 make_wide_score_background(const render::Framebuffer8& picture,
                                                              const ScorePlaces& places, bool table);

}  // namespace openmoo2::ui
