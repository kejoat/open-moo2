// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// What the accessibility switches (#297, docs/design/accessibility.md) change in the drawing. The app sets the switches
// once (effective ones, so Classic has all off); the drawing code asks here. With every switch off each function below
// does nothing or gives back what it got, so the pictures are the original's.
#include <cstddef>
#include <cstdint>
#include <optional>

#include "openmoo2/core/access_settings.hpp"
#include "openmoo2/core/comfort_settings.hpp"
#include "openmoo2/render/geometry.hpp"
#include "openmoo2/render/pattern_line.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/ui/surface.hpp"

namespace openmoo2::ui {

// The accessibility switches in use, set at start and by the settings. `epilepsy` brings `calm` with it.
[[nodiscard]] const AccessSettings& access_look() noexcept;
void set_access_look(const AccessSettings& switches, Language language = Language::english) noexcept;
void set_access_language(Language language) noexcept;
// The language of the letters of the star classes.
[[nodiscard]] Language access_language() noexcept;

// ---- signs ------------------------------------------------------------------------------------------------------

inline constexpr std::int32_t kSignSize = 7;     // the shape itself
inline constexpr std::int32_t kSignBox = 9;      // with its black rim
inline constexpr std::size_t kSignCount = 13;    // shapes there are: for 13 empires (#434)
inline constexpr std::size_t kSignColours = 13;  // the empire colours; monsters and nobody have no shape

// True where the shape of empire colour `colour` (0..kSignCount - 1) has a pixel; x, y in 0..kSignSize - 1.
[[nodiscard]] bool sign_pixel(std::size_t colour, std::int32_t x, std::int32_t y) noexcept;
// Whether the switch `signs` is on.
[[nodiscard]] bool access_signs() noexcept;
// With the switch `signs`: the shape of the empire colour in white with a black rim, its box centred at `centre`.
// Numbers from kSignColours on have no shape. Kept inside the surface's clip. `ink`: another
// palette entry instead of white.
void draw_empire_sign(Surface& surface, render::Point centre, std::size_t colour,
                      std::optional<std::uint8_t> ink = std::nullopt);
// The same for a picture number (sim::colour_picture), as the fleet icons have: none for monsters and nobody.
void draw_picture_sign(Surface& surface, render::Point centre, std::size_t picture);
// With `signs`, on the small star maps: the owner's shape over a star that is already drawn, in the colour of the
// star's middle. `marker`: a picture number (sim::colour_picture); none for the star of nobody.
void draw_star_sign(Surface& surface, render::Point star, std::size_t marker);
// White letters with a black outline, for words and figures that only `signs` adds.
[[nodiscard]] render::TextStyle access_label(const Surface& surface, std::size_t font);

// ---- calm pictures ----------------------------------------------------------------------------------------------

// With the switch `calm`, where a blinking picture said which one is meant: four white corners just outside `box`.
// Nothing without it.
void draw_held_mark(Surface& surface, const render::Rect& box);

// The share in percent of a battle's flash that is shown; the rest is what lies under it. 100 without a switch.
inline constexpr int kCalmFlashPercent = 55;
inline constexpr int kEpilepsyFlashPercent = 80;
[[nodiscard]] int access_flash_percent() noexcept;

// With the switch `epilepsy` (#2498) something that flickers shows another picture only when this number goes up: every
// 13 ticks of the 60 a second, whatever the speed of the animations and of the battle. Any place then changes less than
// five times a second and flashes twice at most, however large it is; the guideline WCAG 2.3.1 allows three times.
inline constexpr int kSlowTicks = 13;
[[nodiscard]] int access_slow_step() noexcept;
// One tick of the 60 a second; the screen stack calls it.
void tick_access_clock() noexcept;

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
