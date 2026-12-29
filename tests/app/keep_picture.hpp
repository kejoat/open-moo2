// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Writes a picture of a test for looking at it. Only into a folder the caller names: it shows the player's own data.
#include <cstdint>
#include <filesystem>
#include <fstream>

#include "openmoo2/formats/palette_entry.hpp"
#include "openmoo2/render/framebuffer.hpp"

namespace openmoo2::test {

// A PPM file, three bytes a dot.
inline void keep_picture(const std::filesystem::path& file, const render::Framebuffer8& picture,
                         const formats::Vga6Palette& colours) {
    constexpr int kFullLight = 4;  // from the palette's 0..63 to a byte
    std::ofstream out(file, std::ios::binary);
    out << "P6\n" << picture.width() << " " << picture.height() << "\n255\n";
    for (const std::uint8_t p : picture.pixels()) {
        const formats::Vga6& c = colours.at(p);
        for (const std::uint8_t v : {c.r, c.g, c.b}) {
            out.put(static_cast<char>(v * kFullLight));
        }
    }
}

}  // namespace openmoo2::test
