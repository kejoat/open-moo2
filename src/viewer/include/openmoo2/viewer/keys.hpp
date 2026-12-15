// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Keys as the viewer's model sees them (no SDL types): the platform layer hands over SDL keycodes, key_from_sdl()
// maps them. Letters and punctuation arrive as Key::character with the (lower-case) character in `ch`.
#include <cstdint>
#include <optional>
#include <string_view>

namespace openmoo2::viewer {

enum class Key : std::uint8_t {
    none,
    up,
    down,
    left,
    right,
    page_up,
    page_down,
    home,
    end,
    enter,
    backspace,
    escape,
    space,
    tab,
    f1,
    f11,
    character,
};

struct KeyPress {
    Key key = Key::none;
    char ch = 0;  // Key::character only: lower-case letter, digit or punctuation
    friend bool operator==(const KeyPress&, const KeyPress&) = default;
};

// SDL3 keycode (SDL_Keycode) to KeyPress; Key::none for keys the viewer does not use.
[[nodiscard]] KeyPress key_from_sdl(std::uint32_t keycode) noexcept;

// Names for scripted key presses (--keys): up down left right pgup pgdn home end enter backspace esc space tab f1
// f11, a single character (a..z, 0..9, [ ] , . - =), or "plus"/"minus".
[[nodiscard]] std::optional<KeyPress> parse_key_name(std::string_view name) noexcept;

}  // namespace openmoo2::viewer
