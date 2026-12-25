// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The original's mouse pointer (docs/re/mouse-pointer.md): 20 images of 24x24 pixels stored with each palette of the
// font archive (formats::PaletteEntry::cursors). A screen asks for a cursor *number* 1..20 (image number - 1, the
// value the original keeps in its mouse-field tables), 0 = no pointer. The pointer is an overlay of the displayed
// frame: top-left corner at the mouse position (no hot-spot offset), index 0 transparent, clipped at the edge.
// The point that counts is that corner too, but in a battle, where it is the middle of the picture.
#include <cstdint>

#include "openmoo2/formats/palette_entry.hpp"
#include "openmoo2/render/framebuffer.hpp"
#include "openmoo2/render/geometry.hpp"

namespace openmoo2::ui {

inline constexpr int kPointerNone = 0;    // no pointer drawn
inline constexpr int kPointerNormal = 1;  // the default of every screen seen so far
inline constexpr int kPointerNo = 2;      // nothing to choose here
inline constexpr int kPointerFrom = 17;   // a first star is to be clicked
inline constexpr int kPointerTo = 18;     // a goal is to be clicked
// From the mouse position to the point that counts, right and down: the battle's pictures, and the system's own
// pointer, whose tip is the mouse position (#1091). In pixels of the picture, as every position a screen gets.
inline constexpr std::int32_t kBattlePointerHot = 12;
inline constexpr std::int32_t kSystemPointerHot = 0;
inline constexpr int kPointerCount = static_cast<int>(formats::kCursorCount);

// Where the original draws the picture at the pointer (Classic, #1018): it begins at an even column, so at an odd one
// it stands one pixel to the left. Rows stay, and a click counts at the true place.
[[nodiscard]] constexpr render::Point original_pointer_place(render::Point mouse) noexcept {
    return {mouse.x - (mouse.x & 1), mouse.y};
}

// Draws cursor `number` (1..kPointerCount) of `images` with its top-left corner at `at` (target pixels; parts outside
// the target are cut). Returns false and draws nothing for a number outside 1..kPointerCount.
bool draw_pointer(render::Framebuffer8& target, const formats::PaletteEntry& images, int number,
                  render::Point at) noexcept;

}  // namespace openmoo2::ui
