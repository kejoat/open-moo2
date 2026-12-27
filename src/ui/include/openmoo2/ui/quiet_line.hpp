// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The quiet line (#1053, Remake): names a key or the second use of a button beside it, in calm blue letters without a
// box. Small letters of the player's fonts; with "Larger boxes" the largest ones that still have room.
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/render/geometry.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/ui/surface.hpp"

namespace openmoo2::ui {

// How it is written in a place: the font and the lines, in the codes of the fonts. No lines = it has no room.
struct QuietText {
    std::size_t font = 1;
    std::int32_t pitch = 0;
    std::vector<std::string> lines{};
};
// Several lines are about equally long. `large`: begin with the largest letters. In the smallest font a word may be
// wider than the place: then none.
[[nodiscard]] QuietText quiet_text(const render::FontSet& fonts, std::string_view utf8, render::Size room, bool large);

// Draws it in the middle of `room`: the lines end `lift` rows above its lower edge, fewer when they need the rows.
void draw_quiet_line(Surface& surface, const render::FontSet& fonts, std::string_view utf8, render::Rect room,
                     std::int32_t lift = 0);

}  // namespace openmoo2::ui
