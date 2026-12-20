// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Pictures of the import screen for the tests that look at its states (#292): written as PNG at 640x480 and 1280x720
// when OPENMOO2_PICTURES_DIR names a folder (the pictures hold only made-up copies, no game data), else nothing
// happens.
#pragma once
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "openmoo2/app/import_screen.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/formats/png.hpp"
#include "openmoo2/render/scaling.hpp"

namespace openmoo2::test {

inline void import_picture(app::ImportScreen& screen, const std::string& name, Language language) {
    const std::string dir = content::environment_variable("OPENMOO2_PICTURES_DIR");
    if (dir.empty()) {
        return;
    }
    ui::Surface surface;
    screen.draw(surface);
    const formats::Palette pal = surface.rgb_palette();
    for (const render::Size window : {render::Size{640, 480}, render::Size{1280, 720}}) {
        const render::ScalingSettings scaling{.mode = render::AspectMode::fit, .fixed_size = render::kClassicSize};
        const render::Presentation p = render::compute_presentation(window, scaling);
        std::vector<std::uint8_t> rgb(static_cast<std::size_t>(window.w) * static_cast<std::size_t>(window.h) * 3, 0);
        for (std::int32_t y = 0; y < p.dest.h; ++y) {
            for (std::int32_t x = 0; x < p.dest.w; ++x) {
                const std::int32_t sx = x * p.logical.w / p.dest.w;
                const std::int32_t sy = y * p.logical.h / p.dest.h;
                const auto idx = surface.pixels().at({sx, sy});
                const std::size_t at = (static_cast<std::size_t>(p.dest.y + y) * static_cast<std::size_t>(window.w) +
                                        static_cast<std::size_t>(p.dest.x + x)) *
                                       3;
                rgb[at] = pal.colors[idx].r;
                rgb[at + 1] = pal.colors[idx].g;
                rgb[at + 2] = pal.colors[idx].b;
            }
        }
        const auto png =
            formats::encode_png_rgb(static_cast<std::uint32_t>(window.w), static_cast<std::uint32_t>(window.h), rgb);
        const std::filesystem::path file =
            std::filesystem::path(dir) / (name + (language == Language::german ? "-de-" : "-en-") +
                                          std::to_string(window.w) + "x" + std::to_string(window.h) + ".png");
        std::filesystem::create_directories(file.parent_path());
        std::ofstream(file, std::ios::binary)
            .write(reinterpret_cast<const char*>(png.data()), static_cast<std::streamsize>(png.size()));
    }
}

}  // namespace openmoo2::test
