// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/render/blend.hpp"

#include <algorithm>
#include <numeric>

namespace openmoo2::render {
namespace {

constexpr int kStartBest = 0x32C8;  // a colour farther than this (squared) is never taken
constexpr int kPasses = 25;
constexpr int kStep = 10;

struct Box {
    int lo;
    int hi;
};

// One axis of the search box after a pass: the low side drops by 10 (to 0), the high side rises by 10 up to `end`.
void grow(Box& box, int end) {
    box.lo = box.lo > kStep ? box.lo - kStep : 0;
    box.hi = box.hi < 0x35 ? box.hi + kStep : end;
}

using Order = std::array<std::uint8_t, 256>;

Order red_order(const formats::Vga6Palette& palette) {
    Order order{};
    std::iota(order.begin(), order.end(), std::uint8_t{0});
    std::ranges::stable_sort(order, [&](std::uint8_t x, std::uint8_t y) { return palette[x].r < palette[y].r; });
    return order;
}

std::uint8_t closest_in(const formats::Vga6Palette& palette, const Order& order, int r, int g, int b) {
    Box br{r, r};
    Box bg{g, g};
    Box bb{b, b};
    for (int pass = 0; pass < kPasses; ++pass) {
        grow(br, 0x40);
        grow(bg, 0x3F);
        grow(bb, 0x3F);
        int best = kStartBest;
        int found = -1;
        for (const std::uint8_t i : order) {
            const formats::Vga6& c = palette[i];
            // red: from the low limit up to, not including, the high limit (the original walks a sorted list)
            if (c.r < br.lo || c.r >= br.hi || c.g < bg.lo || c.g > bg.hi || c.b < bb.lo || c.b > bb.hi) {
                continue;
            }
            const int dr = c.r - r;
            const int dg = c.g - g;
            const int db = c.b - b;
            const int d = dr * dr + dg * dg + db * db;
            if (d < best && i != 0) {
                best = d;
                found = i;
            }
        }
        if (found >= 0) {
            return static_cast<std::uint8_t>(found);
        }
    }
    return 0;
}

}  // namespace

std::uint8_t closest_colour(const formats::Vga6Palette& palette, int r, int g, int b) {
    return closest_in(palette, red_order(palette), r, g, b);
}

BlendTable make_blend_table(const formats::Vga6Palette& palette,
                            const std::array<formats::BlendColour, formats::kFontBlendCount>& colours) {
    BlendTable t;
    const Order order = red_order(palette);
    for (std::size_t k = 0; k < kBlendClasses; ++k) {
        formats::BlendColour c = colours[k];
        if (k == 0) {
            c = {50, 0, 0, 0};
        }
        for (std::size_t x = 0; x < 256; ++x) {
            std::uint8_t v = static_cast<std::uint8_t>(x);
            if (c.percent == 100) {
                v = closest_in(palette, order, c.r, c.g, c.b);
            } else if (c.percent != 0) {
                const int p = c.percent;
                v = closest_in(palette, order, (palette[x].r * (100 - p) + c.r * p) / 100,
                               (palette[x].g * (100 - p) + c.g * p) / 100, (palette[x].b * (100 - p) + c.b * p) / 100);
            }
            t.map[k * 256 + x] = v;
        }
    }
    return t;
}

}  // namespace openmoo2::render
