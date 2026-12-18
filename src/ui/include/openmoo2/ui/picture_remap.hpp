// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Remapped drawing (picture_remap_palette_create 0x133d16): a picture made for another palette gets the closest colours
// of the screen's palette.
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

#include "openmoo2/formats/palette_entry.hpp"
#include "openmoo2/formats/picture.hpp"
#include "openmoo2/render/sprite.hpp"
#include "openmoo2/ui/colour_finder.hpp"

namespace openmoo2::ui {

using PictureRemap = std::array<std::uint8_t, 256>;

// `part` = the palette part the picture was made for; colours outside it stay.
[[nodiscard]] inline PictureRemap make_picture_remap(const std::optional<formats::PalettePart>& part,
                                                     const formats::Vga6Palette& screen) {
    PictureRemap remap{};
    for (std::size_t i = 0; i < remap.size(); ++i) {
        remap[i] = static_cast<std::uint8_t>(i);
    }
    if (!part) {
        return remap;
    }
    const ColourFinder finder(screen);
    for (std::size_t i = 0; i < part->colours.size() && part->start + i < remap.size(); ++i) {
        remap[part->start + i] = finder.closest(part->colours[i]);
    }
    return remap;
}

[[nodiscard]] inline render::Sprite remapped_sprite(const render::Sprite& sprite, const PictureRemap& remap) {
    render::Sprite copy = sprite;
    for (std::uint8_t& value : copy.bytes) {
        value = remap[value];
    }
    return copy;
}

}  // namespace openmoo2::ui
