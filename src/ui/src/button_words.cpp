// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/button_words.hpp"

#include <algorithm>
#include <array>
#include <utility>

#include "openmoo2/render/framebuffer.hpp"
#include "openmoo2/ui/native_look.hpp"
#include "openmoo2/ui/wide_lists.hpp"

namespace openmoo2::ui {
namespace {

// The letters stand 8 rows high on every one of these buttons. The held pictures have the word a little further down
// and to the right.
constexpr std::array<LetterPiece, 3> kRun{
    {{{32, 9, 11, 8}, {15, 9}}, {{20, 9, 11, 8}, {27, 9}}, {{44, 9, 10, 8}, {39, 9}}}};

// An F is an E without its foot and the soft edge above it, an I the upright stroke of an L or a letter of its own.
constexpr std::array<LetterPiece, 7> kDesignFill{{{{28, 7, 7, 6}, {19, 7}},
                                                  {{28, 13, 4, 1}, {19, 13}},
                                                  {{28, 14, 3, 1}, {19, 14}},
                                                  {{21, 7, 3, 7}, {28, 7}},
                                                  {{21, 14, 2, 1}, {28, 14}},
                                                  {{20, 7, 7, 8}, {32, 7}},
                                                  {{20, 7, 7, 8}, {41, 7}}}};
// The word of the build screen has no L: its upright stroke and its foot are those of the E.
constexpr std::array<LetterPiece, 7> kBuildFill{{{{16, 5, 7, 7}, {13, 5}},
                                                 {{16, 12, 3, 1}, {13, 12}},
                                                 {{33, 5, 4, 8}, {22, 5}},
                                                 {{16, 5, 3, 7}, {27, 5}},
                                                 {{16, 12, 7, 1}, {27, 12}},
                                                 {{16, 5, 3, 7}, {36, 5}},
                                                 {{16, 12, 7, 1}, {36, 12}}}};

// The same pieces for the held picture.
template <std::size_t N>
constexpr std::array<LetterPiece, N> moved_pieces(std::array<LetterPiece, N> pieces, render::Point by) {
    for (LetterPiece& p : pieces) {
        p.from.x += by.x;
        p.from.y += by.y;
        p.to.x += by.x;
        p.to.y += by.y;
    }
    return pieces;
}
constexpr auto kRunHeld = moved_pieces(kRun, {1, 1});
// The held strokes are full to their last column.
constexpr std::array<LetterPiece, 5> kDesignFillHeld{{{{29, 10, 7, 6}, {20, 10}},
                                                      {{29, 16, 4, 2}, {20, 16}},
                                                      {{22, 10, 3, 8}, {29, 10}},
                                                      {{21, 10, 7, 8}, {33, 10}},
                                                      {{21, 10, 7, 8}, {42, 10}}}};
// The held letters of the build screen have an edge around them: a row more below, a column more at the left. The edge
// above the foot of the E stays with the foot, or the F would have a third arm.
constexpr std::int32_t kBuildHeldRows = 9;
constexpr std::array<LetterPiece, 7> kBuildFillHeld{{{{17, 7, 8, 6}, {14, 7}},
                                                     {{17, 13, 4, 3}, {14, 13}},
                                                     {{35, 7, 4, 9}, {23, 7}},
                                                     {{17, 7, 4, 6}, {28, 7}},
                                                     {{17, 13, 8, 3}, {28, 13}},
                                                     {{17, 7, 4, 6}, {37, 7}},
                                                     {{17, 13, 8, 3}, {37, 13}}}};

// The metal under the word: every column goes evenly from the row above to the row below, in colours the button has
// elsewhere. Repeated rows would meet in the middle, a hard edge where the ends of the button shine (#2431).
PixelImage even_face(const PixelImage& image, render::Rect letters, const formats::Vga6Palette& palette) {
    std::array<bool, 256> metal{};
    for (std::int32_t y = 0; y < image.size.h; ++y) {
        for (std::int32_t x = 0; x < image.size.w; ++x) {
            const bool word =
                x >= letters.x && x < letters.x + letters.w && y >= letters.y && y < letters.y + letters.h;
            if (const std::int16_t v = image.at(x, y); v >= 0 && !word) {
                metal.at(static_cast<std::size_t>(v)) = true;
            }
        }
    }
    const auto nearest = [&](std::int32_t r, std::int32_t g, std::int32_t b) {
        std::int16_t best = 0;
        std::int32_t least = 1 << 30;
        for (std::size_t i = 0; i < metal.size(); ++i) {
            const formats::Vga6& c = palette[i];
            const std::int32_t off = (c.r - r) * (c.r - r) + (c.g - g) * (c.g - g) + (c.b - b) * (c.b - b);
            if (metal.at(i) && off < least) {
                least = off;
                best = static_cast<std::int16_t>(i);
            }
        }
        return best;
    };
    PixelImage out = image;
    const std::int32_t way = letters.h + 1;
    for (std::int32_t x = letters.x; x < letters.x + letters.w; ++x) {
        // A changed picture may be see-through above or below the word: then the other row counts, or the place is
        // open.
        std::int16_t above = image.at(x, letters.y - 1);
        std::int16_t below = image.at(x, letters.y + letters.h);
        above = above < 0 ? below : above;
        below = below < 0 ? above : below;
        if (above < 0) {
            for (std::int32_t y = letters.y; y < letters.y + letters.h; ++y) {
                out.set(x, y, PixelImage::kClear);
            }
            continue;
        }
        const formats::Vga6& a = palette[static_cast<std::size_t>(above)];
        const formats::Vga6& b = palette[static_cast<std::size_t>(below)];
        for (std::int32_t k = 1; k < way; ++k) {
            const auto mixed = [&](std::int32_t from, std::int32_t to) {
                return (from * (way - k) + to * k + way / 2) / way;
            };
            out.set(x, letters.y + k - 1, nearest(mixed(a.r, b.r), mixed(a.g, b.g), mixed(a.b, b.b)));
        }
    }
    return out;
}

// The picture with the old word wiped off and the pieces of its letters at their new places: only what is letter moves,
// the shine of the metal stays where it is.
PixelImage with_word(PixelImage image, const ButtonWord& word, const formats::Vga6Palette* palette = nullptr) {
    // On the build screen the letters are holes over black: at another place something else would show through.
    for (std::int32_t y = word.letters.y; y < word.letters.y + word.letters.h; ++y) {
        for (std::int32_t x = word.letters.x; x < word.letters.x + word.letters.w; ++x) {
            image.set(x, y, std::max(image.at(x, y), std::int16_t{0}));
        }
    }
    PixelImage blank = palette != nullptr ? even_face(image, word.letters, *palette) : blank_face(image, word.letters);
    for (std::int32_t y = word.letters.y; word.from_above && y < word.letters.y + word.letters.h; ++y) {
        for (std::int32_t x = word.letters.x; x < word.letters.x + word.letters.w; ++x) {
            blank.set(x, y, image.at(x, word.letters.y - 1));
        }
    }
    PixelImage out = blank;
    for (const LetterPiece& p : word.pieces) {
        const render::Point from{p.from.x + word.corner.x, p.from.y + word.corner.y};
        const render::Point to{p.to.x + word.corner.x, p.to.y + word.corner.y};
        for (std::int32_t y = 0; y < p.from.h; ++y) {
            for (std::int32_t x = 0; x < p.from.w; ++x) {
                const std::int16_t ink = image.at(from.x + x, from.y + y);
                if (ink != blank.at(from.x + x, from.y + y)) {
                    out.set(to.x + x, to.y + y, ink);
                }
            }
        }
    }
    return out;
}

// A picture again, its open parts kept.
std::shared_ptr<const render::Sprite> to_sprite(const PixelImage& image) {
    const auto on = [&](std::uint8_t ground) {
        render::Framebuffer8 fb(image.size, ground);
        for (std::int32_t y = 0; y < image.size.h; ++y) {
            for (std::int32_t x = 0; x < image.size.w; ++x) {
                if (const std::int16_t v = image.at(x, y); v >= 0) {
                    fb.put({x, y}, static_cast<std::uint8_t>(v));
                }
            }
        }
        return fb;
    };
    return std::make_shared<const render::Sprite>(make_holed_sprite(on(0), on(1)));
}

// Room for the word with the plain row above and below it.
bool has_room(render::Size size, const render::Rect& letters) {
    return letters.x >= 0 && letters.y >= 1 && letters.x + letters.w <= size.w && letters.y + letters.h < size.h;
}

}  // namespace

ButtonWord button_word(ButtonWordKind kind) noexcept {
    switch (kind) {
        case ButtonWordKind::map_run:
            return {{9, 9, 47, 8}, kRun, {}};
        case ButtonWordKind::map_run_held:
            return {{10, 10, 47, 8}, kRunHeld, {}};
        case ButtonWordKind::build_fill:
            return {{5, 5, 52, 8}, kBuildFill, {}};
        case ButtonWordKind::build_fill_held:
            return {{7, 7, 52, kBuildHeldRows}, kBuildFillHeld, {}};
        case ButtonWordKind::design_fill:
            return {{12, 7, 45, 8}, kDesignFill, {}, true};
        case ButtonWordKind::design_fill_held:
            return {{13, 10, 45, 8}, kDesignFillHeld, {}, true};
    }
    return {};
}

std::shared_ptr<const render::Sprite> respelled(const std::shared_ptr<const render::Sprite>& button,
                                                const std::shared_ptr<const render::Sprite>& over,
                                                const ButtonWord& word, const formats::Vga6Palette* palette) {
    if (!button || !has_room(button->size, word.letters)) {
        return nullptr;
    }
    PixelImage image = to_pixels(*button);
    if (over) {
        const PixelImage top = to_pixels(*over);
        for (std::int32_t y = 0; y < std::min(top.size.h, image.size.h); ++y) {
            for (std::int32_t x = 0; x < std::min(top.size.w, image.size.w); ++x) {
                if (const std::int16_t v = top.at(x, y); v >= 0) {
                    image.set(x, y, v);
                }
            }
        }
    }
    return to_sprite(with_word(std::move(image), word, palette));
}

std::shared_ptr<const render::Sprite> respelled_part(const render::Sprite& picture, render::Rect part,
                                                     const ButtonWord& word) {
    if (part.x < 0 || part.y < 0 || part.x + part.w > picture.size.w || part.y + part.h > picture.size.h ||
        !has_room({part.w, part.h}, word.letters)) {
        return nullptr;
    }
    return to_sprite(with_word(cropped(to_pixels(picture), part), word));
}

}  // namespace openmoo2::ui
