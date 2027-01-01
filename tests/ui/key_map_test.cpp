// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The player's own keys (#299): names, the settings file, the translation in front of the screens, double use, the list
// of keys and the page. No game data.
#include "openmoo2/ui/key_map.hpp"

#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "lost_press.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/core/comfort_settings.hpp"
#include "openmoo2/core/key_texts.hpp"
#include "openmoo2/platform/window.hpp"
#include "openmoo2/ui/comfort_keys.hpp"
#include "openmoo2/ui/editor_keys.hpp"
#include "openmoo2/ui/key_page_screen.hpp"
#include "openmoo2/ui/note_screens.hpp"
#include "openmoo2/ui/settings_rows.hpp"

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

// #892: a text of the program names the player's key, never a letter that may have moved.
TEST_CASE("keys: a text names the player's key", "[ui][keys]") {
    KeyBindings keys;
    CHECK(with_keys("{quick_save} saves, {next_fleet} jumps", keys, Language::english) == "F5 saves, Shift + N jumps");
    CHECK(with_keys("{next_fleet}", keys, Language::german) == "Umschalt + N");
    CHECK(with_keys("{next_fleet}", keys, Language::german, KeyForm::brief) == "Umsch.+N");
    CHECK(with_keys("no {such} action, {", keys, Language::english) == "no {such} action, {");
    keys.keys[action("notes")] = {key_of('x'), KeyChord{}};
    keys.keys[action("quick_save")] = {KeyChord{}, key_f(4)};  // only the second one
    keys.keys[action("quick_load")] = {};
    CHECK(with_keys("{notes} {quick_save} {quick_load}", keys, Language::english) == "X F4 (no key)");
    CHECK(with_keys("{quick_load}", keys, Language::german) == "(keine Taste)");
    CHECK(actions_in("{notes}, {find} or {notes}") == std::vector<std::string_view>{"notes", "find"});
    // The line below a star's box.
    CHECK(ui::note_strip_words(Language::english, KeyBindings{}).starts_with("B or a click"));
    CHECK(ui::note_strip_words(Language::german, keys).starts_with("X oder Klick"));
    keys.keys[action("notes")] = {};
    CHECK(ui::note_strip_words(Language::english, keys).starts_with("A click"));
}

namespace {

// The keys of the program's own actions that stand in a text as fixed words. A word is what stands between blanks and
// punctuation; "A" at the beginning of a sentence is English, not a key.
std::vector<std::string> fixed_keys(std::string_view text) {
    std::vector<std::string> out;
    std::string word;
    bool begins = true;  // of a sentence
    const auto end_word = [&](char next) {
        const bool article = begins && word == "A" && next == ' ';
        for (const KeyAction& a : kKeyActions) {
            for (const KeyChord& chord : a.keys) {
                KeyChord plain = chord;
                plain.shift = false;
                if (!chord.none() && key_chord_name(plain) == word && !article &&
                    std::ranges::find(out, word) == out.end()) {
                    out.push_back(word);
                }
            }
        }
        begins = begins && word.empty();
        word.clear();
    };
    bool action_name = false;  // inside of braces
    char before = 0;
    for (const char c : text) {
        action_name = c == '{' || (action_name && c != '}');
        if (action_name || c == '}') {
            // Empty braces stand for a word or for a whole sentence: what follows begins as if they were not there.
            begins = begins && (c == '{' || before == '{');
            before = c;
            word.clear();
            continue;
        }
        before = c;
        if (std::isalnum(static_cast<unsigned char>(c)) != 0 || (static_cast<unsigned char>(c) & 0x80U) != 0) {
            word += c;
            continue;
        }
        end_word(c);
        begins = begins || c == '.' || c == ';';
    }
    end_word(0);
    return out;
}

}  // namespace

TEST_CASE("keys: no text of the program holds the letter of an action", "[ui][keys]") {
    CHECK(fixed_keys("Press F5 or V.") == std::vector<std::string>{"F5", "V"});
    CHECK(fixed_keys("A click. A key; so A all, {quick_save}, F10") == std::vector<std::string>{"A"});
    CHECK(fixed_keys("The first. {} A second.").empty());
    CHECK(fixed_keys("Press {} A now, {quick_save} V.") == std::vector<std::string>{"A", "V"});
    // The explanations of all settings. The leaders screen has two keys of its own, which nobody can change.
    for (const ui::SettingRow& row : ui::settings_rows()) {
        const std::string own = row.key == "leaders_map_names" ? "N" : row.key == "leaders_card" ? "K" : "";
        for (const std::string_view text : {row.label.en, row.label.de, row.help.en, row.help.de}) {
            INFO(row.key << ": " << text);
            for (const std::string& key : fixed_keys(text)) {
                CHECK(key == own);
            }
            // Every name in braces is an action, else the player would read the braces.
            CHECK(with_keys(text, KeyBindings{}, Language::english).find('{') == std::string::npos);
        }
    }
    // Every other text in the source of the screens and the program: words in quotation marks with a blank in them.
    // Left out: the list of keys itself, which bound_help_keys() translates, that of the campaign editor, whose letters
    // nobody can change, what stands in the settings file or on
    // the command line, and the goals of a campaign, whose key is asked for (goals_key_free).
    constexpr std::array<std::string_view, 7> kOther{"editor_keys.cpp",  "comfort_keys.cpp",   "options.cpp",
                                                     "input_script.cpp", "campaign_boxes.cpp", "score_screen.cpp",
                                                     "crash.cpp"};
    // Keys that belong to one screen alone and cannot be changed: the whole words, so no other letter slips through.
    constexpr std::array<std::string_view, 33> kOfOneScreen{
        "Texts of the game (T)",  // on the button of the import page
        "Texte des Spiels (T)",
        "Click here or press R to read all of it.",  // the own key of the lists of campaigns and mods (#1866, #2001)
        "Ein Klick hier oder die Taste R zeigt alles.",
        "With keys: Tab, arrows, Space.",
        "Mit Tasten: Tab, Pfeile, Leertaste.",
        "Del: remove the note. N: new note.",
        "Entf: Notiz löschen. N: neue Notiz.",
        "Tab: sign. Shift + Enter: new line. Enter: keep.",
        "Tab: Zeichen. Umschalt + Enter: neue Zeile. Enter: speichern.",
        "Right click or E: change",
        "Rechtsklick oder E: ändern",
        "A right click or E explains all of it.",
        "Rechtsklick oder E erklärt alles.",
        "Also its key N.",
        "Also its key K.",
        "Auch Taste N.",
        "Auch Taste K.",
        "Enter or A keeps the changes, Esc, F10 or C takes them all back, D sets",
        "Enter oder U übernimmt die Änderungen, Esc, F10 oder A",
        "macht alle rückgängig, S setzt diese Seite",
        "F8 goes to the next one.",
        "F8 geht zur nächsten.",
        "F7 does the same.",  // the list of mistakes of the campaign editor (#2491)
        "F7 tut dasselbe.",
        "F6 does the same.",  // the table of its texts (#2515)
        "F6 tut dasselbe.",
        "F8 goes to the next one without a version.",
        "F8 geht zum nächsten ohne Fassung.",
        "arrows, Enter, M for a map, S for a scene, C for a choice, E for",
        "Pfeile, Enter, M für eine",
        "Karte, S für eine Szene, C für eine Entscheidung, E für ein Ende, Entf.",
        "May give orders when I press its button"};  // no key: a button of a mod (#2847)
    std::size_t texts = 0;
    for (const std::string_view part : {"ui/src", "app/src", "core/src", "core/include"}) {
        const auto folder = std::filesystem::path(OPENMOO2_SOURCE_DIR) / "src" / part;
        for (const auto& entry : std::filesystem::recursive_directory_iterator(folder)) {
            const std::string name = entry.path().filename().string();
            if (!entry.is_regular_file() || std::ranges::find(kOther, name) != kOther.end() ||
                name.starts_with("config_")) {
                continue;
            }
            std::ifstream in(entry.path(), std::ios::binary);
            std::string line;
            while (std::getline(in, line)) {
                const bool other =
                    line.find("LOG_") != std::string::npos || line.find("#include") != std::string::npos ||
                    line.substr(0, line.find('"')).find("//") != std::string::npos ||
                    std::ranges::any_of(kOfOneScreen,
                                        [&](std::string_view s) { return line.find(s) != std::string::npos; });
                for (std::size_t at = other ? std::string::npos : line.find('"'); at != std::string::npos;) {
                    std::size_t end = at + 1;
                    while (end < line.size() && line[end] != '"') {
                        end += line[end] == '\\' ? 2U : 1U;
                    }
                    end = std::min(end, line.size());
                    const std::string text = line.substr(at + 1, end - at - 1);
                    if (text.find(' ') != std::string::npos && text.find("{:") == std::string::npos) {
                        ++texts;
                        INFO(name << ": " << text);
                        CHECK(fixed_keys(text).empty());
                    }
                    at = end < line.size() ? line.find('"', end + 1) : std::string::npos;
                }
            }
        }
    }
    CHECK(texts > 500);
}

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

// The place of Shift + T with keys of the player's own, while "run turns" is off as at first (S132) and with it.
TEST_CASE("keys: own keys around Shift + T end one turn only where the player put that (#1053)", "[ui][keys]") {
    ComfortFeatures off;
    ComfortFeatures on;
    on.run_turns = true;
    const auto act = [](const KeyBindings& keys, char c, bool shift, const ComfortFeatures& f) {
        ui::InputEvent e = letter(c);
        e.shift = shift;
        const auto moved = ui::apply_key_bindings("galaxy-map", e, keys);
        return moved ? ui::comfort_action("galaxy-map", *moved, f) : std::nullopt;
    };
    KeyBindings run_on_x;  // the run of turns on another key
    run_on_x.keys[action("run_turns")] = {key_of('x'), KeyChord{}};
    CHECK_FALSE(act(run_on_x, 'x', false, off).has_value());
    CHECK(act(run_on_x, 'x', false, on) == ui::ComfortAction::run_turns);
    for (const ComfortFeatures* f : {&off, &on}) {
        CHECK_FALSE(act(run_on_x, 't', true, *f).has_value());
        CHECK(act(run_on_x, 't', false, *f) == ui::ComfortAction::end_turn);
    }
    KeyBindings end_on_shift;  // one turn on Shift + T, chosen by the player: his choice counts
    end_on_shift.keys[action("end_turn")] = {key_of('t', true), KeyChord{}};
    end_on_shift.keys[action("run_turns")] = {key_of('x'), KeyChord{}};
    for (const ComfortFeatures* f : {&off, &on}) {
        CHECK(act(end_on_shift, 't', true, *f) == ui::ComfortAction::end_turn);
        CHECK_FALSE(act(end_on_shift, 't', false, *f).has_value());
    }
}

TEST_CASE("keys: a letter of the player's own lets all ships of a battle wait (#699)", "[ui][keys]") {
    KeyBindings keys;
    keys.keys[action("battle_wait_all")] = {key_of('x'), KeyChord{}};
    const auto moved = ui::apply_key_bindings("tactical", letter('x'), keys);
    REQUIRE(moved.has_value());
    ComfortFeatures on;
    on.battle_wait_all = true;
    CHECK(ui::comfort_action("tactical", *moved, on) == ui::ComfortAction::battle_wait_all);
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

TEST_CASE("keys: < and > are keys of the colony screens, in Classic everywhere (#1387)", "[ui][keys]") {
    ui::InputEvent comma = letter(',', true);  // the American comma with Shift
    comma.sign = '<';
    CHECK(ui::with_sign("colony", comma, false).character == '<');
    CHECK(ui::with_sign("build", comma, false).character == '<');
    CHECK(ui::with_sign("fleets", comma, false).character == ',');  // the Remake: still the key of the next fleet
    CHECK(ui::with_sign("fleets", comma, true).character == '<');
    comma.ctrl = true;
    CHECK(ui::with_sign("colony", comma, true).character == ',');
    // The player's own key goes first.
    comma.ctrl = false;
    KeyBindings keys;
    keys.keys[action("build_lists")][0] = key_of(',', true);
    const auto bound = ui::apply_key_bindings("colony", comma, keys);
    REQUIRE(bound.has_value());
    CHECK(ui::with_sign("colony", *bound, false).character == 'q');
    // Chosen without Shift it is the comma alone: "<" still leads to the next colony.
    keys.keys[action("build_lists")][0] = key_of(',');
    const auto sign = ui::apply_key_bindings("colony", comma, keys);
    REQUIRE(sign.has_value());
    CHECK(ui::with_sign("colony", *sign, false).character == '<');
    const auto plain = ui::apply_key_bindings("colony", letter(','), keys);
    REQUIRE(plain.has_value());
    CHECK(plain->character == 'q');
}

TEST_CASE("keys: Ctrl + Z and the zoom keys reach the campaign editor, also outside of its texts (#1726)",
          "[ui][keys]") {
    for (const char letter : {'z', 'y', '+', '-'}) {
        ui::InputEvent e;
        e.key = ui::Key::character;
        e.character = letter;
        e.ctrl = true;
        const auto there = ui::apply_key_bindings("campaign-editor", e, KeyBindings{});
        INFO("Ctrl + " << letter);
        REQUIRE(there.has_value());
        CHECK(there->key == ui::Key::character);
        CHECK(there->character == letter);
        CHECK(there->ctrl);
        CHECK(ui::apply_key_bindings("galaxy-map", e, KeyBindings{})->key == ui::Key::other);
    }
}

TEST_CASE("keys: a letter with Ctrl or Alt held is no key of a screen (#1387)", "[ui][keys]") {
    for (const std::string_view screen : {"galaxy-map", "colony", "ship-design", "main-menu"}) {
        for (const bool alt : {false, true}) {
            ui::InputEvent e = letter('d');
            (alt ? e.alt : e.ctrl) = true;
            const auto seen = ui::apply_key_bindings(screen, e, KeyBindings{});
            REQUIRE(seen.has_value());
            CHECK(seen->key == ui::Key::other);
            CHECK(seen->character == 0);
        }
    }
    // The page of the keys still sees it, to say that it cannot be chosen; Alt with a function key is a key of Classic.
    ui::InputEvent e = letter('d');
    e.ctrl = true;
    CHECK(ui::apply_key_bindings(ui::kKeyPageName, e, KeyBindings{})->character == 'd');
    ui::InputEvent alt_f5 = f(5);
    alt_f5.alt = true;
    CHECK(ui::apply_key_bindings("galaxy-map", alt_f5, KeyBindings{})->key == ui::Key::function);
}

TEST_CASE("keys: a letter moved away is dead with Shift, too (#1387)", "[ui][keys]") {
    KeyBindings keys;
    keys.keys[action("colonies")] = {key_of('k'), key_f(2)};
    CHECK_FALSE(ui::apply_key_bindings("galaxy-map", letter('c', true), keys));
    // Another action has the letter now: with Shift it is the same one.
    keys.keys[action("planets")] = {key_of('c'), key_f(3)};
    REQUIRE(ui::apply_key_bindings("galaxy-map", letter('c', true), keys));
    CHECK(ui::apply_key_bindings("galaxy-map", letter('c', true), keys)->character == 'p');
    // Shift + T has an action of its own: it stays when T is moved, and moved itself it never ends the turn.
    keys = {};
    keys.keys[action("end_turn")][0] = key_of('x');
    REQUIRE(ui::apply_key_bindings("galaxy-map", letter('t', true), keys));
    CHECK(ui::apply_key_bindings("galaxy-map", letter('t', true), keys)->shift);
    keys = {};
    keys.keys[action("run_turns")][0] = key_of('x', true);
    CHECK_FALSE(ui::apply_key_bindings("galaxy-map", letter('t', true), keys));
    // Without own keys nothing changes.
    CHECK(ui::apply_key_bindings("galaxy-map", letter('c', true), KeyBindings{})->shift);
}

TEST_CASE("keys: the page warns of a key that hides a letter of a screen (#1298)", "[ui][keys]") {
    using Names = std::vector<std::string_view>;
    const auto hidden = [](std::string_view id, std::size_t slot, KeyChord chord) {
        KeyBindings keys;
        keys.keys[action(id)][slot] = chord;
        return ui::hidden_letters(keys, action(id), slot, Language::english);
    };
    CHECK(hidden("fleet_armed", 0, key_of('s')) == Names{"fleets screen"});
    CHECK(hidden("colonies", 1, key_of('o')) == Names{"goals of a campaign", "planets list"});
    CHECK(hidden("undo", 0, key_of('d')) == Names{"colonies list", "leaders screen", "races screen"});
    CHECK(hidden("quick_load", 0, key_of('n')) == Names{"main menu", "colonies list", "leaders screen"});
    // The screen still gets the letter alone, or never sees this key.
    CHECK(hidden("fleet_armed", 0, key_of('s', true)).empty());
    CHECK(hidden("colonies", 0, key_of('s')).empty());  // on the map only
    CHECK(hidden("build_lists", 0, key_of('c')).empty());
    CHECK(hidden("undo", 0, key_f(7)).empty());
    for (std::size_t i = 0; i < kKeyActions.size(); ++i) {
        for (std::size_t slot = 0; slot < 2; ++slot) {
            INFO(kKeyActions[i].id << " slot " << slot);
            CHECK(ui::hidden_letters(KeyBindings{}, i, slot, Language::german).empty());
        }
    }
    // The text below the list says it.
    KeyBindings keys;
    const std::size_t row = action("colonies");
    keys.keys[row][1] = key_of('1');
    ui::KeyPageScreen page(nullptr, keys, Language::english, {});
    const render::Rect cell = ui::key_page_cell_rect(row, 1);
    ui::InputEvent move = click({cell.x + 2, cell.y + 2});
    move.type = ui::InputEvent::Type::mouse_move;
    (void)page.handle(move);
    CHECK(page.note() == "Used twice, also by: planets list");
}

TEST_CASE("keys: the mark of the page is always in sight (#1387)", "[ui][keys]") {
    KeyBindings last;
    ui::KeyPageScreen page(nullptr, KeyBindings{}, Language::english, [&](const KeyBindings& k) { last = k; });
    // Nothing is marked at first: Enter marks the first line, then it asks for the key.
    (void)page.handle(press(ui::Key::enter));
    REQUIRE(page.focus());
    CHECK(page.focus()->first == 0);
    CHECK_FALSE(page.waiting());
    (void)page.handle(press(ui::Key::page_down));
    REQUIRE(page.scroller().first() > 0);
    CHECK(page.focus()->first == page.scroller().first());
    (void)page.handle(press(ui::Key::enter));
    CHECK(page.waiting() == page.focus());
    (void)page.handle(f(5));
    CHECK(last.keys[0] == KeyBindings{}.keys[0]);
    CHECK(last.keys[page.focus()->first][0] == key_f(5));
    // Back up with the mark at the bottom.
    (void)page.handle(press(ui::Key::page_down));
    for (int n = 0; n < 40; ++n) {
        (void)page.handle(press(ui::Key::down));
    }
    CHECK(page.focus()->first == kKeyActions.size() - 1);
    (void)page.handle(press(ui::Key::page_up));
    CHECK(page.focus()->first == page.scroller().first() + ui::kKeyPageLines - 1);
    // The wheel marks the cell that comes under the pointer.
    const render::Rect cell = ui::key_page_cell_rect(2, 1);
    ui::InputEvent wheel = click({cell.x + 2, cell.y + 2}, ui::MouseButton::middle);
    wheel.type = ui::InputEvent::Type::mouse_wheel;
    wheel.wheel = 1;
    (void)page.handle(wheel);
    CHECK(page.focus() == std::pair{page.scroller().first() + 2, std::size_t{1}});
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

// The key that opens the list works in the campaign editor, too, wherever the player has put it; F5 is the editor's
// own.
TEST_CASE("keys: the campaign editor's lists show the player's own key for the list (#2446)", "[ui][keys][editor]") {
    KeyBindings keys;
    keys.keys[action("help")] = {key_f(7), KeyChord{}};
    keys.keys[action("quick_save")] = {key_f(6), KeyChord{}};
    for (std::size_t page = 0; page < ui::kEditorKeyLists; ++page) {
        CAPTURE(page);
        const auto lines = ui::editor_key_help(static_cast<ui::EditorKeys>(page));
        REQUIRE_FALSE(lines.empty());
        const auto shown = [&](const ui::KeyHelp& line, const KeyBindings& own) {
            return ui::bound_help_keys(line.keys_english, own, Language::english, line.action);
        };
        CHECK(shown(lines.front(), KeyBindings{}) == "F1");
        CHECK(shown(lines.front(), keys) == "F7");
        for (const ui::KeyHelp& line : lines.subspan(1)) {
            CHECK(shown(line, keys) == line.keys_english);
        }
    }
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
    CHECK(changes == 2);  // nothing left to take back
}

TEST_CASE("keys: Accept keeps the new keys, Cancel brings the old ones back (#902)", "[ui][keys]") {
    KeyBindings opened;
    opened.keys[action("planets")][0] = key_of('x');
    KeyBindings last;
    const std::size_t row = action("colonies");
    const render::Rect cell = ui::key_page_cell_rect(row, 0);
    const auto changed_page = [&] {
        auto page = std::make_unique<ui::KeyPageScreen>(nullptr, opened, Language::english,
                                                        [&](const KeyBindings& k) { last = k; });
        (void)page->handle(click({cell.x + 2, cell.y + 2}));
        (void)page->handle(letter('a'));  // while a cell waits, a letter is the new key and no button
        CHECK(last.keys[row][0] == key_of('a'));
        return page;
    };
    using Kind = ui::Transition::Kind;
    CHECK(changed_page()->handle(letter('a')).kind == Kind::pop);
    CHECK(last.keys[row][0] == key_of('a'));
    CHECK(changed_page()->handle(letter('c')).kind == Kind::pop);
    CHECK(last == opened);
    CHECK(changed_page()->handle(press(ui::Key::escape)).kind == Kind::pop);
    CHECK(last == opened);
    CHECK(changed_page()->handle(click({5, 5}, ui::MouseButton::right)).kind == Kind::pop);
    CHECK(last == opened);
    CHECK(changed_page()->handle(click({5, 5})).kind == Kind::stay);  // beside the page: a button has to decide
    // Default sets the program's own keys, and can be cancelled as well.
    const auto page = changed_page();
    CHECK(page->handle(letter('d')).kind == Kind::stay);
    CHECK(last == KeyBindings{});
    CHECK(page->handle(letter('c')).kind == Kind::pop);
    CHECK(last == opened);
}

TEST_CASE("keys: the player's own key closes the window it opened (#1353, #2428)", "[ui][keys]") {
    KeyBindings keys;
    keys.keys[action("messages")] = {key_of('x'), KeyChord{}};
    keys.keys[action("notes")] = {key_f(7), KeyChord{}};
    keys.keys[action("build_lists")] = {key_of('q'), key_of('z')};
    const auto seen = [&keys](const char* screen, char c) {
        const auto e = ui::apply_key_bindings(screen, letter(c), keys);
        return e ? e->character : char{0};
    };
    CHECK(seen("message-log", 'x') == 'm');
    CHECK(seen("build-lists", 'z') == 'q');
    CHECK(seen("build-lists", 'q') == 'q');
    const auto own = ui::apply_key_bindings("notes", f(7), keys);
    REQUIRE(own.has_value());
    CHECK(own->character == 'b');
    keys.keys[action("replay")] = {key_of('y'), key_f(8)};  // the replay, too (#2428)
    CHECK(seen("replay", 'y') == 'v');
    const auto second = ui::apply_key_bindings("replay", f(8), keys);
    REQUIRE(second.has_value());
    CHECK(second->character == 'v');
    CHECK(seen("replay", '+') == '+');
    CHECK(seen("message-log", '3') == '3');  // the window's own keys stay
    for (const char* screen : {"notes", "build-lists", "build-list-edit", "note-edit", "find"}) {
        CHECK(seen(screen, 'x') == 'x');  // another window, or a name being typed
    }
}

TEST_CASE("keys: a window's own letters go before the player's key that closes it (#2560)", "[ui][keys]") {
    KeyBindings keys;
    const auto seen = [&keys](const char* screen, char c) {
        const auto e = ui::apply_key_bindings(screen, letter(c), keys);
        return e ? e->character : char{0};
    };
    keys.keys[action("notes")] = {key_of('e'), key_of('x')};
    CHECK(seen("notes", 'e') == 'e');
    CHECK(seen("notes", 'x') == 'b');  // every other key still closes it
    keys.keys[action("messages")] = {key_of('a'), key_of('3')};
    CHECK(seen("message-log", 'a') == 'a');
    CHECK(seen("message-log", '3') == '3');
    keys.keys[action("build_lists")] = {key_of('n'), key_of('z')};
    CHECK(seen("build-lists", 'n') == 'n');
    CHECK(seen("build-lists", 'z') == 'q');
    keys.keys[action("replay")] = {key_of('+'), key_of('y')};
    CHECK(seen("replay", '+') == '+');
    CHECK(seen("replay", 'y') == 'v');
    // On an American keyboard + needs Shift; a letter with Shift is another key and still closes.
    const auto shifted = ui::apply_key_bindings("replay", letter('+', true), keys);
    REQUIRE(shifted);
    CHECK(shifted->character == '+');
    keys.keys[action("notes")] = {key_of('e', true), KeyChord{}};
    const auto capital = ui::apply_key_bindings("notes", letter('e', true), keys);
    REQUIRE(capital);
    CHECK(capital->character == 'b');
    // The space bar plays, chooses and goes to a message there; in the notes it has no use and closes them.
    for (const char* id : {"replay", "build_lists", "messages", "notes"}) {
        keys.keys[action(id)] = {KeyChord{.kind = KeyChord::Kind::space}, KeyChord{}};
    }
    for (const char* screen : {"replay", "build-lists", "message-log"}) {
        INFO(screen);
        const auto space = ui::apply_key_bindings(screen, press(ui::Key::space), keys);
        REQUIRE(space);
        CHECK(space->key == ui::Key::space);
    }
    const auto closed = ui::apply_key_bindings("notes", press(ui::Key::space), keys);
    REQUIRE(closed);
    CHECK(closed->character == 'b');
}

TEST_CASE("lost press: page of the keys (#1507)", "[ui][lost-press]") {
    int acts = 0;
    lost_press::check<ui::KeyPageScreen>(
        [&] {
            return std::make_unique<ui::KeyPageScreen>(nullptr, KeyBindings{}, Language::english,
                                                       [&acts](const KeyBindings&) { ++acts; });
        },
        {.acts = [&acts] { return acts; }});
}

TEST_CASE("keys: a letter the open box of the map does not use is the map's, also an own one (#1804)", "[ui][keys]") {
    const ComfortFeatures on;
    const auto over = [&on](std::string_view box, const ui::InputEvent& e, const KeyBindings& keys) {
        const auto meant = ui::apply_key_bindings(box, e, keys);
        REQUIRE(meant.has_value());
        return meant->of_map ? ui::comfort_action("galaxy-map", *meant, on) : ui::comfort_action(box, *meant, on);
    };
    for (const std::string_view box : {"star-system-popup", "fleet-panel"}) {
        INFO(box);
        for (const char c : {'t', 'c', 'p', 'j', 'm'}) {
            INFO(c);
            CHECK(over(box, letter(c), {}).has_value());
            CHECK(over(box, letter(c), {}) == ui::comfort_action("galaxy-map", letter(c), on));
        }
    }
    CHECK(over("star-system-popup", letter('l'), {}) == ui::ComfortAction::leaders);
    CHECK(over("star-system-popup", letter('b'), {}) == ui::ComfortAction::star_note);  // the box's own
    CHECK(over("fleet-panel", letter('l'), {}) == ui::ComfortAction::leaders);
    CHECK(over("fleet-panel", letter('a'), {}) == ui::ComfortAction::mark_all);
    CHECK(over("fleet-panel", letter('e'), {}) == ui::ComfortAction::explore);
    KeyBindings keys;
    keys.keys[action("colonies")] = {key_of('k'), key_f(2)};
    CHECK(over("star-system-popup", letter('k'), keys) == ui::ComfortAction::colonies);
    CHECK_FALSE(ui::apply_key_bindings("star-system-popup", letter('c'), keys).has_value());
    // Not elsewhere, and Space stays the key that presses the mark.
    CHECK_FALSE(ui::apply_key_bindings("colony", letter('t'), {})->of_map);
    ui::InputEvent space;
    space.key = ui::Key::space;
    CHECK_FALSE(ui::apply_key_bindings("star-system-popup", space, {})->of_map);
}

TEST_CASE("keys: a key the player has chosen goes before the program's own on the same key (#1801)", "[ui][keys]") {
    // N and Shift + N were free before: who had them for something else keeps them.
    for (const bool shift : {false, true}) {
        for (const char* id :
             {"encyclopedia", "undo", "replay", "map_closer", "quick_save", "messages", "next_fleet"}) {
            CAPTURE(id, shift);
            KeyBindings keys;
            if (keys.keys[action(id)][0] == key_of('n', shift)) {
                continue;  // it has this key anyway
            }
            const auto wanted = keys.keys[action(id)][0];
            keys.keys[action(id)] = {key_of('n', shift), KeyChord{}};
            const auto out = ui::apply_key_bindings("galaxy-map", letter('n', shift), keys);
            REQUIRE(out.has_value());
            CHECK(ui::chord_of(*out) == wanted);
        }
    }
    // The other one of the two stays what it was.
    KeyBindings keys;
    keys.keys[action("undo")] = {key_of('n'), KeyChord{}};
    const auto fleet = ui::apply_key_bindings("galaxy-map", letter('n', true), keys);
    REQUIRE(fleet.has_value());
    CHECK(ui::comfort_action("galaxy-map", *fleet, ComfortFeatures{}) == ui::ComfortAction::next_fleet);
}

// #2223: F1 explains a settings page; a quick save put on it must not take it there.
TEST_CASE("keys: F1 stays the help of a settings page when another action has the key (#2223)", "[ui][keys]") {
    KeyBindings keys;
    keys.keys[action("help")] = {KeyChord{}, KeyChord{}};
    keys.keys[action("quick_save")] = {key_f(1), KeyChord{}};
    const auto meant = [&keys](std::string_view screen, const ui::InputEvent& pressed) {
        const auto bound = ui::apply_key_bindings(screen, pressed, keys);
        REQUIRE(bound);
        return ui::comfort_action(screen, *bound, ComfortFeatures{});
    };
    const auto on_page = ui::apply_key_bindings("settings", f(1), keys);
    REQUIRE(on_page);
    CHECK(on_page->number == 1);
    CHECK_FALSE(meant("settings", f(1)));
    CHECK(meant("galaxy-map", f(1)) == ui::ComfortAction::quick_save);
    // Shift + F1 is not the help key: it does what the player has put on it.
    keys.keys[action("quick_save")] = {*parse_key_chord("Shift+F1"), KeyChord{}};
    ui::InputEvent shifted = f(1);
    shifted.shift = true;
    CHECK(meant("settings", shifted) == ui::ComfortAction::quick_save);
}

TEST_CASE("keys: the cell that waits for its key stays in sight", "[ui][keys]") {
    ui::KeyPageScreen page(nullptr, KeyBindings{}, Language::english, [](const KeyBindings&) {});
    const render::Rect cell = ui::key_page_cell_rect(0, 0);
    ui::InputEvent e = click({cell.x + 2, cell.y + 2}, ui::MouseButton::left);
    (void)page.handle(e);
    e.type = ui::InputEvent::Type::mouse_up;
    (void)page.handle(e);
    REQUIRE(page.waiting());
    ui::InputEvent wheel = click({cell.x + 2, cell.y + 2}, ui::MouseButton::middle);
    wheel.type = ui::InputEvent::Type::mouse_wheel;
    wheel.wheel = -30;
    (void)page.handle(wheel);
    CHECK(page.scroller().first() == 0);
}

// X became a key of the program when players had keys of their own already (#2804).
TEST_CASE("keys: who uses X for something else keeps it, and the pages of the mods can get another key", "[ui][keys]") {
    const auto at = [](std::string_view id) {
        return static_cast<std::size_t>(std::ranges::find(kKeyActions, id, &KeyAction::id) - kKeyActions.begin());
    };
    const auto pressed = [](std::string_view screen, char c, const KeyBindings& keys) {
        ui::InputEvent e;
        e.type = ui::InputEvent::Type::key_down;
        e.key = ui::Key::character;
        e.character = c;
        return ui::apply_key_bindings(screen, e, keys);
    };
    KeyBindings keys;
    CHECK(pressed("galaxy-map", 'x', keys)->character == 'x');
    keys.keys[at("colonies")][0] = key_of('x');
    CHECK(pressed("galaxy-map", 'x', keys)->character == 'c');
    CHECK(ui::key_conflicts(keys, at("colonies"), 0) == std::vector<std::size_t>{at("mod_pages")});  // and he is told
    keys.keys[at("mod_pages")][0] = key_of('y');
    CHECK(pressed("galaxy-map", 'y', keys)->character == 'x');
    CHECK(ui::key_conflicts(keys, at("colonies"), 0).empty());
    // His key closes what it has opened; the window's own letters stay.
    for (const std::string_view window : {"mod-page", "game-scripts"}) {
        CHECK(pressed(window, 'y', keys)->character == 'x');
        CHECK(pressed(window, 'm', keys)->character == 'm');
    }
    CHECK(pressed("game-scripts", 'e', keys)->character == 'e');
}

// Shift + X is the key of the panels of mods on the four screens that can have one (#2846), and of nothing elsewhere.
TEST_CASE("keys: the panels of the mods have their key on their four screens", "[ui][keys][panel]") {
    const auto asked = [](std::string_view screen, bool shift) {
        ui::InputEvent e;
        e.type = ui::InputEvent::Type::key_down;
        e.key = ui::Key::character;
        e.character = 'x';
        e.shift = shift;
        const auto bound = ui::apply_key_bindings(screen, e, KeyBindings{});
        REQUIRE(bound.has_value());
        return ui::comfort_action(screen, *bound, ComfortFeatures{});
    };
    for (const std::string_view screen : {"galaxy-map", "colony", "colonies-list", "fleets"}) {
        INFO(screen);
        CHECK(asked(screen, true) == ui::ComfortAction::mod_panels);
        CHECK(asked(screen, false) != ui::ComfortAction::mod_panels);
    }
    for (const std::string_view screen : {"leaders", "races", "info", "planets-list", "tactical", "main-menu", "build",
                                          "fleet-panel", "confirm-box", "game-menu"}) {
        INFO(screen);
        CHECK(asked(screen, true) != ui::ComfortAction::mod_panels);
    }
}
