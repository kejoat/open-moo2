// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The original's patterned line (docs/re/galaxy-map.md "Movement lines"): a line whose pixel k, counted from its
// lower end, carries entry (phase + k) mod 8 of an 8-entry colour pattern. The original clips it to its clip rectangle
// first (moving the end points, which also moves the pattern), orders it by row, and steps it with its own
// run-length variant of Bresenham: that exact pixel set is reproduced here.
#include <array>
#include <cstdint>
#include <span>

#include "openmoo2/render/framebuffer.hpp"
#include "openmoo2/render/geometry.hpp"
#include "openmoo2/render/sprite.hpp"

namespace openmoo2::render {

using LinePattern = std::array<std::uint8_t, 8>;

// Draws the patterned line between `a` and `b` (both end points included) with the clip rectangle `clip` (inclusive
// corners; null = the canvas only). `phase` is the pattern index of the first pixel: the caller's reading of the
// original's animation counter (0..7), see movement_line().
void draw_pattern_line(Framebuffer8& fb, Point a, Point b, const LinePattern& pattern, std::int32_t phase,
                       const ClipRect* clip) noexcept;

// The same line with a colour of its own for every pixel, counted from the upper end (the beams of the tactical screen,
// docs/re/tactical-animations.md). Pixels past the last colour are left out.
void draw_colour_line(Framebuffer8& fb, Point a, Point b, std::span<const std::uint8_t> colours,
                      const ClipRect* clip) noexcept;

// What the galaxy map does for the line from a fleet icon's centre `from` to a star's centre `to`: the original picks
// the pattern order and the start phase from the line's direction so that the pattern appears to move along the line
// as its animation counter `counter` (0..7) rises.
void movement_line(Framebuffer8& fb, Point from, Point to, const LinePattern& pattern, std::int32_t counter,
                   const ClipRect* clip) noexcept;

}  // namespace openmoo2::render
