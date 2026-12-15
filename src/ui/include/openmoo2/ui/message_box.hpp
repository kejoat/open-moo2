// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The original's warning box (a picture of the player's own data with a centred paragraph, drawn over a screen): the
// picture is remapped to the screen palette with the original's colour search, the text uses colours of the remapped
// ramp (docs/re/planets-list.md "Warning box"). The remake draws it for a map star without listed planets; other box
// kinds (message with CLOSE, confirmation with YES / NO) are not modelled.
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/formats/palette_entry.hpp"
#include "openmoo2/render/geometry.hpp"
#include "openmoo2/render/sprite.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/surface.hpp"

namespace openmoo2::ui {

inline constexpr render::Point kWarningBoxAt{154, 144};  // the picture's top-left corner (331 x 191)
inline constexpr std::size_t kWarningBoxFrames = 7;      // the lights step 0..6 and back, one frame per pass

struct WarningBoxArt {
    std::vector<std::shared_ptr<const render::Sprite>> frames{};  // remapped to the screen palette
    std::array<std::uint8_t, formats::kFontColourSlots> text_colours{};
};

// `screen_palette` is the palette the box is drawn on; `base_colour` the first colour of the text ramp in the picture's
// own palette (the original takes it from a table by the screen; 0xC0 on the planets list).
[[nodiscard]] Expected<std::shared_ptr<const WarningBoxArt>, std::string> load_warning_box_art(
    Assets& assets, const formats::Vga6Palette& screen_palette, std::uint8_t base_colour = 0xC0);

// Draws the box at kWarningBoxAt in light frame `frame` with `text` centred in it.
void draw_warning_box(Surface& surface, const WarningBoxArt& art, const render::FontSet& fonts, std::string_view text,
                      std::size_t frame);

}  // namespace openmoo2::ui
