// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Two small parts the colonies list and the colony screen share (docs/re/colonies-list.md "Morale", "Colony without
// farming"): the row of morale faces and the text in the farmers' row of a colony whose planet grows no food.
#include <cstdint>
#include <string_view>

#include "openmoo2/render/geometry.hpp"
#include "openmoo2/render/paragraph.hpp"
#include "openmoo2/render/sprite.hpp"
#include "openmoo2/ui/surface.hpp"

namespace openmoo2::ui {

// The morale row of the colony screen.
struct MoraleFaces {
    std::int32_t count = 0;  // 0 .. 20
    bool good = true;
};
// `morale` = colony byte +7 (steps of 5 %): one face per two steps. The governments 6 and 7 have no morale.
[[nodiscard]] MoraleFaces morale_faces(std::int8_t morale, std::uint8_t government) noexcept;

// The step between the pictures of a row from `start` that may not pass `limit` (the game's squeeze of its icon rows).
[[nodiscard]] std::int32_t squeezed_step(std::int32_t start, std::int32_t limit, std::int32_t pitch,
                                         std::int32_t count) noexcept;

// Draws the row, squeezed up to `limit`.
void draw_morale_faces(Surface& surface, const render::Sprite& face, std::int32_t count, render::Point at,
                       std::int32_t limit, std::int32_t pitch = 30);

// E string of the text of a colony whose planet grows no food.
inline constexpr std::size_t kNoFarmingText = 0x183;
// The text centred line by line in `box`, squeezed to its height; `style` holds font 3 and the screen's text colours.
void draw_no_farming_text(Surface& surface, const render::FontSet& fonts, const render::ParagraphStyle& style,
                          std::string_view text, const render::Rect& box);

}  // namespace openmoo2::ui
