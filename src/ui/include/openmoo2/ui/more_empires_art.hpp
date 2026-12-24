// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Pictures of the new-game windows for 9 to 13 empires (#632, docs/design/more-empires.md "What step 10 built"). The
// player's data has a stone number for 2 to 8 players and a window for eight banners; what is missing is put together
// from the parts of these pictures, in memory only.
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>

#include "openmoo2/formats/palette.hpp"
#include "openmoo2/render/geometry.hpp"
#include "openmoo2/render/sprite.hpp"
#include "openmoo2/sim/new_game.hpp"

namespace openmoo2::ui {

// ---- the number of players ----------------------------------------------------------------------------------------

inline constexpr std::size_t kNumberPictures = 7;  // 2 to 8 players
// The stone number `players` (9 to 13) in front of the landscape of the eight. `palette`: the colours of the pictures.
[[nodiscard]] render::Sprite make_player_number(
    std::span<const std::shared_ptr<const render::Sprite>, kNumberPictures> pictures, int players,
    const formats::Vga6Palette& palette);
// A question mark of the same stone for a random number (#705): the arch of the two and a dot.
[[nodiscard]] render::Sprite make_random_number(
    std::span<const std::shared_ptr<const render::Sprite>, kNumberPictures> pictures,
    const formats::Vga6Palette& palette);

// ---- the window of the banners ------------------------------------------------------------------------------------

inline constexpr render::Size kManyBannersPanel{556, 408};
inline constexpr render::Point kManyBannersPanelAt{42, 30};
inline constexpr std::array<std::size_t, 3> kManyBannersRows{5, 4, 4};
// Top-left corner of a banner's opening in the window for 13, in the window's own pixels.
[[nodiscard]] render::Point many_banners_opening(std::size_t banner) noexcept;
// The window with three rows of openings from the one with two rows of four.
[[nodiscard]] render::Sprite make_many_banners_panel(const render::Sprite& panel);

}  // namespace openmoo2::ui
