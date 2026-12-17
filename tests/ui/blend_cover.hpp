// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Test helper: the pixels where a translucent (blend class) pixel of the colony landscape's roads, plants, buildings or
// satellites lies. The original maps these through a blend table built from the palette it had at an earlier moment;
// on a few of them (about 0.16 % of the build screen) the table picks another colour than ours (docs/re/build-screen.md
// "Landscape"). The data-gated comparisons ignore exactly these pixels.
#include <vector>

#include "openmoo2/render/sprite.hpp"
#include "openmoo2/ui/colony_screen.hpp"

namespace openmoo2::ui {

inline void add_blend_cover(std::vector<char>& cover, const render::Sprite& sprite, render::Point at) {
    if (sprite.coding != render::Sprite::Coding::rle) {
        return;
    }
    for (const render::SpriteRun& run : sprite.runs) {
        for (std::uint32_t k = 0; k < run.count; ++k) {
            const std::int32_t x = at.x + run.column + static_cast<std::int32_t>(k);
            const std::int32_t y = at.y + run.row;
            if (x >= 0 && x < 640 && y >= 0 && y < 480 && sprite.bytes[run.offset + k] >= 0xF0) {
                cover[static_cast<std::size_t>(y) * 640U + static_cast<std::size_t>(x)] = 1;
            }
        }
    }
}

[[nodiscard]] inline std::vector<char> blend_cover(const ColonyScreenArt& art) {
    std::vector<char> cover(640U * 480U, 0);
    for (const auto& road : art.roads) {
        if (road) {
            add_blend_cover(cover, *road, {0, 0});
        }
    }
    for (const auto& row : art.plants) {
        for (const auto& cell : row) {
            for (const PlacedSprite& plant : cell) {
                add_blend_cover(cover, *plant.sprite, plant.at);
            }
        }
    }
    for (const auto& row : art.buildings) {
        for (const auto& sprite : row) {
            if (sprite) {
                add_blend_cover(cover, *sprite, {0, 0});
            }
        }
    }
    for (const PlacedSprite& sat : art.satellites) {
        if (sat.sprite) {
            add_blend_cover(cover, *sat.sprite, sat.at);
        }
    }
    return cover;
}

}  // namespace openmoo2::ui
