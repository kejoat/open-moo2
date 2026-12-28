// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The bar of the replay (#1894, Remake, docs/design/replay.md): it stands exactly where the galaxy map has its bar of
// buttons, and its metal is that bar's, taken from the player's frame picture at run time. The six buttons and ZOOM
// give way to one plate with a recessed field for the status line and the replay's own buttons below it; the last one
// stands in the place of TURN. Nothing else of the map is covered. The places are pure and tested without game data.
#include <array>
#include <cstddef>
#include <cstdint>

#include "openmoo2/render/geometry.hpp"
#include "openmoo2/render/sprite.hpp"
#include "openmoo2/ui/map_layout.hpp"
#include "openmoo2/ui/native_look.hpp"
#include "openmoo2/ui/surface.hpp"

namespace openmoo2::ui {

inline constexpr std::size_t kReplayBarButtons = 8;

// Where the parts of the bar are on a map of this size.
struct ReplayBarPlaces {
    render::Rect bar{};                                     // the place of the map's six buttons and ZOOM
    render::Rect field{};                                   // the recessed field with its frame
    render::Rect line{};                                    // the dark inside of it: room for the status line
    std::array<render::Rect, kReplayBarButtons> buttons{};  // from left to right, the last one in the turn's place
    render::Rect turn{};                                    // the recess of the map's TURN button
    [[nodiscard]] static ReplayBarPlaces for_map(const MapLayout& map) noexcept;
};

// The metal of the bar in the frame picture's own colours: the plate with the empty field. Its corner belongs at the
// corner of `ReplayBarPlaces::bar`. Empty when the frame is not the map's 640x480 picture.
[[nodiscard]] PixelImage make_replay_bar(const render::Sprite& frame, const MapLayout& map);
// Puts it over a map drawn with the same frame (its palette is the surface's) and empties the recess of TURN.
void draw_replay_bar(Surface& surface, const PixelImage& picture, const ReplayBarPlaces& places);

}  // namespace openmoo2::ui
