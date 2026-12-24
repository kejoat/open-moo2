// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// What stands left and right of a painted scene in a wide window (issue #618, docs/design/widescreen.md "The painted
// scenes"): the room goes on. Not used by the game yet: the owner chooses the look first.
// For every pixel beside the painting this computes the place of the painting its colour comes from and how much light
// it gets. The project holds only these measures of the rooms, never a picture; the colours are the painting's of the
// moment, so flickering light and fades go on at the sides.
#include <array>
#include <cstdint>
#include <vector>

#include "openmoo2/formats/palette.hpp"
#include "openmoo2/render/framebuffer.hpp"
#include "openmoo2/render/geometry.hpp"

namespace openmoo2::ui {

// The painted rooms. The invaders' scene has two: the cave seen from afar, then the room behind the speaker.
enum class PaintedScene : std::uint8_t { council, audience, news, invaders_cave, invaders_room };

// Where the colour of one pixel comes from.
struct SidePixel {
    std::array<std::int16_t, 2> at{};      // column and row of the painting in 1/32 pixel
    std::array<std::int16_t, 2> second{};  // another place mixed in, for soft joints
    std::uint8_t share = 0;                // of the second place, 255 = all of it
    std::array<std::uint8_t, 3> light{};   // per colour, 128 = as painted
};

// Both sides, `columns` wide each: rows one after the other, the pixel beside the painting first.
struct SceneSides {
    std::int32_t columns = 0;
    std::vector<SidePixel> left{};
    std::vector<SidePixel> right{};
};

// Carries the room on by `columns` (0..kMaxSceneSide) at both sides. `bare` is the painting (640x480) without anybody
// who moves and without texts; it is only looked at to join lines and light. The same input gives the same result.
inline constexpr std::int32_t kMaxSceneSide = 640;
[[nodiscard]] SceneSides make_scene_sides(PaintedScene scene, const render::Framebuffer8& bare,
                                          const formats::Palette& palette, std::int32_t columns);

// Draws the sides into `stage` round `hole`, the place of the painting (480 rows). `painting` gives the colours; the
// palette holds a fade already. Does nothing when the sizes do not fit.
void draw_scene_sides(render::Rgba32Image& stage, render::Rect hole, const render::Framebuffer8& painting,
                      const formats::Palette& palette, const SceneSides& sides);

}  // namespace openmoo2::ui
