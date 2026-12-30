// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The button CODEX beside RETURN on the information screen of the Remake (#2480, S196, S197): it opens the
// encyclopedia. Its plate is that of RETURN out of the player's own picture, shown a second time; the word is in our
// own letters, as high, wide and heavy as RETURN's.
#include <cstddef>
#include <cstdint>

#include "openmoo2/formats/picture.hpp"
#include "openmoo2/render/geometry.hpp"
#include "openmoo2/render/sprite.hpp"
#include "openmoo2/ui/wide_info.hpp"

namespace openmoo2::ui {

// RETURN's field at 640x480.
inline constexpr render::Rect kInfoReturn{535, 434, 91, 30};
// The shining plate in it, without its rim.
inline constexpr render::Rect kInfoPlate{546, 439, 65, 20};
// By so much the frame of RETURN reaches farther to the left with a second plate in it.
inline constexpr std::int32_t kCodexColumns = 74;

// Its field, up to the rim of its plate, and the one of RETURN, which begins there while CODEX is shown.
[[nodiscard]] render::Rect codex_field(const InfoPlaces& places) noexcept;
[[nodiscard]] render::Rect return_field(const InfoPlaces& places) noexcept;
// The picture of RETURN held down without the old left end of the frame, where CODEX's plate is now, and without the
// edge of its old joint, where the pipes run on; it is drawn so many columns farther to the right.
inline constexpr std::int32_t kOldFrameEnd = 5;
[[nodiscard]] render::Sprite return_beside_codex(const render::Sprite& pressed);
// Whether a picture of RETURN held down shows anything else than `background` with its corner at `at` of the 640x480
// screen. The original's own does not: it is the same to the dot, so nothing is seen there (compared 2026-12-30). A mod
// may bring another one.
[[nodiscard]] bool shows_press(const render::Sprite& background, const render::Sprite& pressed, render::Point at);
// The plate with its corner `at` in the finished frame, held down as the buttons of the leaders screen: it goes one dot
// to the right and down, and its word is lit in orange (#2621). Remake only. Made of the frame's own picture.
[[nodiscard]] render::Sprite pressed_plate(const render::Sprite& frame, render::Point at,
                                           const formats::PalettePart& colours);
// Where the four buttons below the history stand: in one row, but in two in a window so narrow that the row would end
// below CODEX (S197). Without CODEX they stand as in the original.
[[nodiscard]] render::Point graph_button_at(const InfoPlaces& places, std::size_t graph) noexcept;
// MORE of the race statistics, a little farther to the left where CODEX would touch it.
[[nodiscard]] render::Point more_button_at(const InfoPlaces& places) noexcept;
// The screen's frame, in the size of `places`, with the second plate. `colours`: those of the picture.
[[nodiscard]] render::Sprite with_codex(const render::Sprite& frame, const InfoPlaces& places,
                                        const formats::PalettePart& colours);

}  // namespace openmoo2::ui
