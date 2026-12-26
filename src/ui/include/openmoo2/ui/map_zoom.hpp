// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The original's own zoom of the galaxy map (docs/re/galaxy-map.md "Zoom", issue #242), used by Classic: ZOOM + shows a
// frame that follows the pointer, a click enlarges what lies inside it, ZOOM - goes one scale back, a right click moves
// the view. The Remake has its camera instead (map_camera.hpp). Presentation only, never part of a save.
#include <array>
#include <cstddef>
#include <cstdint>

#include "openmoo2/render/geometry.hpp"
#include "openmoo2/ui/map_camera.hpp"
#include "openmoo2/ui/surface.hpp"

namespace openmoo2::ui {

// What the original remembers of the view: survives a turn end, starts as the whole galaxy for a loaded game.
struct MapZoomView {
    std::uint16_t scale = 0;                   // tenths of a galaxy unit per pixel; 0 = the whole galaxy
    render::Point corner{};                    // galaxy point at the window's top left corner
    std::array<render::Point, 3> starfield{};  // offsets of the three starfield layers
    friend bool operator==(const MapZoomView&, const MapZoomView&) = default;
};

// The scale of a zoom step: 0 = 10, 1 = 15, 2 = 20, else 30, never more than the whole galaxy's.
[[nodiscard]] std::uint16_t zoom_step_scale(std::int32_t step, std::uint16_t whole_scale) noexcept;

// The frame for the pointer at `pointer`: as large as the window at `to` looks at `from`, its top left corner at the
// pointer, kept inside the window. (The original's right limit is 9 pixels too far out when the pointer itself is
// inside it: the frame may then stand on the window's border.) Both corners belong to the frame.
[[nodiscard]] render::ClipRect zoom_frame(render::Point pointer, std::uint16_t from, std::uint16_t to) noexcept;

// The view after a click with the frame at `frame`.
[[nodiscard]] MapZoomView zoomed_into(const MapZoomView& view, const render::ClipRect& frame, std::uint16_t from,
                                      std::uint16_t to) noexcept;
// One scale back: the sprite steps before and after decide how far the corner moves.
[[nodiscard]] MapZoomView zoomed_back(const MapZoomView& view, std::uint16_t to, std::uint16_t whole_scale,
                                      std::int32_t steps) noexcept;
// A right click at `pointer`: that point comes to the middle, as far as the galaxy reaches.
[[nodiscard]] MapZoomView recentred(const MapZoomView& view, render::Point pointer, const MapExtent& extent) noexcept;
// A window of a star opens: the galaxy point `at` comes to the middle at once, as far as the galaxy reaches (0x8238B).
[[nodiscard]] MapZoomView centred_at(const MapZoomView& view, render::Point at, const MapExtent& extent) noexcept;

// Draws the choice over the finished map: everything in the window but the inside of `frame` at half brightness, and
// the frame's moving pattern (`phase` counts its steps). `left`: the colours the original still has in its palette from
// the last box over the map (GalaxyMapScreen::left_palette); null = the surface's.
void draw_zoom_frame(Surface& surface, const render::ClipRect& frame, std::uint8_t phase,
                     const formats::Vga6Palette* left = nullptr);

}  // namespace openmoo2::ui
