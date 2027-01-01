// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/key_map.hpp"

#include <algorithm>
#include <array>

#include "openmoo2/ui/comfort_keys.hpp"
#include "openmoo2/ui/mod_panels.hpp"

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

// The letters and signs a screen reacts to itself, beside the actions of kKeyActions. A new letter of a screen gets
// its place here.
struct ScreenLetters {
    std::string_view screen;
    std::string_view letters;
    std::string_view english;
    std::string_view german;
};
constexpr std::array<ScreenLetters, 11> kScreenLetters{{
    {"galaxy-map", "o", "goals of a campaign", "Ziele einer Kampagne"},
    {"main-menu", "clnmhqaod", "main menu", "Hauptmenü"},
    {"colonies-list", "npfisrbmgdv+-", "colonies list", "Kolonieliste"},
    {"planets-list", "12345co+-", "planets list", "Planetenliste"},
    {"fleets", "sarluc+-,.", "fleets screen", "Flottenseite"},
    {"leaders", "pdhscxnk+-,.", "leaders screen", "Anführerseite"},
    {"races", "ardi", "races screen", "Völkerseite"},
    {"colony", "bal", "colony", "Kolonie"},
    {"build", "erdb", "build screen", "Bauliste"},
    {"ship-design", "lbmosa12345+-", "ship design", "Schiffsentwurf"},
    {"tactical", "coasbrwdtz", "battle", "Kampf"},
}};

// Whether a letter of this scope works on the screen; every other key does wherever its scope says.
bool letter_works(KeyScope scope, std::string_view screen) noexcept {
    if (!in_key_scope(scope, screen)) {
        return false;
    }
    if ((scope == KeyScope::help || scope == KeyScope::save) && !is_main_screen(screen)) {
        return false;  // it may be part of a name being typed there, or an answer
    }
    return !is_battle_screen(screen) || scope == KeyScope::battle ||
           scope == KeyScope::music;  // the battle's own letters
}

// The action whose key opens and closes the window; empty for every other screen.
std::string_view window_action(std::string_view screen) noexcept {
    if (screen == "message-log") {
        return "messages";
    }
    if (screen == "notes") {
        return "notes";
    }
    if (screen == "replay") {
        return "replay";
    }
    if (screen == "mod-page" || screen == "game-scripts") {
        return "mod_pages";
    }
    return screen == "build-lists" ? "build_lists" : "";
}

// The screens where "<" and ">" lead to the other colonies.
bool knows_signs(std::string_view screen) noexcept {
    return screen == "colony" || screen == "build";
}

// The key event as if the chord had been pressed.
InputEvent with_key(InputEvent event, const KeyChord& chord) noexcept {
    event.shift = chord.shift;
    event.character = 0;
    event.sign = 0;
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

// The space bar chooses or plays there; a sign may need Shift, a letter with it is another key.
bool letter_of_window(std::string_view screen, const KeyChord& key) noexcept {
    if (key.kind == KeyChord::Kind::space) {
        return !key.shift && (screen == "message-log" || screen == "build-lists" || screen == "replay" ||
                              screen == "mod-page" || screen == "game-scripts" || screen == "campaign-goals");
    }
    const std::string_view letters = screen == "message-log"                        ? "a01234567"
                                     : screen == "notes" || screen == "build-lists" ? "en"
                                     : screen == "replay"                           ? "+-"
                                     : screen == "mod-page"                         ? "m"
                                     : screen == "campaign-goals"                   ? "o"
                                     : screen == "game-scripts"                     ? "em123456"
                                                                                    : "";
    const bool sign = key.code == '+' || key.code == '-';
    return key.kind == KeyChord::Kind::character && (sign || !key.shift) &&
           letters.find(key.code) != std::string_view::npos;
}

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
        case KeyScope::music:
            return is_main_screen(screen) || screen == "tactical";
        case KeyScope::panels:
            return mod_panel_screen(screen).has_value();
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
    if (event.type == InputEvent::Type::key_down && (event.ctrl || event.alt) && event.key == Key::character &&
        screen != kKeyPageName && screen != kEditorName) {
        // As in the original (docs/re/input-fields.md): Ctrl + D is not D. The page of the keys refuses it in words.
        InputEvent none = event;
        none.key = Key::other;
        none.character = 0;
        return none;
    }
    if (event.type != InputEvent::Type::key_down || event.ctrl || event.alt || pressed.none()) {
        return event;
    }
    // F1 on a settings page explains the page, whatever the player has put on the key: it must not save over the
    // quick save there.
    if (screen == "settings" && event.key == Key::function && event.number == 1 && !event.shift) {
        return event;
    }
    const bool shifted = pressed.kind == KeyChord::Kind::character && pressed.shift;
    const bool typed = pressed.kind == KeyChord::Kind::character || pressed.kind == KeyChord::Kind::space;
    const std::string_view closes = window_action(screen);
    const bool own_letter = letter_of_window(screen, pressed);
    bool moved_away = false;
    bool letter_moved = false;
    bool standard = false;  // it is the program's own key of an action
    for (std::size_t i = 0; i < kKeyActions.size(); ++i) {
        const KeyAction& action = kKeyActions[i];
        for (std::size_t slot = 0; slot < 2; ++slot) {
            // The player's own key of a window closes it, too; the window knows only the program's key.
            if (!closes.empty() && !own_letter && action.id == closes && !bindings.keys[i][slot].none() &&
                same_key(bindings.keys[i][slot], pressed)) {
                return with_key(event, action.keys[0]);
            }
            if (!(typed ? letter_works(action.scope[slot], screen) : in_key_scope(action.scope[slot], screen))) {
                continue;
            }
            const KeyChord& own = bindings.keys[i][slot];
            if (event.sign != 0 && pressed.shift && !own.shift && knows_signs(screen)) {
                continue;  // the press writes < or >, a key of this screen; the own key is the sign without Shift
            }
            const KeyChord& known = action.keys[slot].none() ? action.keys[0] : action.keys[slot];
            if (!own.none() && same_key(own, pressed)) {
                if (own == action.keys[slot]) {
                    standard = true;  // a key the player has chosen for another action goes before it
                    continue;
                }
                return known.none() ? event : with_key(event, known);
            }
            moved_away = moved_away ||
                         (!action.keys[slot].none() && same_key(action.keys[slot], pressed) && !same_key(own, pressed));
            KeyChord plain = pressed;
            plain.shift = false;
            letter_moved = letter_moved || (shifted && !action.keys[slot].none() &&
                                            same_key(action.keys[slot], plain) && !same_key(own, plain));
        }
    }
    if (standard) {
        return event;
    }
    if (!moved_away && letter_moved) {
        // Many screens take a letter with Shift as the letter: the press counts as the one without Shift.
        InputEvent plain = event;
        plain.shift = false;
        return apply_key_bindings(screen, plain, bindings);
    }
    if (moved_away) {
        return std::nullopt;
    }
    if (pressed.kind == KeyChord::Kind::character && is_map_box(screen)) {  // the box has no use for it: the map's
        auto meant = apply_key_bindings("galaxy-map", event, bindings);
        if (meant) {
            meant->of_map = true;
        }
        return meant;
    }
    return event;
}

InputEvent with_sign(std::string_view screen, InputEvent event, bool original) noexcept {
    if (event.type == InputEvent::Type::key_down && event.sign != 0 && !event.ctrl && !event.alt &&
        (original || knows_signs(screen))) {
        event.key = Key::character;
        event.character = event.sign;
    }
    return event;
}

// Only a key without Shift hides the letter: with it the letter alone still reaches the screen.
std::vector<std::string_view> hidden_letters(const KeyBindings& bindings, std::size_t action, std::size_t slot,
                                             Language language) {
    std::vector<std::string_view> out;
    const KeyChord& chord = bindings.keys[action][slot];
    if (chord.kind != KeyChord::Kind::character || !same_key(chord, key_of(chord.code)) ||
        chord == kKeyActions[action].keys[slot]) {
        return out;
    }
    for (const ScreenLetters& s : kScreenLetters) {
        if (s.letters.find(chord.code) != std::string_view::npos &&
            letter_works(kKeyActions[action].scope[slot], s.screen)) {
            out.push_back(language == Language::german ? s.german : s.english);
        }
    }
    return out;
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
    // N is the next colony on the map and "mark none" in the fleet box: what has a line of its own is meant only there.
    const auto elsewhere = [&](const KeyAction& action) {
        return action_id.empty() && std::ranges::find(key_help(), action.id, &KeyHelp::action) != key_help().end();
    };
    const auto replaced = [&](std::string_view token) -> std::string {
        for (std::size_t i = 0; i < kKeyActions.size(); ++i) {
            const KeyAction& action = kKeyActions[i];
            for (std::size_t slot = 0; slot < 2; ++slot) {
                if (action.keys[slot].none() || (!action_id.empty() && action.id != action_id) || elsewhere(action) ||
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
