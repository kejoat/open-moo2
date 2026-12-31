// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The calm colours of the encyclopedia and its technology tree (#2417, S184): a soft green. Most are shades of the
// metal dialogs' palette; the encyclopedia puts its own greens (kOwnGreens) in place of colours that palette has twice.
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
// Plain letters without an edge: a coloured one looked like a glow and made names hard to read (#2627). Lines one can
// click differ in the brightness of their letters only. The shade at their corners is close to the ground, also in the
// light of the keys, where a green one was seen.
constexpr TextLook plain(formats::Vga6 body, formats::Vga6 shade = {11, 11, 13}) {
    return {.font = 2, .shade = shade, .body = body, .hspace = 1};
}
// Wider spacing for what is read.
constexpr TextLook text(formats::Vga6 body, formats::Vga6 shade) {
    return {.font = 2, .shade = shade, .body = body};
}

// Three clear steps (#2809): what the empire lacks is dark, what it has and all general things are normal, the open or
// pointed line is bright and greener. Their contrast to the ground is 3.4, 7.9 and 12.4 to 1.
inline constexpr TextLook kEntry = plain({34, 50, 24});   // a line one can click
inline constexpr TextLook kHave = kEntry;                 // such a line about what the empire has
inline constexpr TextLook kNotYet = plain({15, 33, 12});  // and about what it does not have
inline constexpr TextLook kOpen = plain({37, 63, 29});    // the open page and area, and under the pointer
inline constexpr std::array<formats::Vga6, 2> kOwnGreens{kNotYet.body, kOpen.body};
// The boxes above the list (#2807, #2808): the metal round them, the grey word of an empty or a dead one, and the
// ground of the button that is on.
inline constexpr formats::Vga6 kFieldEdge{31, 31, 34};
inline constexpr TextLook kEmptyField = plain({25, 25, 27});
inline constexpr formats::Vga6 kPressedGround{1, 14, 1};
inline constexpr TextLook kLabel = line({36, 36, 38}, {11, 11, 13});  // before a number
inline constexpr TextLook kDim = line({34, 34, 36}, {8, 8, 9});
inline constexpr TextLook kFaint = line({29, 29, 31}, {8, 8, 9});  // what the empire never gets
inline constexpr TextLook kValue = text({34, 50, 24}, {1, 14, 1});
inline constexpr TextLook kText = text({41, 41, 43}, {13, 13, 15});
inline constexpr formats::Vga6 kAccent{34, 50, 24};  // below the open area

inline constexpr TextLook kHeading = plain({52, 52, 55}, {20, 20, 22});     // a group of the list
inline constexpr TextLook kHeadingLit = plain({60, 60, 62}, {20, 20, 22});  // the one that is looked through (#2631)
// The arrow from a group to its entry, each in one colour (#2629): under the pointer, and at the open page.
inline constexpr formats::Vga6 kArrow{25, 42, 19};
inline constexpr formats::Vga6 kArrowOpen = kOpen.body;
// The lines of the room behind the pictures (#2632), from a line's faint edge to its middle.
inline constexpr formats::Vga6 kRoomFaint{0, 5, 0};
inline constexpr formats::Vga6 kRoomSoft{1, 14, 1};
inline constexpr formats::Vga6 kRoomLine{0, 19, 0};

}  // namespace openmoo2::ui::book_look
