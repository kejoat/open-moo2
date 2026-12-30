// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/info_codex.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <limits>
#include <span>
#include <vector>

#include "openmoo2/render/framebuffer.hpp"
#include "openmoo2/ui/map_bar.hpp"
#include "openmoo2/ui/screen.hpp"
#include "openmoo2/ui/wide_lists.hpp"

namespace openmoo2::ui {
namespace {

// All columns and rows are those of the 640x480 picture.
constexpr std::int32_t kFrameTop = 418;                    // the pipe above RETURN
constexpr std::int32_t kFrameLeft = 516, kFrameTo = 614;   // the left end of the frame, up to behind the plate
constexpr std::int32_t kPlateRim = 538, kPlainPipe = 560;  // a column beside the plate, and one of the plain pipe
constexpr std::int32_t kWordRow = 444, kWordRows = 9;     // RETURN's letters; the rows above and below are free of them
constexpr std::int32_t kPlateFrom = 547, kPlateTo = 611;  // the shining part of the plate
constexpr formats::Vga6 kInk{2, 2, 2};                    // of the painted letters

// The metal and the letters of the painted plate: every colour in it.
std::vector<std::uint8_t> colours_of_plate(const render::Framebuffer8& picture, render::Point moved) {
    std::vector<std::uint8_t> out;
    for (std::int32_t y = kInfoReturn.y; y < kInfoReturn.y + kInfoReturn.h; ++y) {
        for (std::int32_t x = kPlateFrom; x < kPlateTo; ++x) {
            out.push_back(picture.at({x + moved.x, y + moved.y}));
        }
    }
    std::ranges::sort(out);
    out.erase(std::ranges::unique(out).begin(), out.end());
    return out;
}

// Paints the second plate into the picture. `ink`: how strong the word is, 0 to 256.
void add_plate(render::Framebuffer8& picture, const formats::PalettePart& colours, const PixelImage& ink) {
    const render::Framebuffer8 old = picture;
    const render::Point moved{picture.width() - kScreenSize.w, picture.height() - kScreenSize.h};
    const auto was = [&](std::int32_t x, std::int32_t y) { return old.at({x + moved.x, y + moved.y}); };
    const auto put = [&](std::int32_t x, std::int32_t y, std::uint8_t colour) {
        picture.pixels()[static_cast<std::size_t>(y + moved.y) * static_cast<std::size_t>(picture.width()) +
                         static_cast<std::size_t>(x + moved.x)] = colour;
    };
    // The left end of the frame moves with a plate in it; between the two plates the frame goes on plainly.
    for (std::int32_t y = kFrameTop; y < kScreenSize.h; ++y) {
        for (std::int32_t x = kFrameLeft; x < kFrameTo; ++x) {
            put(x - kCodexColumns, y, was(x, y));
        }
        const bool plate = y >= kInfoReturn.y && y < kInfoReturn.y + kInfoReturn.h;
        for (std::int32_t x = kFrameTo - kCodexColumns; x < kPlateFrom - 1; ++x) {
            put(x, y, was(plate ? kPlateRim : kPlainPipe, y));
        }
    }
    // The word: the metal goes evenly from the free row above RETURN's letters to the one below them, ink on it.
    const std::vector<std::uint8_t> known = colours_of_plate(old, moved);
    const auto rgb = [&colours](std::uint8_t index) {
        const std::size_t at = static_cast<std::size_t>(index) - colours.start;
        return index >= colours.start && at < colours.colours.size() ? colours.colours[at] : formats::Vga6{};
    };
    const auto nearest = [&](const std::array<std::int32_t, 3>& wanted) {
        std::int32_t least = std::numeric_limits<std::int32_t>::max();
        std::uint8_t out = known.front();
        for (const std::uint8_t index : known) {
            const formats::Vga6 c = rgb(index);
            const std::int32_t r = c.r - wanted[0], g = c.g - wanted[1], b = c.b - wanted[2];
            if (const std::int32_t far = r * r + g * g + b * b; far < least) {
                least = far;
                out = index;
            }
        }
        return out;
    };
    const std::int32_t word_from = (kPlateFrom + kPlateTo - ink.size.w) / 2;
    for (std::int32_t row = 0; row < kWordRows; ++row) {
        for (std::int32_t x = kPlateFrom; x < kPlateTo; ++x) {
            const formats::Vga6 above = rgb(was(x, kWordRow - 1));
            const formats::Vga6 below = rgb(was(x, kWordRow + kWordRows));
            const std::int32_t strong = std::max<std::int32_t>(ink.at(x - word_from, row), 0);
            const auto mixed = [&](std::int32_t a, std::int32_t b, std::int32_t letter) {
                const std::int32_t metal = (a * (kWordRows - row) + b * (row + 1)) / (kWordRows + 1);
                return metal + (letter - metal) * strong / 256;
            };
            put(x - kCodexColumns, kWordRow + row,
                nearest({mixed(above.r, below.r, kInk.r), mixed(above.g, below.g, kInk.g),
                         mixed(above.b, below.b, kInk.b)}));
        }
    }
}

}  // namespace

bool codex_fits(render::Size canvas) noexcept {
    constexpr std::int32_t kLeast = 700;  // the buttons of the history end at column 498, two columns before the frame
    return canvas.w >= kLeast && canvas.w * 3 > canvas.h * 4;
}

render::Rect codex_field(const InfoPlaces& places) noexcept {
    return {kInfoReturn.x - kCodexColumns + places.extra(), kInfoReturn.y + places.down(), kCodexColumns,
            kInfoReturn.h};
}

render::Sprite with_codex(const render::Sprite& frame, const InfoPlaces& places, const formats::PalettePart& colours) {
    if (frame.size != render::Size{places.width, places.height}) {
        return frame;
    }
    const PixelImage ink = codex_letters();
    const render::ClipRect whole{0, 0, frame.size.w - 1, frame.size.h - 1};
    const auto over = [&](std::uint8_t ground) {
        render::Framebuffer8 picture(frame.size, ground);
        render::draw_sprite(picture, frame, {0, 0}, &whole);
        add_plate(picture, colours, ink);
        return picture;
    };
    return make_holed_sprite(over(0), over(1));
}

}  // namespace openmoo2::ui
