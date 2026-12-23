// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// A film as large as the window allows (#520, docs/design/videos.md section 5b): its place in the window and the
// smooth enlargement. No SDL.
#include <cstdint>

#include "openmoo2/render/framebuffer.hpp"
#include "openmoo2/render/geometry.hpp"

namespace openmoo2::render {

// The largest place with the film's own proportions in the middle of the window: it touches both sides or top and
// bottom. Empty when the film or the window has no area.
[[nodiscard]] Rect film_place(Size film, Size window) noexcept;

// The largest factor of enlarge_smooth(): the graphics card stretches the rest, which no longer shows any pixels.
inline constexpr std::int32_t kFilmFactorMax = 4;

// The factor that prepares a film of this size for its place: the next whole number, 1 .. kFilmFactorMax.
[[nodiscard]] std::int32_t film_factor(Size film, Rect place) noexcept;

// Enlarges by a whole factor (1 .. kFilmFactorMax, others are limited to it) with a soft cubic curve over 4x4 pixels
// (Mitchell and Netravali, B = C = 1/3): no steps, hardly any halos. One colour stays that colour. `dst` is resized.
void enlarge_smooth(const Rgba32Image& src, std::int32_t factor, Rgba32Image& dst);

}  // namespace openmoo2::render
