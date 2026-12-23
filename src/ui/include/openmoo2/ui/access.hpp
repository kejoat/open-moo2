// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// What the accessibility switches (#297, docs/design/accessibility.md) change in the drawing. The app sets the switches
// once (effective ones, so Classic has all off); the drawing code asks here. With every switch off each function below
// does nothing or gives back what it got, so the pictures are the original's.
#include <cstddef>
#include <cstdint>

#include "openmoo2/core/access_settings.hpp"
#include "openmoo2/core/comfort_settings.hpp"
#include "openmoo2/render/geometry.hpp"
#include "openmoo2/render/pattern_line.hpp"
#include "openmoo2/ui/surface.hpp"

namespace openmoo2::ui {

// The accessibility switches in use, set at start and by the settings.
[[nodiscard]] const AccessSettings& access_look() noexcept;
void set_access_look(const AccessSettings& switches, Language language = Language::english) noexcept;
// The language of the letters of the star classes.
[[nodiscard]] Language access_language() noexcept;

// ---- signs ------------------------------------------------------------------------------------------------------

inline constexpr std::int32_t kSignSize = 7;  // the shape itself
inline constexpr std::int32_t kSignBox = 9;   // with its black rim
inline constexpr std::size_t kSignCount = 8;  // one per empire colour

// True where the shape of empire colour `colour` (0..7) has a pixel; x, y in 0..kSignSize - 1.
[[nodiscard]] bool sign_pixel(std::size_t colour, std::int32_t x, std::int32_t y) noexcept;
// Whether the switch `signs` is on.
[[nodiscard]] bool access_signs() noexcept;
// With the switch `signs`: the shape of the empire colour in white with a black rim, its box centred at `centre`.
// Colours of 8 and more (monsters, nobody) have no shape. Kept inside the surface's clip.
void draw_empire_sign(Surface& surface, render::Point centre, std::size_t colour);

// ---- colours ----------------------------------------------------------------------------------------------------

// The pattern of a line that means "yours / possible" (`good`) or "foreign / impossible". With `line_colours` in blue
// or orange of the palette at hand, with `signs` the second kind dashed. `original` else.
[[nodiscard]] render::LinePattern access_line(const Surface& surface, bool good,
                                              const render::LinePattern& original) noexcept;
// The same in four steps from dim (0) to bright (3), for texts.
[[nodiscard]] std::uint8_t access_shade(const Surface& surface, bool good, std::size_t step,
                                        std::uint8_t original) noexcept;
// The index of a mark that is green ("good") or red in the original look.
[[nodiscard]] std::uint8_t access_mark(const Surface& surface, bool good, std::uint8_t original) noexcept;

}  // namespace openmoo2::ui
