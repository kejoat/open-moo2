// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Places in the panels of the game menu (docs/re/game-menu.md), shared by its drawing and its input.
#include <array>
#include <cstddef>
#include <cstdint>

#include "openmoo2/ui/game_menu.hpp"

namespace openmoo2::ui {

// The panel's rectangle on the screen.
[[nodiscard]] render::Rect game_menu_panel(const GameMenuArt& art, GameMenuPage page);
// Whether a button of the Remake's first page has no use now.
[[nodiscard]] bool game_menu_dimmed(const GameMenuState& state, std::size_t button) noexcept;
[[nodiscard]] render::TextStyle game_menu_row_style(const GameMenuArt& art, std::size_t font, bool bright);

// Places of the game menu's parts, shared by drawing and input.
namespace game_menu {

inline constexpr std::array<GameMenuButton, 6> kMainButtons{GameMenuButton::save,     GameMenuButton::load,
                                                            GameMenuButton::new_game, GameMenuButton::quit,
                                                            GameMenuButton::settings, GameMenuButton::close};
inline constexpr std::array<render::Point, 6> kMainButtonAt{
    {{40, 43}, {147, 43}, {40, 88}, {147, 88}, {40, 307}, {151, 307}}};
inline constexpr std::array<std::int32_t, 2> kSliderY{194, 216};
inline constexpr std::int32_t kSliderX = 62;
inline constexpr std::int32_t kSliderHeight = 12;

inline constexpr render::Point kOptionAt{26, 41};
inline constexpr std::int32_t kOptionPitch = 17;
inline constexpr std::int32_t kOptionTextX = 52;
inline constexpr std::int32_t kOptionKeyX = kOptionTextX + 0x96;
inline constexpr std::int32_t kOptionWidth = 226;
// The original's two fields of a switch (field table, 2026-12-28): the box 23 pixels wide, then its text; both 13 high.
inline constexpr std::int32_t kOptionBoxWidth = 23, kOptionFieldWidth = 218, kOptionFieldHeight = 13;
inline constexpr std::array<int, kGameOptionCount> kOptionKeys{1, 2, 3, 0, 4, 5, 6, 7, 8, 0, 0, 0, 0};  // ALT + F key
inline constexpr render::Point kAcceptAt{97, 338};

inline constexpr std::array<GameMenuButton, 2> kListButtons{GameMenuButton::confirm, GameMenuButton::cancel};
inline constexpr std::array<render::Point, 2> kLoadButtonAt{{{37, 337}, {171, 338}}};
inline constexpr std::array<render::Point, 2> kSaveButtonAt{{{37, 338}, {171, 338}}};
inline constexpr std::int32_t kRowX = 29;
inline constexpr std::int32_t kRowY = 24;
inline constexpr std::int32_t kRowPitch = 31;
inline constexpr std::int32_t kRowWidth = 198;
inline constexpr std::int32_t kRowHeight = 25;
inline constexpr std::int32_t kLineLeft = 22;  // a line between the rails of the panel
inline constexpr std::int32_t kLineWidth = 232;
inline constexpr std::int32_t kIconX = 228;
inline constexpr std::int32_t kIconDown = 12;
inline constexpr std::int32_t kNameX = 32;
inline constexpr std::int32_t kSaveNameX = 36;  // the name field of the save page is inset
inline constexpr std::int32_t kSaveLineX = 34;  // and so is its second line
inline constexpr std::int32_t kSecondLineDown = 14;
inline constexpr std::int32_t kDateRight = 100;
inline constexpr std::size_t kNameFont = 2;
inline constexpr std::size_t kDateFont = 1;
// The switch between several lists (the remake's own): in the gap between the two buttons.
inline constexpr render::Rect kPager{105, 336, 66, 24};

}  // namespace game_menu
}  // namespace openmoo2::ui
