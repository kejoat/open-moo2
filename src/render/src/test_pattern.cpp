// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// A picture without game data to check palette, scaling and sharpness.
#include "openmoo2/render/test_pattern.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>

namespace openmoo2::render {

formats::Palette test_palette() {
    formats::Palette p;
    p.colors[kPatternBackground] = {0, 0, 0};
    p.colors[kPatternBorder] = {255, 255, 255};
    p.colors[kPatternFiller] = {0, 0, 64};
    for (std::size_t i = 0; i < 64; ++i) {
        const auto v = formats::expand_6bit(static_cast<std::uint8_t>(i));
        p.colors[kPatternRampFirst + i] = {v, v, v};
    }
    // Hue sweep: 16 hues x 10 brightness rows (entries 96..255).
    for (std::size_t hue = 0; hue < 16; ++hue) {
        for (std::size_t row = 0; row < 10; ++row) {
            const std::size_t third = hue * 6 / 16;                               // 0..5
            const unsigned f = static_cast<unsigned>((hue * 6 % 16) * 255 / 15);  // position inside the sector
            const auto lift = static_cast<unsigned>(row);  // 0..9: blend towards white by up to half
            unsigned r = 0;
            unsigned g = 0;
            unsigned b = 0;
            switch (third) {
                case 0:
                    r = 255;
                    g = f;
                    break;
                case 1:
                    r = 255 - f;
                    g = 255;
                    break;
                case 2:
                    g = 255;
                    b = f;
                    break;
                case 3:
                    g = 255 - f;
                    b = 255;
                    break;
                case 4:
                    b = 255;
                    r = f;
                    break;
                default:
                    b = 255 - f;
                    r = 255;
                    break;
            }
            const auto mix = [lift](unsigned c) { return static_cast<std::uint8_t>(c + (255 - c) * lift / 18); };
            p.colors[kPatternHueFirst + hue * 10 + row] = {mix(r), mix(g), mix(b)};
        }
    }
    return p;
}

void draw_test_pattern(Framebuffer8& fb) {
    const Size size = fb.size();
    if (size.w < 32 || size.h < 32) {
        fb.fill(kPatternBorder);
        return;
    }
    fb.fill(kPatternBackground);
    // Frame.
    fb.fill_rect({0, 0, size.w, 1}, kPatternBorder);
    fb.fill_rect({0, size.h - 1, size.w, 1}, kPatternBorder);
    fb.fill_rect({0, 0, 1, size.h}, kPatternBorder);
    fb.fill_rect({size.w - 1, 0, 1, size.h}, kPatternBorder);
    // Grey ramp strip: 64 steps across the width, 24 rows high.
    for (std::int32_t x = 2; x < size.w - 2; ++x) {
        const auto step = static_cast<std::uint8_t>((x - 2) * 64 / (size.w - 4));
        fb.fill_rect({x, 2, 1, 24}, static_cast<std::uint8_t>(kPatternRampFirst + step));
    }
    // Hue grid: 16 columns x 10 rows of 16x8 cells.
    const std::int32_t gx = (size.w - 16 * 16) / 2;
    for (std::int32_t hue = 0; hue < 16; ++hue) {
        for (std::int32_t row = 0; row < 10; ++row) {
            fb.fill_rect({gx + hue * 16, 40 + row * 8, 16, 8},
                         static_cast<std::uint8_t>(kPatternHueFirst + hue * 10 + row));
        }
    }
    // Diagonals (one pixel wide, no anti-aliasing).
    const std::int32_t span = std::min(size.w, size.h);
    for (std::int32_t i = 0; i < span; ++i) {
        fb.put({i, i * (size.h - 1) / (span - 1)}, kPatternBorder);
        fb.put({size.w - 1 - i, i * (size.h - 1) / (span - 1)}, kPatternBorder);
    }
    // Checkerboard of 1-pixel cells in the bottom-left corner: shows any blur or unequal pixel size at once.
    for (std::int32_t y = 0; y < 16; ++y) {
        for (std::int32_t x = 0; x < 16; ++x) {
            fb.put({4 + x, size.h - 20 + y}, ((x + y) % 2 == 0) ? kPatternBorder : kPatternBackground);
        }
    }
}

}  // namespace openmoo2::render
