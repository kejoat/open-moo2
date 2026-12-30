// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The button CODEX beside RETURN on the information screen of the Remake (#2480, S196): it opens the encyclopedia. Its
// plate is that of RETURN out of the player's own picture, shown a second time; the word is in our own letters.
#include <cstdint>

#include "openmoo2/formats/picture.hpp"
#include "openmoo2/render/geometry.hpp"
#include "openmoo2/render/sprite.hpp"
#include "openmoo2/ui/wide_info.hpp"

namespace openmoo2::ui {

// RETURN's field at 640x480.
inline constexpr render::Rect kInfoReturn{535, 434, 91, 30};
// By so much the frame of RETURN reaches farther to the left with a second plate in it.
inline constexpr std::int32_t kCodexColumns = 74;

// Whether a window of this size has room for it on every page: in 4:3 the four buttons of the history end where its
// plate would stand (Q154).
[[nodiscard]] bool codex_fits(render::Size canvas) noexcept;
// Its field, which ends where the one of RETURN begins.
[[nodiscard]] render::Rect codex_field(const InfoPlaces& places) noexcept;
// The screen's frame, in the size of `places`, with the second plate. `colours`: those of the picture.
[[nodiscard]] render::Sprite with_codex(const render::Sprite& frame, const InfoPlaces& places,
                                        const formats::PalettePart& colours);

}  // namespace openmoo2::ui
