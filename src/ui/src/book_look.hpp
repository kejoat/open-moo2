// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The calm colours of the encyclopedia and its technology tree (#2417, S184): a soft green, all shades of the metal
// dialogs' palette. The line under the pointer glows, as in the original's technology review.
#include <array>

#include "openmoo2/ui/native_look.hpp"

namespace openmoo2::ui::book_look {

// Letters with a dark edge, so that they stand out from the ribbed field; every such line has the same spacing, so
// nothing moves when it lights up.
constexpr TextLook line(formats::Vga6 body, formats::Vga6 shade, formats::Vga6 edge = {}) {
    return {.font = 2,
            .shade = shade,
            .body = body,
            .outline = 4,
            .outline_colour = edge,
            .shade_outline = shade,
            .hspace = 1};
}
// Wider spacing for what is read.
constexpr TextLook text(formats::Vga6 body, formats::Vga6 shade) {
    return {.font = 2, .shade = shade, .body = body};
}

inline constexpr TextLook kEntry = line({25, 42, 19}, {1, 14, 1});  // a line one can click
inline constexpr TextLook kHave = line({34, 50, 24}, {1, 14, 1});   // such a line about what the empire has
inline constexpr TextLook kGlowing = line({46, 57, 34}, {18, 36, 14}, {0, 14, 0});  // the same under the pointer
inline constexpr TextLook kOpen = line({46, 57, 34}, {18, 36, 14});                 // the open page and area
inline constexpr TextLook kNotYet = line({18, 36, 14}, {0, 14, 0});   // what the empire does not have: darker, readable
inline constexpr TextLook kLabel = line({36, 36, 38}, {11, 11, 13});  // before a number
inline constexpr TextLook kDim = line({34, 34, 36}, {8, 8, 9});
inline constexpr TextLook kFaint = line({29, 29, 31}, {8, 8, 9});  // what the empire never gets
inline constexpr TextLook kValue = text({34, 50, 24}, {1, 14, 1});
inline constexpr TextLook kText = text({41, 41, 43}, {13, 13, 15});
inline constexpr formats::Vga6 kBand{1, 14, 1};      // behind the glowing line
inline constexpr formats::Vga6 kAccent{34, 50, 24};  // below the open area

inline constexpr TextLook kHeading = line({52, 52, 55}, {20, 20, 22});  // a group of the list
// The arrow from a group to its entry, from its dark beginning to its tip: under the pointer, and at the open page.
inline constexpr std::array<formats::Vga6, 5> kArrow{{{1, 14, 1}, {2, 28, 2}, {11, 32, 9}, {18, 36, 14}, {25, 42, 19}}};
inline constexpr std::array<formats::Vga6, 7> kArrowOpen{
    {{2, 28, 2}, {11, 32, 9}, {18, 36, 14}, {18, 36, 14}, {25, 42, 19}, {34, 50, 24}, {46, 57, 34}}};

// The light behind the line under the pointer; draw it before the letters.
inline void draw_glow(NativePainter& painter, const render::Rect& place) {
    painter.surface().pixels().fill_rect(place, painter.colour(kBand));
}

}  // namespace openmoo2::ui::book_look
