// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The main menu's background on a canvas wider than 640 columns (issue #438, docs/design/widescreen.md "The main
// menu"): the original's painting whole in the middle, its frame round the canvas, and beside the painting our own
// space: stars and nebula in the colours measured at the painting's edge, a planet and a moon. All of it is computed
// at run time with whole numbers from a fixed start number, so it is the same picture every time and everywhere.
#include <cstdint>
#include <vector>

#include "openmoo2/formats/palette.hpp"
#include "openmoo2/render/framebuffer.hpp"
#include "openmoo2/render/geometry.hpp"

namespace openmoo2::ui {

// Whether this is the picture the layout was measured on: the same in every edition we know. Another one (a mod) keeps
// make_wide_menu_painting (wide_paintings.hpp).
[[nodiscard]] bool is_known_menu_painting(const render::Framebuffer8& painting, const formats::Palette& palette);

// Begins to compute the space on another thread, once a run. The first make_middle_menu_painting waits for it.
void prepare_menu_space(const render::Framebuffer8& painting, const formats::Palette& palette);

// The background of `width` columns (even, 640 or more) without the monitor. `painting` is a known one.
[[nodiscard]] render::Framebuffer8 make_middle_menu_painting(const render::Framebuffer8& painting,
                                                             const formats::Palette& palette, std::int32_t width);

// Which pixels of a 640x480 `picture` of the opening show the monitor: what differs from the bare `painting`, with the
// enclosed pixels that are equal by chance. Row by row; empty when a size is another one.
[[nodiscard]] std::vector<bool> menu_monitor_pixels(const render::Framebuffer8& painting,
                                                    const render::Framebuffer8& picture);

// Lays the monitor over a wide background, at its place at the right edge: what `picture` (one of the opening) shows
// other than the bare `painting`, with the enclosed pixels that are equal by chance.
void put_menu_monitor(render::Framebuffer8& wide, const render::Framebuffer8& painting,
                      const render::Framebuffer8& picture);

// The squares round planet and moon on a canvas of this width, empty when there is no room for them.
struct MenuWorlds {
    render::Rect planet{};
    render::Rect moon{};
};
[[nodiscard]] MenuWorlds menu_worlds(std::int32_t width) noexcept;

}  // namespace openmoo2::ui
