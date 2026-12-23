// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The original's colour search for remapping a picture colour to the screen palette (docs/re/star-system-popup.md,
// "Palette quantiser"; the planet pictures of the star popup and the pictures of the message boxes use it).
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>

#include "openmoo2/formats/palette_entry.hpp"

namespace openmoo2::ui {

// Squared distance of two colours.
inline std::int32_t colour_distance(const formats::Vga6& a, const formats::Vga6& b) {
    const std::int32_t dr = a.r - b.r;
    const std::int32_t dg = a.g - b.g;
    const std::int32_t db = a.b - b.b;
    return dr * dr + dg * dg + db * db;
}

// The original's colour search for remapping (picture_remap_palette_create 0x133d16, palette_sort_by_red 0x13372a,
// palette_closest_colour 0x1338c9): the palette entries 0..254 sorted by red (equal reds by index; entry 255 is never
// sorted in, so it is never a candidate), the colour 0 skipped, a window of the red, green and blue values that widens
// by 10 until it holds a candidate; the nearest candidate (squared distance below 13000) wins, the first of equals. The
// red window is not tested per entry: it is the run of the sorted list between the start pointers of its two ends, and
// the start pointer of a red value that no entry has is the one of the next lower red value present (so the run can
// begin below the window and end before the last red value inside it; docs/re/star-system-popup.md "Palette
// quantiser").
class ColourFinder {
public:
    explicit ColourFinder(const formats::Vga6Palette& palette) : palette_(&palette) {
        for (std::size_t i = 0; i < kSorted; ++i) {
            order_[i] = static_cast<std::uint8_t>(i);
        }
        std::stable_sort(order_.begin(), order_.begin() + kSorted,
                         [&](std::uint8_t a, std::uint8_t b) { return palette[a].r < palette[b].r; });
        start_[0] = 0;
        for (std::int32_t red = 1; red < 64; ++red) {
            std::size_t first = start_[static_cast<std::size_t>(red - 1)];
            for (std::size_t k = 0; k < kSorted; ++k) {
                if (palette[order_[k]].r == red) {
                    first = k;
                    break;
                }
            }
            start_[static_cast<std::size_t>(red)] = first;
        }
        start_[64] = kSorted;
    }
    [[nodiscard]] std::uint8_t closest(const formats::Vga6& want) const {
        std::int32_t lo_r = want.r;
        std::int32_t hi_r = want.r;
        std::int32_t lo_g = want.g;
        std::int32_t hi_g = want.g;
        std::int32_t lo_b = want.b;
        std::int32_t hi_b = want.b;
        for (std::int32_t round = 0; round < 26; ++round) {
            lo_r = lo_r < 11 ? 0 : lo_r - 10;
            hi_r = hi_r < 0x35 ? hi_r + 10 : 0x40;
            lo_g = lo_g < 11 ? 0 : lo_g - 10;
            hi_g = hi_g < 0x35 ? hi_g + 10 : 0x3F;
            lo_b = lo_b < 11 ? 0 : lo_b - 10;
            hi_b = hi_b < 0x35 ? hi_b + 10 : 0x3F;
            std::int32_t best = 13000;
            std::int32_t found = -1;
            for (std::size_t k = start_[static_cast<std::size_t>(lo_r)]; k < start_[static_cast<std::size_t>(hi_r)];
                 ++k) {
                const std::uint8_t i = order_[k];
                const formats::Vga6& c = (*palette_)[i];
                if (c.g >= lo_g && c.g <= hi_g && c.b >= lo_b && c.b <= hi_b && i != 0) {
                    const std::int32_t d = colour_distance(c, want);
                    if (d < best) {
                        best = d;
                        found = i;
                    }
                }
            }
            if (found >= 0) {
                return static_cast<std::uint8_t>(found);
            }
        }
        return 0;
    }

private:
    static constexpr std::size_t kSorted = 255;  // entries 0..254
    const formats::Vga6Palette* palette_;
    std::array<std::uint8_t, 256> order_{};
    std::array<std::size_t, 65> start_{};
};

}  // namespace openmoo2::ui
