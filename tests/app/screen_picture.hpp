// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Keeps what the screens show as a picture, to be looked at: into the folder OPENMOO2_SCREEN_DUMP, nothing without it.
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "openmoo2/content/paths.hpp"
#include "openmoo2/formats/png.hpp"
#include "openmoo2/ui/screen_stack.hpp"
#include "openmoo2/ui/surface.hpp"

namespace openmoo2::test {

inline void picture(ui::ScreenStack& stack, const std::string& name) {
    const std::string folder = content::environment_variable("OPENMOO2_SCREEN_DUMP");
    if (folder.empty()) {
        return;
    }
    ui::Surface surface;
    stack.draw(surface);
    const formats::Palette pal = surface.rgb_palette();
    std::vector<std::uint8_t> rgb;
    for (const std::uint8_t i : surface.pixels().pixels()) {
        rgb.insert(rgb.end(), {pal.colors[i].r, pal.colors[i].g, pal.colors[i].b});
    }
    const auto png = formats::encode_png_rgb(640, 480, rgb);
    std::ofstream(std::filesystem::path{folder} / (name + ".png"), std::ios::binary)
        .write(reinterpret_cast<const char*>(png.data()), static_cast<std::streamsize>(png.size()));
}

}  // namespace openmoo2::test
