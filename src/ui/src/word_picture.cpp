// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// A word of ours on the original's metal (word_picture.hpp).
#include "word_picture.hpp"

#include <algorithm>
#include <cstddef>
#include <vector>

#include "openmoo2/render/framebuffer.hpp"
#include "openmoo2/ui/native_look.hpp"
#include "openmoo2/ui/surface.hpp"
#include "openmoo2/ui/wide_lists.hpp"

namespace openmoo2::ui {

void add_used(std::array<bool, 256>& used, const PixelImage& picture) {
    for (const std::int16_t v : picture.pixels) {
        if (v > 0) {
            used.at(static_cast<std::size_t>(v)) = true;
        }
    }
}

SafeColours safe_colours(const std::array<bool, 256>& used, const formats::Vga6Palette& shown) {
    const auto first = static_cast<std::uint8_t>(std::ranges::find(used, true) - used.begin());
    SafeColours out;
    for (std::size_t i = 0; i < used.size(); ++i) {
        out.entry[i] = used[i] ? static_cast<std::uint8_t>(i) : first;
        out.palette[i] = shown[out.entry[i]];
    }
    return out;
}

std::shared_ptr<const render::Sprite> written(const PixelImage& ground, const LetterWord& word, const LetterLook& look,
                                              render::Point at, const SafeColours& colours) {
    Surface surface;
    surface.set_palette(colours.palette);
    NativePainter painter(surface, colours.palette, nullptr);
    draw_word(painter, word, look, at);
    // What the word does to black, for see-through places; then on the ground itself.
    std::vector<std::uint8_t> alone;
    for (std::int32_t y = 0; y < ground.size.h; ++y) {
        for (std::int32_t x = 0; x < ground.size.w; ++x) {
            alone.push_back(surface.pixels().at({x, y}));
            surface.pixels().put({x, y}, static_cast<std::uint8_t>(std::max<std::int16_t>(ground.at(x, y), 0)));
        }
    }
    draw_word(painter, word, look, at);
    const auto on = [&](std::uint8_t hole) {
        render::Framebuffer8 fb(ground.size, hole);
        std::size_t n = 0;
        for (std::int32_t y = 0; y < ground.size.h; ++y) {
            for (std::int32_t x = 0; x < ground.size.w; ++x, ++n) {
                const std::int16_t below = ground.at(x, y);
                const std::uint8_t now = surface.pixels().at({x, y});
                if (below >= 0) {  // an untouched pixel keeps its own number
                    fb.put({x, y}, now == below ? now : colours.entry[now]);
                } else if (alone[n] != 0) {
                    fb.put({x, y}, colours.entry[alone[n]]);
                }
            }
        }
        return fb;
    };
    return std::make_shared<const render::Sprite>(make_holed_sprite(on(0), on(1)));
}

}  // namespace openmoo2::ui
