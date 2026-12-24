// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Colour tables the original computes from a palette: translucency, brightening and the nearest colour.
#include "openmoo2/render/blend.hpp"

#include <algorithm>
#include <cstddef>
#include <iterator>
#include <numeric>

#include "openmoo2/core/log.hpp"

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

// The original's list for the search: the colours 0..254 by red (255 is never found), and where each red begins. A red
// that no colour has begins where the next lower one does, so a search window can begin below its low end and end
// before the last red inside it (the same list as ui::ColourFinder, docs/re/star-system-popup.md "Palette quantiser").
struct RedList {
    static constexpr std::size_t kSorted = 255;
    std::array<std::uint8_t, kSorted> order{};
    std::array<std::size_t, 65> start{};
};

// Builds that list for a palette.
RedList red_list(const formats::Vga6Palette& palette) {
    RedList out;
    std::iota(out.order.begin(), out.order.end(), std::uint8_t{0});
    std::ranges::stable_sort(out.order, [&](std::uint8_t x, std::uint8_t y) { return palette[x].r < palette[y].r; });
    for (std::size_t red = 1; red < 64; ++red) {
        const auto at = std::ranges::find_if(out.order, [&](std::uint8_t i) { return palette[i].r == red; });
        out.start[red] =
            at == out.order.end() ? out.start[red - 1] : static_cast<std::size_t>(std::distance(out.order.begin(), at));
    }
    out.start[64] = RedList::kSorted;
    return out;
}

// The nearest colour in a growing box round the wanted one; 0 when nothing is near. A damaged font file or picture can
// ask for more than 6 bits hold: that counts as the largest value.
std::uint8_t closest_in(const formats::Vga6Palette& palette, const RedList& list, int r, int g, int b) {
    r = std::clamp(r, 0, 0x3F);
    g = std::clamp(g, 0, 0x3F);
    b = std::clamp(b, 0, 0x3F);
    Box br{r, r};
    Box bg{g, g};
    Box bb{b, b};
    for (int pass = 0; pass < kPasses; ++pass) {
        grow(br, 0x40);
        grow(bg, 0x3F);
        grow(bb, 0x3F);
        int best = kStartBest;
        int found = -1;
        for (std::size_t k = list.start.at(static_cast<std::size_t>(br.lo));
             k < list.start.at(static_cast<std::size_t>(br.hi)); ++k) {
            const std::uint8_t i = list.order.at(k);
            const formats::Vga6& c = palette[i];
            if (c.g < bg.lo || c.g > bg.hi || c.b < bb.lo || c.b > bb.hi) {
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

// The original's colour model with all parts in thousandths and the hue in degrees (-1: grey).
struct Hls {
    int h = -1;
    int l = 0;
    int s = 0;
};
constexpr int kWhole = 1000;
constexpr int kMax6 = 0x3F;

// Palette colour to hue, lightness and saturation and back.
Hls to_hls(const formats::Vga6& c) {
    const int r = std::min<int>(c.r, kMax6) * kWhole / kMax6;
    const int g = std::min<int>(c.g, kMax6) * kWhole / kMax6;
    const int b = std::min<int>(c.b, kMax6) * kWhole / kMax6;
    const int hi = std::max({r, g, b});
    const int lo = std::min({r, g, b});
    Hls out;
    out.l = (hi + lo) / 2;
    if (hi == lo) {
        return out;
    }
    const int span = hi - lo;
    out.s = out.l <= kWhole / 2 ? span * kWhole / (hi + lo) : span * kWhole / (2 * kWhole - hi - lo);
    if (r == hi) {
        out.h = (g - b) * kWhole / span;
    } else if (g == hi) {
        out.h = (b - r) * kWhole / span + 2 * kWhole;
    } else {
        out.h = (r - g) * kWhole / span + 4 * kWhole;
    }
    out.h *= 60;
    if (out.h < 0) {
        out.h += 360;  // the original adds degrees to thousandths here
    }
    out.h /= kWhole;
    return out;
}

int hls_part(int m1, int m2, int h) {
    if (h > 360) {
        h -= 360;
    } else if (h < 0) {
        h += 360;
    }
    int v = m1;
    if (h < 60) {
        v = h * kWhole / 60 * (m2 - m1) / kWhole + m1;
    } else if (h < 180) {
        v = m2;
    } else if (h < 240) {
        v = (240 - h) * kWhole / 60 * (m2 - m1) / kWhole + m1;
    }
    return (v * kMax6 / kWhole) & 0xFF;
}

formats::Vga6 from_hls(const Hls& c) {
    if (c.s == 0) {
        const auto v = static_cast<std::uint8_t>(c.h == -1 ? c.l * kMax6 / kWhole : 0);
        return {v, v, v};
    }
    const int m2 = c.l <= kWhole / 2 ? (c.s + kWhole) * c.l / kWhole : c.l + c.s - c.l * c.s / kWhole;
    const int m1 = 2 * c.l - m2;
    return {static_cast<std::uint8_t>(hls_part(m1, m2, c.h + 120)), static_cast<std::uint8_t>(hls_part(m1, m2, c.h)),
            static_cast<std::uint8_t>(hls_part(m1, m2, c.h - 120))};
}

}  // namespace

BrightenTables make_brighten_tables(const formats::Vga6Palette& palette, const std::array<int, kBlendClasses>& percents,
                                    const formats::Vga6Palette& listed) {
    // Per colour and class: raise the lightness by the class's percent and take the nearest colour.
    OPENMOO2_LOG_TRACE("render", "making {} brighten tables", kBlendClasses);
    BrightenTables out{};
    const RedList list = red_list(listed);
    for (std::size_t i = 0; i < palette.size(); ++i) {
        const Hls base = to_hls(palette[i]);
        for (std::size_t k = 0; k < kBlendClasses; ++k) {
            Hls c = base;
            c.l = std::min(kWhole, base.l + percents[k] * 10 * base.l / kWhole);
            const formats::Vga6 rgb = from_hls(c);
            out[k][i] = closest_in(palette, list, rgb.r, rgb.g, rgb.b);
        }
    }
    return out;
}

std::uint8_t closest_colour(const formats::Vga6Palette& palette, int r, int g, int b) {
    return closest_in(palette, red_list(palette), r, g, b);
}

BlendTable make_blend_table(const formats::Vga6Palette& palette,
                            const std::array<formats::BlendColour, formats::kFontBlendCount>& colours) {
    // Per class and colour: mix with the class's colour by its percent (0 keeps, 100 replaces).
    OPENMOO2_LOG_TRACE("render", "making the blend table of {} classes", kBlendClasses);
    BlendTable t;
    const RedList list = red_list(palette);
    for (std::size_t k = 0; k < kBlendClasses; ++k) {
        formats::BlendColour c = colours[k];
        if (k == 0) {
            c = {50, 0, 0, 0};
        }
        for (std::size_t x = 0; x < 256; ++x) {
            std::uint8_t v = static_cast<std::uint8_t>(x);
            if (c.percent == 100) {
                v = closest_in(palette, list, c.r, c.g, c.b);
            } else if (c.percent != 0) {
                const int p = c.percent;
                v = closest_in(palette, list, (palette[x].r * (100 - p) + c.r * p) / 100,
                               (palette[x].g * (100 - p) + c.g * p) / 100, (palette[x].b * (100 - p) + c.b * p) / 100);
            }
            t.map[k * 256 + x] = v;
        }
    }
    return t;
}

}  // namespace openmoo2::render
