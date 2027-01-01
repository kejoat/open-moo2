// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The original's mouse pointer (docs/re/mouse-pointer.md): 20 images of 24x24 pixels stored with each palette of the
// font archive (formats::PaletteEntry::cursors). A screen asks for a cursor *number* 1..20 (image number - 1, the
// value the original keeps in its mouse-field tables), 0 = no pointer. The pointer is an overlay of the displayed
// frame: top-left corner at the mouse position (no hot-spot offset), index 0 transparent, clipped at the edge.
// The point that counts is that corner too, but in a battle, where it is the middle of the picture.
#include <cstdint>
#include <memory>
#include <string_view>

#include "openmoo2/formats/palette_entry.hpp"
#include "openmoo2/render/framebuffer.hpp"
#include "openmoo2/render/geometry.hpp"
#include "openmoo2/render/pointer_film.hpp"
#include "openmoo2/render/sprite.hpp"

namespace openmoo2::ui {

class Assets;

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

// Whether the set of a screen has a picture under this number; some are empty.
[[nodiscard]] bool has_pointer_picture(const formats::PaletteEntry& images, int number) noexcept;

// Draws cursor `number` (1..kPointerCount) of `images` with its top-left corner at `at` (target pixels; parts outside
// the target are cut). Returns false and draws nothing for a number outside 1..kPointerCount.
bool draw_pointer(render::Framebuffer8& target, const formats::PaletteEntry& images, int number,
                  render::Point at) noexcept;
// The same in another size (Remake, #2425): `percent` of the picture, with whole pixels. The point `hot` right and down
// from `at` is the one that clicks (Screen::pointer_hot); it shows the same dot of the picture at every size.
// `thin_lines`: a smaller picture keeps the rows and columns with the rarest colours, so the hands of the clock stay
// (#2602); else those at even distances.
bool draw_pointer(render::Framebuffer8& target, const formats::PaletteEntry& images, int number, render::Point at,
                  int percent, std::int32_t hot, bool thin_lines = false) noexcept;

// In the Remake the original's 24 dots take the room of a drawing of our own at every size (#2818). For a screen that
// draws a question into its picture with whole dots: the percent of it for the size the player has chosen. Never fewer
// dots than it has, or nobody can read the word any more.
[[nodiscard]] constexpr int original_pointer_percent(int chosen) noexcept {
    constexpr auto kSide = static_cast<int>(formats::kCursorSize);
    const int percent = (chosen * render::kPointerDots + kSide - 1) / kSide;
    return percent < 100 ? 100 : percent;
}

// The pointer of a screen (docs/re/mouse-pointer.md "The pictures of each screen"). Most take the images of one of the
// palettes of the font archive; others have a small picture of their own, which stands here for every number. nullptr
// (logged) when the data has none: the screen goes on without a pointer of its own.
[[nodiscard]] std::shared_ptr<const formats::PaletteEntry> pointer_from(const render::Sprite& picture);
[[nodiscard]] std::shared_ptr<const formats::PaletteEntry> pointer_of_palette(Assets& assets, std::size_t palette);
[[nodiscard]] std::shared_ptr<const formats::PaletteEntry> pointer_of_picture(Assets& assets, std::string_view archive,
                                                                              std::size_t entry);

}  // namespace openmoo2::ui
