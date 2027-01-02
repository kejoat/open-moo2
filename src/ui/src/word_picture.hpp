// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// A word in our own lettering on a piece of the original's metal, as a picture (Remake): for the buttons of the race
// choice (race_words.cpp) and of the ship design screen (button_words.cpp).
#include <array>
#include <cstdint>
#include <memory>

#include "openmoo2/formats/palette_entry.hpp"
#include "openmoo2/render/geometry.hpp"
#include "openmoo2/render/sprite.hpp"
#include "openmoo2/ui/lettering.hpp"
#include "openmoo2/ui/native_look.hpp"

namespace openmoo2::ui {

// The colours the letters may use: those the painted pictures use. An entry that is only near in colour could turn into
// another one with the next palette. `palette` holds a permitted colour everywhere.
struct SafeColours {
    formats::Vga6Palette palette{};
    std::array<std::uint8_t, 256> entry{};
};
// The entries a picture uses, added to `used`; the see-through one does not count.
void add_used(std::array<bool, 256>& used, const PixelImage& picture);
// `shown`: the palette the picture is shown with.
[[nodiscard]] SafeColours safe_colours(const std::array<bool, 256>& used, const formats::Vga6Palette& shown);

// The ground (nothing = see-through) with a word on it; `at` = the upper left corner of the capitals.
[[nodiscard]] std::shared_ptr<const render::Sprite> written(const PixelImage& ground, const LetterWord& word,
                                                            const LetterLook& look, render::Point at,
                                                            const SafeColours& colours);

}  // namespace openmoo2::ui
