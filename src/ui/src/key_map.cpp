// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/key_map.hpp"

#include <algorithm>
#include <array>

#include "openmoo2/ui/comfort_keys.hpp"

namespace openmoo2::ui {
namespace {

// The screens the scopes name; in_key_scope is asked about each to find overlaps.
constexpr std::array<std::string_view, 15> kSomeScreens{
    "star-system-popup", "galaxy-map", "fleet-panel", "fleets", "colonies-list", "colony",   "build",      "main-menu",
    "planets-list",      "info",       "leaders",     "races",  "help-box",      "tactical", "ship-design"};

// Whether two scopes share a screen.
bool overlap(KeyScope a, KeyScope b) noexcept {
    return std::ranges::any_of(kSomeScreens,
                               [&](std::string_view s) { return in_key_scope(a, s) && in_key_scope(b, s); });
}

// Punctuation is found on other keys on every keyboard: Shift does not count for it.
// Whether two chords are the same key press.
bool same_key(const KeyChord& a, const KeyChord& b) noexcept {
    const bool punctuation =
        a.kind == KeyChord::Kind::character && (a.code < 'a' || a.code > 'z') && (a.code < '0' || a.code > '9');
    return a.kind == b.kind && a.code == b.code && (punctuation || a.shift == b.shift);
}

// The action whose key opens and closes the window; empty for every other screen.
std::string_view window_action(std::string_view screen) noexcept {
    if (screen == "message-log") {
        return "messages";
    }
    if (screen == "notes") {
        return "notes";
    }
    return screen == "build-lists" ? "build_lists" : "";
}

// The key event as if the chord had been pressed.
InputEvent with_key(InputEvent event, const KeyChord& chord) noexcept {
    event.shift = chord.shift;
    event.character = 0;
    event.number = 0;
    switch (chord.kind) {
        case KeyChord::Kind::character:
            event.key = Key::character;
            event.character = chord.code;
            break;
        case KeyChord::Kind::function:
            event.key = Key::function;
            event.number = static_cast<std::uint8_t>(chord.code);
            break;
        case KeyChord::Kind::tab:
            event.key = Key::tab;
            break;
        case KeyChord::Kind::space:
            event.key = Key::space;
            break;
        case KeyChord::Kind::none:
            event.key = Key::other;
            break;
    }
    return event;
}

}  // namespace

// Whether a key of this scope works on the named screen.
bool in_key_scope(KeyScope scope, std::string_view screen) noexcept {
    if (screen == kKeyPageName) {
        return false;
    }
    switch (scope) {
        case KeyScope::help:
            return screen != "settings";
        case KeyScope::map:
            return screen == "galaxy-map";
        case KeyScope::map_star:
            return screen == "galaxy-map" || screen == "star-system-popup";
        case KeyScope::main:
            return is_main_screen(screen);
        case KeyScope::save:
            return is_save_screen(screen);
        case KeyScope::load:
            return is_main_screen(screen) || is_battle_screen(screen) || screen == "main-menu";
        case KeyScope::map_fleet:
            return screen == "galaxy-map" || screen == "fleet-panel";
        case KeyScope::fleet_panel:
            return screen == "fleet-panel";
        case KeyScope::fleets:
            return screen == "fleet-panel" || screen == "fleets";
        case KeyScope::lists:
            return screen == "colony" || screen == "build" || screen == "colonies-list";
        case KeyScope::orders:
            return is_order_screen(screen);
        case KeyScope::book:
            return is_book_screen(screen);
        case KeyScope::battle:
            return screen == "tactical";
        case KeyScope::design:
            return screen == "ship-design";
        case KeyScope::build:
            return screen == "build";
    }
    return false;
}

// The chord a key event stands for; none for keys that cannot be bound.
KeyChord chord_of(const InputEvent& event) noexcept {
    KeyChord out{KeyChord::Kind::none, 0, event.shift};
    switch (event.key) {
        case Key::character:
            out.kind = KeyChord::Kind::character;
            out.code = event.character;
            break;
        case Key::function:
            out.kind = KeyChord::Kind::function;
            out.code = static_cast<char>(event.number);
            break;
        case Key::tab:
            out.kind = KeyChord::Kind::tab;
            break;
        case Key::space:
            out.kind = KeyChord::Kind::space;
            break;
        default:
            break;
    }
    return out;
}

// Translates a pressed key into the action's own key; nothing for a key moved away.
std::optional<InputEvent> apply_key_bindings(std::string_view screen, const InputEvent& event,
                                             const KeyBindings& bindings) {
    const KeyChord pressed = chord_of(event);
    if (event.type != InputEvent::Type::key_down || event.ctrl || event.alt || pressed.none()) {
        return event;
    }
    const bool typed = pressed.kind == KeyChord::Kind::character || pressed.kind == KeyChord::Kind::space;
    const std::string_view closes = window_action(screen);
    bool moved_away = false;
    for (std::size_t i = 0; i < kKeyActions.size(); ++i) {
        const KeyAction& action = kKeyActions[i];
        for (std::size_t slot = 0; slot < 2; ++slot) {
            // The player's own key of a window closes it, too; the window knows only the program's key.
            if (!closes.empty() && action.id == closes && !bindings.keys[i][slot].none() &&
                same_key(bindings.keys[i][slot], pressed)) {
                return with_key(event, action.keys[0]);
            }
            if (!in_key_scope(action.scope[slot], screen)) {
                continue;
            }
            const bool everywhere = action.scope[slot] == KeyScope::help || action.scope[slot] == KeyScope::save;
            if (everywhere && typed && !is_main_screen(screen)) {
                continue;  // a letter may be part of a name being typed there, or an answer
            }
            if (typed && is_battle_screen(screen) && action.scope[slot] != KeyScope::battle) {
                continue;  // the battle's own letters
            }
            const KeyChord& own = bindings.keys[i][slot];
            const KeyChord& known = action.keys[slot].none() ? action.keys[0] : action.keys[slot];
            if (!own.none() && same_key(own, pressed)) {
                return own == action.keys[slot] || known.none() ? event : with_key(event, known);
            }
            moved_away = moved_away ||
                         (!action.keys[slot].none() && same_key(action.keys[slot], pressed) && !same_key(own, pressed));
        }
    }
    return moved_away ? std::nullopt : std::optional{event};
}

// Other actions on the same key on a shared screen.
std::vector<std::size_t> key_conflicts(const KeyBindings& bindings, std::size_t action, std::size_t slot) {
    std::vector<std::size_t> out;
    const KeyChord& chord = bindings.keys[action][slot];
    for (std::size_t i = 0; !chord.none() && i < kKeyActions.size(); ++i) {
        for (std::size_t s = 0; s < 2; ++s) {
            if ((i != action || s != slot) && same_key(bindings.keys[i][s], chord) &&
                overlap(kKeyActions[action].scope[slot], kKeyActions[i].scope[s])) {
                out.push_back(i);
                break;
            }
        }
    }
    return out;
}

// A help line's keys with the player's own bindings put in.
std::string bound_help_keys(std::string_view keys, const KeyBindings& bindings, Language language,
                            std::string_view action_id) {
    constexpr std::array<std::string_view, 6> kSeparators{"  or  ", "  oder  ", " / ", " and ", " und ", ", "};
    const auto replaced = [&](std::string_view token) -> std::string {
        for (std::size_t i = 0; i < kKeyActions.size(); ++i) {
            const KeyAction& action = kKeyActions[i];
            for (std::size_t slot = 0; slot < 2; ++slot) {
                if (action.keys[slot].none() || (!action_id.empty() && action.id != action_id) ||
                    shown_key(action.keys[slot], language) != token) {
                    continue;
                }
                std::string out = bindings.keys[i][slot].none() ? "" : shown_key(bindings.keys[i][slot], language);
                if (action.keys[1].none() && !bindings.keys[i][1].none()) {  // a second key the player added
                    out += std::string{out.empty() ? "" : " / "} + shown_key(bindings.keys[i][1], language);
                }
                return out;
            }
        }
        return std::string{token};
    };
    // An action without a key: a dash in a line of several actions (#884). Two keys of one action, or a line with the
    // minus key in it, leave the key out.
    const auto leaves_out = [](std::string_view joint) {
        return joint.size() > 3;
    };  // "or" and "and", not " / " and ", "
    std::string out;
    bool any = false;
    std::string_view rest = keys;
    std::string_view joint;
    while (true) {
        std::size_t at = std::string_view::npos;
        std::string_view found;
        for (const std::string_view s : kSeparators) {
            if (const std::size_t p = rest.find(s); p < at) {
                at = p;
                found = s;
            }
        }
        std::string part = replaced(rest.substr(0, at));
        any = any || !part.empty();
        if (part.empty() && !(joint.empty() && found.empty()) && !leaves_out(joint) && !leaves_out(found)) {
            part = "-";
        }
        if (!part.empty()) {
            out += std::string{out.empty() ? "" : joint} + part;
        }
        if (at == std::string_view::npos) {
            break;
        }
        joint = found;
        rest.remove_prefix(at + found.size());
    }
    return any ? out : std::string{"-"};
}

}  // namespace openmoo2::ui
