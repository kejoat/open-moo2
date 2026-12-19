// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// A planet's landscape continued beyond its 640 columns (issue #164, docs/design/widescreen.md "The colony screen").
// The same picture goes on at both sides, moved sideways by kLandscapeStepMin .. kLandscapeStepMax columns: a place
// keeps its row, so its distance, its size and its light stay right. The copies are not joined along a straight line
// but along the winding cut on which the two pictures differ least, and the copy takes over the shade of the ground at
// the cut. Nothing is stretched, blurred or turned around, and no colour is used that the picture does not have.
#include <array>
#include <cstdint>

#include "openmoo2/formats/palette_entry.hpp"
#include "openmoo2/render/geometry.hpp"
#include "openmoo2/render/sprite.hpp"
#include "openmoo2/ui/surface.hpp"

namespace openmoo2::ui {

inline constexpr std::int32_t kLandscapeStepMin = 440;
inline constexpr std::int32_t kLandscapeStepMax = 584;
// New columns at each side: the build screen's landscape begins up to 415 columns from the canvas's edge. Not more than
// the smallest step, or a copy would need columns the picture has not.
inline constexpr std::int32_t kLandscapeRoom = 440;
static_assert(kLandscapeRoom <= kLandscapeStepMin);

// How the copies join: in row y the picture shows its own columns cut[y] - step .. cut[y] - 1.
struct LandscapeJoin {
    std::int32_t step = kLandscapeStepMax;
    std::array<std::int32_t, static_cast<std::size_t>(kScreenSize.h)> cut{};
};
[[nodiscard]] LandscapeJoin join_landscape(const render::Sprite& picture, const formats::Vga6Palette& palette);

// The continued picture, 640 + 2 * kLandscapeRoom columns; column kLandscapeRoom is the original's column 0. The sky
// stays a hole. `palette` is the screen palette the picture is shown with.
[[nodiscard]] render::Sprite continue_landscape(const render::Sprite& picture, const formats::Vga6Palette& palette);

}  // namespace openmoo2::ui
