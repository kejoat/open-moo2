// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Classic: a key that presses a field of the original sounds as a click on it (docs/re/game-audio.md, #1827).
#include <string_view>

#include "openmoo2/ui/screen.hpp"

namespace openmoo2::ui {

// The letter in small, the digit or the sign of a key, '\x1b' for Escape; 0 for every other key.
inline constexpr char kEscapeKey = '\x1b';
[[nodiscard]] char field_key(const InputEvent& event) noexcept;

// The sound of a key on the screen with this name; none for a key without a field and for the screens whose fields were
// not read. The lists of the GAME menu go by the name "game-menu-list".
[[nodiscard]] ClickSound original_key_sound(std::string_view screen, const InputEvent& event) noexcept;

}  // namespace openmoo2::ui
