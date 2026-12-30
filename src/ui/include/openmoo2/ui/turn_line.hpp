// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The quiet line that says that a turn is being worked out (#2506, docs/design/turn-moments.md, Remake only): letters
// without a box over the finished picture, under GAME or above ZOOM where the map is seen.
#include <cstdint>
#include <string_view>

#include "openmoo2/render/framebuffer.hpp"
#include "openmoo2/render/geometry.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/ui/map_layout.hpp"

namespace openmoo2::ui {

enum class LineSide : std::uint8_t { top, bottom };
// Where the line stands: under GAME (top) or above ZOOM (bottom). The only place to change.
inline constexpr LineSide kTurnLineSide = LineSide::top;

// The middle of the line's upper edge, at the bottom that of its lower edge.
struct TurnLinePlace {
    render::Point at{};
    LineSide side = LineSide::top;
    friend bool operator==(const TurnLinePlace&, const TurnLinePlace&) = default;
};
// On the map: centred on the button, inside the map window. In dots of the map's picture.
[[nodiscard]] TurnLinePlace turn_line_on_map(const MapLayout& map, LineSide side) noexcept;
// On any other picture: in the middle of its upper edge, at the bottom above the row of buttons.
[[nodiscard]] TurnLinePlace turn_line_on(render::Size picture, LineSide side) noexcept;

// Lays the line over a finished picture, whose palette is gone. `at` and `side` as above, in dots of that picture;
// `factor`: its dots per dot of a letter. Returns the place it takes; nothing outside of it is touched.
render::Rect lay_turn_line(render::Rgba32Image& picture, const render::FontSet& fonts, std::string_view utf8,
                           const TurnLinePlace& place, std::int32_t factor);

}  // namespace openmoo2::ui
