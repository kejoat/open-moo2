// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// For looking at one failing screen case (issue #231): with OPENMOO2_SCREEN_DUMP=<folder> the data-gated screen tests
// write our picture (`<capture name>.ours.png`) and a map of the differing pixels (`<capture name>.diff.png`: red
// where ours differs from the capture, dimmed capture elsewhere) next to each other. Never used by the suite.
#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "openmoo2/content/paths.hpp"
#include "openmoo2/formats/palette.hpp"
#include "openmoo2/formats/png.hpp"

namespace openmoo2::test {

// `surface` needs pixels().at({x, y}); `pal` is the 256-entry palette of the picture; `capture` is 640x480.
template <class Surface>
void dump_screen_case(const std::string& capture_path, const Surface& surface, const formats::Palette& pal,
                      const formats::RgbImage& capture) {
    const std::string dir = content::environment_variable("OPENMOO2_SCREEN_DUMP");
    if (dir.empty()) {
        return;
    }
    std::vector<std::uint8_t> ours(640U * 480U * 3U);
    std::vector<std::uint8_t> diff(640U * 480U * 3U);
    for (std::size_t y = 0; y < 480; ++y) {
        for (std::size_t x = 0; x < 640; ++x) {
            const formats::Rgb c =
                pal.colors[surface.pixels().at({static_cast<std::int32_t>(x), static_cast<std::int32_t>(y)})];
            const std::size_t at = (y * 640 + x) * 3;
            ours[at] = c.r;
            ours[at + 1] = c.g;
            ours[at + 2] = c.b;
            const bool same = capture.rgb[at] == c.r && capture.rgb[at + 1] == c.g && capture.rgb[at + 2] == c.b;
            diff[at] = same ? static_cast<std::uint8_t>(capture.rgb[at] / 3) : 255;
            diff[at + 1] = same ? static_cast<std::uint8_t>(capture.rgb[at + 1] / 3) : 0;
            diff[at + 2] = same ? static_cast<std::uint8_t>(capture.rgb[at + 2] / 3) : 0;
        }
    }
    const std::string stem = std::filesystem::path(capture_path).stem().string();
    const std::filesystem::path out = std::filesystem::path(content::from_utf8(dir));
    for (const auto& [suffix, data] : {std::pair{".ours.png", &ours}, std::pair{".diff.png", &diff}}) {
        const std::vector<std::uint8_t> png = formats::encode_png_rgb(640, 480, *data);
        std::ofstream(out / (stem + suffix), std::ios::binary)
            .write(reinterpret_cast<const char*>(png.data()), static_cast<std::streamsize>(png.size()));
    }
}

}  // namespace openmoo2::test
