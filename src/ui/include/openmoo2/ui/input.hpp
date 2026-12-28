// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Input as the screens see it (docs/design/ui-screens.md): platform-independent events, mouse positions already mapped
// to screen pixels (the 640x480 Classic screen, also in Modern presentation; only a wide screen sees more columns). The
// app translates the platform's events (SDL keycodes, window pixels) into these; screens never see SDL or window
// coordinates.
#include <cstdint>

#include "openmoo2/render/geometry.hpp"

namespace openmoo2::ui {

// The keys the screens know.
enum class Key : std::uint8_t {
    other,  // any key without a name here: no effect
    escape,
    enter,
    backspace,
    tab,
    space,
    left,
    right,
    up,
    down,
    page_up,
    page_down,
    home,
    end,
    del,       // the delete key
    function,  // F1..F12: InputEvent::number holds 1..12
    // a letter, digit, '-', '+', ',', '.', '/' or '*' (number pad): InputEvent::character holds it ('a'-'z' lower case,
    // as labelled)
    character,
};

// The mouse buttons told apart.
enum class MouseButton : std::uint8_t { left, right, middle };

// One key press or mouse event.
struct InputEvent {
    // mouse_wheel (#197): `wheel` rows scrolled (positive = up, away from the user), `pos` the pointer; it is delivered
    // with button = middle, so screens that only look for left button events never mistake it for a release.
    enum class Type : std::uint8_t { key_down, mouse_move, mouse_down, mouse_up, mouse_wheel };
    Type type = Type::key_down;
    Key key = Key::other;
    char character = 0;       // Key::character
    char sign = 0;            // key_down: '<' or '>' when the press writes it, on whichever key (ui::with_sign)
    std::uint8_t number = 0;  // Key::function: 1..12
    bool shift = false;
    bool ctrl = false;
    bool alt = false;
    bool repeat = false;  // key_down: the key is held down, this is no new press
    // key_down: a letter pressed over a box of the map that has no use for it: it is the map's (key_map.hpp, #1804).
    bool of_map = false;
    render::Point pos{};  // mouse events: screen pixel (outside 0..639 / 0..479 on the bars of Modern presentation)
    MouseButton button = MouseButton::left;  // mouse_down / mouse_up
    std::int32_t wheel = 0;                  // mouse_wheel: rows (positive = up)
    // mouse_wheel: the same in 120ths of a row, exact (a touch pad sends small parts); 0 = not told, `wheel` counts.
    std::int32_t wheel_part = 0;
    // mouse_down / mouse_up: the click of the chosen button of a group that was let go beside the group (#347).
    bool off_group = false;
    // mouse_down / mouse_up: which click of a row it is, by the double click time of the player's system (#1406).
    int clicks = 1;
    // mouse events: the mark of the keyboard presses here, no hand: the spot inside the place says nothing (#1420).
    bool by_mark = false;
    // mouse_move: the hand rests, the picture under it has another size (app::PointerNews).
    bool rests = false;
};

}  // namespace openmoo2::ui
