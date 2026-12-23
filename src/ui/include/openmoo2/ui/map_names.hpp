// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Where the names of stars go on a small map (#469): beside, above or below their star, never over each other, over
// another star, over a fleet icon or over the map's edge, nor right beside another named star. A pure rule on
// rectangles, so crowded maps can be tested without pictures. A star that must have its name (#524) may also get it
// a little farther away, with a thin line to the star, or in the place of a name that need not be there.
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#include "openmoo2/render/geometry.hpp"

namespace openmoo2::ui {

// A star that wants a name: the sizes of its texts, the longest text first ("star (leader)"), the bare name last.
struct MapNameWish {
    render::Point star{};
    std::vector<render::Size> texts{};
    bool must = false;  // a leader is there or on the way: farther places and places of other names are tried too
};

// The place found: which text and its box; text -1 = there is no room for this name.
struct MapNamePlace {
    std::int32_t text = -1;
    render::Rect box{};
    bool linked = false;  // farther away: draw a thin line `from` the star `to` the box
    render::Point from{};
    render::Point to{};
    friend bool operator==(const MapNamePlace&, const MapNamePlace&) = default;
};

// One place per wish. First every star gets its shortest text, the earlier wishes first; a name in the way moves aside
// if it can. Then the longer texts are put in where there is still room. `taken`: what no name may touch.
[[nodiscard]] std::vector<MapNamePlace> place_map_names(std::span<const MapNameWish> wishes,
                                                        std::span<const render::Rect> taken,
                                                        const render::Rect& inside);

[[nodiscard]] constexpr bool overlaps(const render::Rect& a, const render::Rect& b) noexcept {
    return a.x < b.x + b.w && b.x < a.x + a.w && a.y < b.y + b.h && b.y < a.y + a.h;
}

}  // namespace openmoo2::ui
