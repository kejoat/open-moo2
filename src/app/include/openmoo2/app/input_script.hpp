// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Scripted input for headless test runs (--input-script): events at fixed ticks, fed into the screen stack through the
// same InputEvent path the translated SDL events take. Format, one command per line ('#' starts a comment):
//   at <tick> key <name>              <name>: escape enter backspace tab space left right up down page_up page_down
//                                     home end f1..f12, a letter a-z or a digit 0-9; optional prefix shift+ ctrl+ alt+
//   at <tick> hold <name> <ticks>     the same, held down for so long: an arrow walks on where the screen allows it
//   at <tick> key <pad key>           a key of the number pad: pad_0 .. pad_9 pad_point pad_enter pad_plus pad_minus
//                                     pad_divide pad_multiply, with the same prefixes. It goes in as an event of SDL
//                                     and takes effect one tick later
//   at <tick> text <characters>       typed into the open text field as the system's keyboard makes them, UTF-8, also
//   one
//                                     tick later; U+0023 writes a character by its number (for a blank and '#')
//   at <tick> numlock on|off          Num Lock for the pad keys from this line of the file on (at the start: on)
//   at <tick> shift on|off            holds the Shift key down, or lets it go (buttons that show their second use)
//   at <tick> ctrl on|off             the same for Ctrl, for `window_click`: with it the left button is the right one
//   at <tick> click <x> <y> [button]  move, press and release; x 0..639, y 0..479 (pixels of a --snap picture,
//                                     so more with --canvas-width/-height); button left (default), right or middle
//   at <tick> press <x> <y> [button]  move and press / move and release: a held button, a drag
//   at <tick> release <x> <y> [button]
//   at <tick> move <x> <y>            move the mouse only
//   at <tick> window_click <x> <y>    a click with the left button at a pixel of the window, whatever size the picture
//                                     has there. It goes in as events of SDL and takes effect one tick later
//   at <tick> close                   close the program's window as the player does: the running game goes to slot 10.
//                                     Needs a --save-dir of the run's own (script_close_problem, save_slots.hpp)
//   at <tick> window <w> <h>          another size of the window, as if its edge was dragged (runs without a visible
//                                     window only; seen in pictures with --canvas-width window)
//   at <tick> minimise on|off         the window counts as minimised, or no longer (runs without a visible window
//                                     only)
// A tick is the index of the main loop frame (0 = the first); in a headless run it is also the screen clock. Events of
// one tick run in file order, before that frame's tick and drawing.
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/render/geometry.hpp"
#include "openmoo2/ui/input.hpp"

namespace openmoo2::app {

// One input of a script and the screen tick it happens at.
struct ScriptedEvent {
    std::int64_t tick = 0;
    ui::InputEvent event{};
    bool close_window = false;                 // the command 'close'; `event` is empty then
    render::Size window{};                     // the command 'window'; empty for all others
    std::optional<bool> shift{};               // the command 'shift'; `event` is empty then
    std::optional<bool> ctrl{};                // the same for 'ctrl'
    std::optional<bool> minimise{};            // the command 'minimise'; `event` is empty then
    std::uint32_t pad_key = 0;                 // a key of the number pad (platform::keys); `event` is empty then
    std::uint8_t pad_modifiers = 0;            // its platform::kMod* bits
    bool held = false;                         // the command 'hold': its press ...
    bool let_go = false;                       // ... and its end; `event` is empty then
    bool num_lock = true;                      // and Num Lock while it is pressed
    std::uint32_t character = 0;               // the command 'text': one character of it (a code point)
    std::optional<render::Point> in_window{};  // the command 'window_click'; `event` is empty then
    // It goes in as an event of SDL and so arrives one frame later.
    [[nodiscard]] bool unseen() const noexcept { return pad_key != 0 || character != 0 || in_window; }
};

// A parsed --input-script file.
struct InputScript {
    std::vector<ScriptedEvent> events;  // sorted by tick, file order within a tick
    [[nodiscard]] bool closes_window() const noexcept;
    [[nodiscard]] bool resizes_window() const noexcept;
};

// `source` names the file in error messages. Errors name file, line and the offending value.
// `area` limits the mouse positions.
[[nodiscard]] Expected<InputScript, std::string> parse_input_script(std::string_view text, std::string_view source,
                                                                    render::Size area = {640, 480});

// Reads and parses a script file.
[[nodiscard]] Expected<InputScript, std::string> load_input_script(const std::string& path,
                                                                   render::Size area = {640, 480});

}  // namespace openmoo2::app
