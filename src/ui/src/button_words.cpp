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

// An F is an E without its foot, an I the upright stroke of an L or a letter of its own.
constexpr std::array<LetterPiece, 6> kDesignFill{{{{28, 7, 7, 7}, {19, 7}},
                                                  {{28, 14, 3, 1}, {19, 14}},
                                                  {{21, 7, 3, 7}, {28, 7}},
                                                  {{21, 14, 2, 1}, {28, 14}},
                                                  {{20, 7, 7, 8}, {32, 7}},
                                                  {{20, 7, 7, 8}, {41, 7}}}};
// The word of the build screen has no L: its upright stroke and its foot are those of the E.
constexpr std::array<LetterPiece, 7> kBuildFill{{{{16, 5, 8, 7}, {13, 5}},
                                                 {{16, 12, 3, 1}, {13, 12}},
                                                 {{33, 5, 4, 8}, {22, 5}},
                                                 {{16, 5, 3, 7}, {27, 5}},
                                                 {{16, 12, 8, 1}, {27, 12}},
                                                 {{16, 5, 3, 7}, {36, 5}},
                                                 {{16, 12, 8, 1}, {36, 12}}}};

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
constexpr auto kDesignFillHeld = moved_pieces(kDesignFill, {1, 3});
constexpr auto kBuildFillHeld = moved_pieces(kBuildFill, {2, 2});

// The picture with the old word wiped off and the pieces of its letters at their new places: only what is letter moves,
// the shine of the metal stays where it is.
PixelImage with_word(PixelImage image, const ButtonWord& word) {
    // On the build screen the letters are holes over black: at another place something else would show through.
    for (std::int32_t y = word.letters.y; y < word.letters.y + word.letters.h; ++y) {
        for (std::int32_t x = word.letters.x; x < word.letters.x + word.letters.w; ++x) {
            image.set(x, y, std::max(image.at(x, y), std::int16_t{0}));
        }
    }
    PixelImage blank = blank_face(image, word.letters);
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
            return {{7, 7, 52, 8}, kBuildFillHeld, {}};
        case ButtonWordKind::design_fill:
            return {{12, 7, 45, 8}, kDesignFill, {}, true};
        case ButtonWordKind::design_fill_held:
            return {{13, 10, 45, 8}, kDesignFillHeld, {}, true};
    }
    return {};
}

std::shared_ptr<const render::Sprite> respelled(const std::shared_ptr<const render::Sprite>& button,
                                                const std::shared_ptr<const render::Sprite>& over,
                                                const ButtonWord& word) {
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
    return to_sprite(with_word(std::move(image), word));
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
