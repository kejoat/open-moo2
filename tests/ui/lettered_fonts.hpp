// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Made-up fonts for tests of texts that have to fit (#1871, #2481): the heights and spacings of the game's six fonts,
// every letter a solid block of one width per font, so a smaller font is a narrower one.
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>

#include "openmoo2/render/text.hpp"

namespace openmoo2::test {

inline std::shared_ptr<const render::FontSet> lettered_fonts() {
    constexpr std::array<std::int32_t, 6> kHeight{6, 9, 12, 13, 15, 23}, kLetterGap{1, 1, 2, 2, 2, 3},
        kLineGap{1, 2, 1, 2, 2, 3};
    constexpr std::array<std::uint8_t, 6> kLetter{3, 5, 6, 8, 11, 14}, kBlank{2, 3, 4, 4, 5, 6};
    auto fonts = std::make_shared<render::FontSet>();
    for (std::size_t f = 0; f < fonts->faces.size(); ++f) {
        render::FontFace& face = fonts->faces[f];
        face.height = kHeight[f];
        face.hspace = kLetterGap[f];
        face.vspace = kLineGap[f];
        face.advance.fill(kLetter[f]);
        face.advance[' '] = kBlank[f];
        for (std::size_t c = '!'; c <= '~'; ++c) {
            for (std::int16_t y = 0; y < kHeight[f]; ++y) {
                for (std::int16_t x = 0; x < kLetter[f]; ++x) {
                    face.glyphs[c].push_back({x, y, 1});
                }
            }
        }
    }
    return fonts;
}

}  // namespace openmoo2::test
