// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The player's own keys (#299): names, the settings file, the translation in front of the screens, double use, the list
// of keys and the page. No game data.
#include "openmoo2/ui/key_map.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <string_view>

#include "openmoo2/app/app.hpp"
#include "openmoo2/core/comfort_settings.hpp"
#include "openmoo2/platform/window.hpp"
#include "openmoo2/ui/comfort_keys.hpp"
#include "openmoo2/ui/key_page_screen.hpp"

using namespace openmoo2;

namespace {

// Input events for the screen under test.
ui::InputEvent letter(char c, bool shift = false) {
    ui::InputEvent e;
    e.key = ui::Key::character;
    e.character = c;
    e.shift = shift;
    return e;
}
// A function key press.
ui::InputEvent f(int number) {
    ui::InputEvent e;
    e.key = ui::Key::function;
    e.number = static_cast<std::uint8_t>(number);
    return e;
}
// Input events for the screen under test.
ui::InputEvent press(ui::Key k) {
    ui::InputEvent e;
    e.key = k;
    return e;
}
// Input events for the screen under test.
ui::InputEvent click(render::Point at, ui::MouseButton button = ui::MouseButton::left) {
    ui::InputEvent e;
    e.type = ui::InputEvent::Type::mouse_down;
    e.pos = at;
    e.button = button;
    return e;
}
// Index of the key action with that id.
std::size_t action(std::string_view id) {
    const auto it = std::ranges::find(kKeyActions, id, &KeyAction::id);
    REQUIRE(it != kKeyActions.end());
    return static_cast<std::size_t>(it - kKeyActions.begin());
}

}  // namespace

TEST_CASE("keys: every key has a name that reads back", "[ui][keys]") {
    for (const KeyAction& a : kKeyActions) {
        for (const KeyChord& chord : a.keys) {
            CHECK(parse_key_chord(key_chord_name(chord)) == chord);
        }
    }
    CHECK(parse_key_chord("shift+tab") == kShiftTabKey);
    CHECK(parse_key_chord("F9") == key_f(9));
    CHECK_FALSE(parse_key_chord("F10").has_value());
    CHECK_FALSE(parse_key_chord("Escape").has_value());
    CHECK_FALSE(parse_key_chord("").has_value());
}

TEST_CASE("keys: only changed actions are written, and they read back", "[ui][keys]") {
    ComfortSettings s = default_comfort_settings();
    CHECK(format_key_lines(s.keys).empty());
    s.keys.keys[action("colonies")] = {key_of('k'), key_f(2)};
    s.keys.keys[action("map_closer")] = {key_of(','), KeyChord{}};
    s.keys.keys[action("quick_save")] = {};
    const ComfortParse parsed = parse_comfort_settings(format_comfort_settings(s));
    CHECK(parsed.warnings.empty());
    CHECK(parsed.settings.keys == s.keys);
    CHECK(effective_comfort_settings(s, false).keys == s.keys);
    CHECK(effective_comfort_settings(s, true).keys == KeyBindings{});
    const ComfortParse bad = parse_comfort_settings("key_colonies = Escape\n");
    CHECK(bad.warnings.size() == 1);
    CHECK(bad.settings.keys == KeyBindings{});
}

TEST_CASE("keys: nothing changes with the program's own keys", "[ui][keys]") {
    const KeyBindings keys;
    for (const std::string_view screen : {"galaxy-map", "fleet-panel", "fleets", "colony", "settings", "save-box"}) {
        for (char c = 'a'; c <= 'z'; ++c) {
            const auto out = ui::apply_key_bindings(screen, letter(c), keys);
            REQUIRE(out.has_value());
            CHECK(out->character == c);
        }
        for (int n = 1; n <= 9; ++n) {
            REQUIRE(ui::apply_key_bindings(screen, f(n), keys).has_value());
        }
    }
}

TEST_CASE("keys: a chosen key does the action, the old one does nothing, other screens keep it", "[ui][keys]") {
    KeyBindings keys;
    keys.keys[action("colonies")] = {key_of('k'), key_f(2)};
    const auto moved = ui::apply_key_bindings("galaxy-map", letter('k'), keys);
    REQUIRE(moved.has_value());
    CHECK(ui::comfort_action("galaxy-map", *moved, ComfortFeatures{}) == ui::ComfortAction::colonies);
    CHECK_FALSE(ui::apply_key_bindings("galaxy-map", letter('c'), keys).has_value());
    const auto elsewhere = ui::apply_key_bindings("save-box", letter('c'), keys);  // a name being typed
    REQUIRE(elsewhere.has_value());
    CHECK(elsewhere->character == 'c');
    CHECK(ui::apply_key_bindings("save-box", letter('k'), keys)->character == 'k');
}

TEST_CASE("keys: a letter for the list of keys does not disturb a name being typed", "[ui][keys]") {
    KeyBindings keys;
    keys.keys[action("help")] = {key_of('h'), KeyChord{}};
    const auto on_map = ui::apply_key_bindings("galaxy-map", letter('h'), keys);
    REQUIRE(on_map.has_value());
    CHECK(on_map->key == ui::Key::function);
    for (const char* screen : {"save-box", "find", "note-edit", "build-lists"}) {
        const auto typed = ui::apply_key_bindings(screen, letter('h'), keys);
        REQUIRE(typed.has_value());
        CHECK(typed->key == ui::Key::character);
        CHECK(typed->character == 'h');
    }
}

TEST_CASE("keys: finding and the notes have their own keys (#298, #304)", "[ui][keys]") {
    ComfortFeatures on;
    on.find_by_name = on.map_notes = true;
    KeyBindings keys;
    keys.keys[action("find")] = {key_of('x'), KeyChord{}};
    keys.keys[action("notes")] = {key_of('y'), KeyChord{}};
    const auto act = [&](const char* screen, char c) {
        const auto e = ui::apply_key_bindings(screen, letter(c), keys);
        return e ? ui::comfort_action(screen, *e, on) : std::nullopt;
    };
    CHECK(act("galaxy-map", 'x') == ui::ComfortAction::find);
    CHECK(act("galaxy-map", 'y') == ui::ComfortAction::notes);
    CHECK(act("star-system-popup", 'y') == ui::ComfortAction::star_note);
    CHECK_FALSE(act("galaxy-map", 'j').has_value());
    CHECK_FALSE(act("star-system-popup", 'b').has_value());
    CHECK(ui::apply_key_bindings("find", letter('x'), keys)->character == 'x');  // typed, not an action
}

TEST_CASE("keys: a letter of the player's own lets all ships of a battle wait (#699)", "[ui][keys]") {
    KeyBindings keys;
    keys.keys[action("battle_wait_all")] = {key_of('x'), KeyChord{}};
    const auto moved = ui::apply_key_bindings("tactical", letter('x'), keys);
    REQUIRE(moved.has_value());
    CHECK(ui::comfort_action("tactical", *moved, ComfortFeatures{}) == ui::ComfortAction::battle_wait_all);
    CHECK(ui::apply_key_bindings("tactical", letter('w'), keys)->character == 'w');  // the battle's own letters stay
    CHECK(ui::apply_key_bindings("ground-combat", letter('x'), keys)->character == 'x');
}

TEST_CASE("keys: a second key added by the player, swapped keys", "[ui][keys]") {
    KeyBindings keys;
    keys.keys[action("design")] = {key_of('d'), key_of('x')};
    const auto added = ui::apply_key_bindings("galaxy-map", letter('x'), keys);
    REQUIRE(added.has_value());
    CHECK(added->key == ui::Key::character);
    CHECK(added->character == 'd');
    keys = {};
    keys.keys[action("colonies")] = {key_of('p'), key_f(2)};
    keys.keys[action("planets")] = {key_of('c'), key_f(3)};
    CHECK(ui::apply_key_bindings("galaxy-map", letter('p'), keys)->character == 'c');
    CHECK(ui::apply_key_bindings("galaxy-map", letter('c'), keys)->character == 'p');
}

TEST_CASE("keys: the number pad is the same key as the one above the letters (#810)", "[ui][keys]") {
    namespace k = platform::keys;
    // A press on the pad with Num Lock, as the program hands it to the player's own keys.
    const auto pad = [](std::uint32_t key) { return app::key_event(platform::pad_key(key, true, false).key, 0); };
    // A settings file from before the pad worked: read without a warning, and the same action on both keys.
    const ComfortParse old = parse_comfort_settings("key_colonies = 4, F2\nkey_planets = ., none\n");
    CHECK(old.warnings.empty());
    const KeyBindings keys = old.settings.keys;
    CHECK(ui::apply_key_bindings("galaxy-map", pad(k::keypad_1 + 3), keys)->character == 'c');
    CHECK(ui::apply_key_bindings("galaxy-map", pad(k::keypad_point), keys)->character == 'p');
    CHECK(ui::apply_key_bindings("galaxy-map", pad(k::keypad_plus), keys)->character == '+');
    // The page takes a key of the pad and writes it as the digit.
    KeyBindings last;
    ui::KeyPageScreen page(nullptr, KeyBindings{}, Language::english, [&](const KeyBindings& b) { last = b; });
    const std::size_t row = action("colonies");
    const render::Rect cell = ui::key_page_cell_rect(row, 0);
    (void)page.handle(click({cell.x + 2, cell.y + 2}));
    (void)page.handle(pad(k::keypad_1 + 6));
    CHECK(last.keys[row][0] == key_of('7'));
    // The pad's * has no name in the settings file: the page goes on waiting.
    (void)page.handle(click({cell.x + 2, cell.y + 2}));
    (void)page.handle(pad(k::keypad_multiply));
    CHECK(page.waiting().has_value());
    CHECK(last.keys[row][0] == key_of('7'));
}

TEST_CASE("keys: a key used twice names both actions", "[ui][keys]") {
    KeyBindings keys;
    for (std::size_t i = 0; i < kKeyActions.size(); ++i) {
        for (std::size_t slot = 0; slot < 2; ++slot) {
            INFO(kKeyActions[i].id << " slot " << slot);
            CHECK(ui::key_conflicts(keys, i, slot).empty());
        }
    }
    keys.keys[action("planets")][0] = key_of('c');
    CHECK(ui::key_conflicts(keys, action("planets"), 0) == std::vector<std::size_t>{action("colonies")});
    CHECK(ui::key_conflicts(keys, action("colonies"), 0) == std::vector<std::size_t>{action("planets")});
    // The same letter on screens that never meet is no double use.
    keys = {};
    keys.keys[action("build_lists")][0] = key_of('c');
    CHECK(ui::key_conflicts(keys, action("build_lists"), 0).empty());
}

TEST_CASE("keys: the list of keys shows the player's own", "[ui][keys]") {
    KeyBindings keys;
    CHECK(ui::bound_help_keys("C  or  F2", keys, Language::english) == "C  or  F2");
    CHECK(ui::bound_help_keys("Umschalt + T", keys, Language::german) == "Umschalt + T");
    keys.keys[action("colonies")] = {key_of('k'), KeyChord{}};
    keys.keys[action("quick_save")] = {key_of('v', true), KeyChord{}};
    CHECK(ui::bound_help_keys("C  or  F2", keys, Language::english) == "K");
    CHECK(ui::bound_help_keys("F5 / F9", keys, Language::german) == "Umschalt + V / F9");
    CHECK(ui::bound_help_keys("Esc", keys, Language::english) == "Esc");
    keys.keys[action("quick_save")] = {};
    keys.keys[action("quick_load")] = {};
    CHECK(ui::bound_help_keys("F5 / F9", keys, Language::english) == "-");
    // F is the fleets on the map and the free designs on the ship design screen: each line shows its own.
    keys.keys[action("fleets")] = {key_of('x'), KeyChord{}};
    keys.keys[action("design_fill")] = {key_of('z'), KeyChord{}};
    CHECK(ui::bound_help_keys("F", keys, Language::english, "design_fill") == "Z");
    CHECK(ui::bound_help_keys("F  or  F4", keys, Language::english) == "X");
    CHECK(ui::key_conflicts(KeyBindings{}, action("design_fill"), 0).empty());
}

TEST_CASE("keys: the leaders screen's own letters stay in the list of keys (#883)", "[ui][keys]") {
    KeyBindings keys;
    keys.keys[action("fleet_none")] = {key_f(5), KeyChord{}};
    keys.keys[action("fleet_class")] = {key_f(7), KeyChord{}};
    // The key column of the line that begins with these words.
    const auto column = [&](std::string_view meaning) {
        const auto lines = ui::key_help();
        const auto line = std::ranges::find_if(lines, [&](const auto& l) { return l.english.starts_with(meaning); });
        REQUIRE(line != lines.end());
        return ui::bound_help_keys(line->keys_english, keys, Language::english, line->action);
    };
    CHECK(column("Leaders, wide") == "N / K");
    CHECK(column("Fleet: mark all") == "A / F5");
    CHECK(column("Fleet: armed") == "W / F7");
}

TEST_CASE("keys: an action without a key has a dash in the list of keys (#884)", "[ui][keys]") {
    KeyBindings keys;
    keys.keys[action("fleet_all")] = {};
    CHECK(ui::bound_help_keys("A / N", keys, Language::english) == "- / N");
    CHECK(ui::bound_help_keys("Esc, F5, F9", keys, Language::german) == "Esc, F5, F9");
    keys.keys[action("quick_save")] = {};
    CHECK(ui::bound_help_keys("Esc, F5, F9", keys, Language::german) == "Esc, -, F9");
    keys.keys[action("fleet_none")] = {};
    CHECK(ui::bound_help_keys("A / N", keys, Language::english) == "-");
    // Two keys of one action: the other one is enough. Beside the minus key a dash would be a key.
    keys.keys[action("colonies")] = {KeyChord{}, key_f(2)};
    CHECK(ui::bound_help_keys("C  or  F2", keys, Language::english) == "F2");
    CHECK(ui::bound_help_keys("C  oder  F2", keys, Language::german) == "F2");
    keys.keys[action("map_farther")] = {};
    CHECK(ui::bound_help_keys("Wheel, + and -", keys, Language::english) == "Wheel, +");
    CHECK(ui::bound_help_keys("Mausrad, + und -", keys, Language::german) == "Mausrad, +");
}

TEST_CASE("keys: the page takes a new key, refuses the fixed ones and resets", "[ui][keys]") {
    KeyBindings last;
    int changes = 0;
    ui::KeyPageScreen page(nullptr, KeyBindings{}, Language::english, [&](const KeyBindings& k) {
        last = k;
        ++changes;
    });
    const std::size_t row = action("colonies");
    const render::Rect cell = ui::key_page_cell_rect(row, 0);
    (void)page.handle(click({cell.x + 2, cell.y + 2}));
    REQUIRE(page.waiting().has_value());
    (void)page.handle(press(ui::Key::enter));  // refused
    CHECK(page.waiting().has_value());
    CHECK(changes == 0);
    (void)page.handle(letter('p'));
    CHECK_FALSE(page.waiting().has_value());
    CHECK(last.keys[row][0] == key_of('p'));
    CHECK(page.note().find("Planets") != std::string::npos);
    (void)page.handle(click({cell.x + 2, cell.y + 2}, ui::MouseButton::right));
    CHECK(last == KeyBindings{});
    CHECK(changes == 2);
    CHECK(page.handle(press(ui::Key::escape)).kind == ui::Transition::Kind::pop);
}
