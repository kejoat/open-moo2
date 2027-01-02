// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Takes the painted letters off a button (#3033, #3034), so that a word of ours can stand there.
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "openmoo2/render/geometry.hpp"
#include "openmoo2/ui/native_look.hpp"

namespace openmoo2::ui {

using LetterHoleColour = std::array<std::int32_t, 3>;  // red, green, blue: 0 .. 252, four times the 6-bit values

// The button without its letters. Only they go, with their soft edge and the light beside them: in every row the pixels
// from the first letter to the last. That hole takes the mean of its four neighbours again and again, so it meets the
// painted metal on all sides without an edge, and the light at both ends runs on into it. `around`: where the letters
// are looked for. `is_letter` and `colour_of` get a colour number of the picture, `nearest` gives the one of a colour.
template <class IsLetter, class ColourOf, class Nearest>
[[nodiscard]] PixelImage fill_letters(const PixelImage& button, const render::Rect& around, const IsLetter& is_letter,
                                      const ColourOf& colour_of, const Nearest& nearest) {
    constexpr std::int32_t kBefore = 1, kBehind = 2;  // pixels of edge and light round a letter
    struct Span {
        std::int32_t from = 1 << 30;
        std::int32_t to = -1;  // the last one
    };
    const render::Size size = button.size;
    std::vector<Span> hole(static_cast<std::size_t>(size.h));
    for (std::int32_t y = around.y; y < around.y + around.h; ++y) {
        for (std::int32_t x = around.x; x < around.x + around.w; ++x) {
            if (const std::int16_t v = button.at(x, y); v < 0 || !is_letter(v)) {
                continue;
            }
            // The outermost pixels of the picture stay: every pixel of the hole has four neighbours.
            for (std::int32_t k = std::max(y - kBefore, 1); k <= std::min(y + kBehind, size.h - 2); ++k) {
                Span& row = hole.at(static_cast<std::size_t>(k));
                row.from = std::min(row.from, std::max(x - kBefore, 1));
                row.to = std::max(row.to, std::min(x + kBehind, size.w - 2));
            }
        }
    }
    // Over-relaxation (factor 13/8) in 256ths of a colour; the hole is about 15 rows high, so the rounds are plenty.
    constexpr std::int32_t kFine = 256, kRounds = 40;
    std::vector<LetterHoleColour> metal;
    metal.reserve(button.pixels.size());
    for (const std::int16_t v : button.pixels) {
        LetterHoleColour c = colour_of(std::max<std::int16_t>(v, 0));
        for (std::int32_t& part : c) {
            part *= kFine;
        }
        metal.push_back(c);
    }
    const auto at = [&](std::int32_t x, std::int32_t y) -> LetterHoleColour& {
        return metal.at(static_cast<std::size_t>(y) * static_cast<std::size_t>(size.w) + static_cast<std::size_t>(x));
    };
    const auto each = [&](const auto& what) {
        for (std::int32_t y = 0; y < size.h; ++y) {
            const Span& row = hole.at(static_cast<std::size_t>(y));
            for (std::int32_t x = row.from; x <= row.to; ++x) {
                what(x, y);
            }
        }
    };
    each([&](std::int32_t x, std::int32_t y) { at(x, y) = at(x, y - 1); });  // no letter is left to begin with
    for (std::int32_t round = 0; round < kRounds; ++round) {
        each([&](std::int32_t x, std::int32_t y) {
            LetterHoleColour& own = at(x, y);
            for (std::size_t part = 0; part < own.size(); ++part) {
                const std::int32_t sum =
                    at(x - 1, y)[part] + at(x + 1, y)[part] + at(x, y - 1)[part] + at(x, y + 1)[part];
                own[part] += (sum - 4 * own[part]) * 13 / 32;
            }
        });
    }
    PixelImage out = button;
    each([&](std::int32_t x, std::int32_t y) {
        if (button.at(x, y) >= 0) {
            LetterHoleColour c = at(x, y);
            for (std::int32_t& part : c) {
                part = std::clamp((part + kFine / 2) / kFine, 0, 252);
            }
            out.set(x, y, nearest(c));
        }
    });
    return out;
}

}  // namespace openmoo2::ui
