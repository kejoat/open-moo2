// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The keys of the comforts (#234): which key means what on which screen, and the list of keys. No game data.
#include "openmoo2/ui/comfort_keys.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <string>

#include "openmoo2/ui/colony_sorts.hpp"
#include "openmoo2/ui/key_help_screen.hpp"
#include "openmoo2/ui/key_map.hpp"

using namespace openmoo2;
using ui::ComfortAction;

namespace {

// Input events for the screen under test.
ui::InputEvent letter(char c) {
    ui::InputEvent e;
    e.key = ui::Key::character;
    e.character = c;
    return e;
}
// A function key and a tab press.
ui::InputEvent function(std::uint8_t n) {
    ui::InputEvent e;
    e.key = ui::Key::function;
    e.number = n;
    return e;
}
ui::InputEvent tab(bool shift) {
    ui::InputEvent e;
    e.key = ui::Key::tab;
    e.shift = shift;
    return e;
}

}  // namespace

TEST_CASE("comfort keys: E sends ships exploring on the fleet panel and the fleets screen", "[ui][scouts]") {
    ComfortFeatures on;
    CHECK(ui::comfort_action("fleet-panel", letter('e'), on) == ComfortAction::explore);
    CHECK(ui::comfort_action("fleets", letter('e'), on) == ComfortAction::explore);
    CHECK_FALSE(ui::comfort_action("galaxy-map", letter('e'), on));
    CHECK_FALSE(ui::comfort_action("colony", letter('e'), on));
    on.scouts = false;
    CHECK_FALSE(ui::comfort_action("fleet-panel", letter('e'), on));
    CHECK_FALSE(ComfortFeatures::none().scouts);
    CHECK_FALSE(ComfortFeatures{}.battle_forecast);  // a matter of taste: off until wanted (#303)
}

TEST_CASE("comfort keys: V opens the replay from the map once for each press (#2428)", "[ui][comforts][classic]") {
    ui::InputEvent v = letter('v');
    CHECK(ui::comfort_action("galaxy-map", v, ComfortFeatures{}) == ComfortAction::replay);
    CHECK_FALSE(ui::comfort_action("replay", v, ComfortFeatures{}));            // there it is the replay's own key
    CHECK_FALSE(ui::comfort_action("galaxy-map", v, ComfortFeatures::none()));  // what Classic has
    v.repeat = true;                                                            // still held after it closed the replay
    CHECK_FALSE(ui::comfort_action("galaxy-map", v, ComfortFeatures{}));
}

TEST_CASE("comfort keys: F fills the ship on the design screen, Shift + D the free designs on the build screen (#1053)",
          "[ui][design_fill][classic]") {
    ComfortFeatures on;
    CHECK(on.design_fill);  // on at first: nothing happens without the key
    CHECK(ui::comfort_action("ship-design", letter('f'), on) == ComfortAction::design_fill);
    CHECK_FALSE(ui::comfort_action("build", letter('f'), on));
    CHECK(ui::comfort_action("galaxy-map", letter('f'), on) == ComfortAction::fleets);
    // The screen's own keys stay: CLEAR, BUILD, the slots.
    for (const char c : {'l', 'b', '1', '2', '3', '4', '5'}) {
        CHECK_FALSE(ui::comfort_action("ship-design", letter(c), on));
    }
    ui::InputEvent free = letter('d');
    CHECK_FALSE(ui::comfort_action("build", free, on));  // D alone stays the original's DESIGN
    free.shift = true;
    CHECK(ui::comfort_action("build", free, on) == ComfortAction::fill_designs);
    CHECK_FALSE(ui::comfort_action("ship-design", free, on));
    CHECK_FALSE(ui::comfort_action("galaxy-map", free, on));
    CHECK_FALSE(ui::comfort_action("build", free, ComfortFeatures::none()));  // what Classic has
    on.design_fill = false;
    CHECK_FALSE(ui::comfort_action("ship-design", letter('f'), on));
    CHECK_FALSE(ui::comfort_action("build", free, on));
    CHECK_FALSE(ComfortFeatures::none().design_fill);
}

TEST_CASE("comfort keys: letters work on the map only, function keys on every main screen", "[ui][comforts]") {
    const ComfortFeatures on;
    CHECK(ui::comfort_action("galaxy-map", letter('c'), on) == ComfortAction::colonies);
    CHECK(ui::comfort_action("galaxy-map", letter('t'), on) == ComfortAction::end_turn);
    CHECK(ui::comfort_action("planets-list", function(2), on) == ComfortAction::colonies);
    CHECK(ui::comfort_action("colony", function(1), on) == ComfortAction::help);
    // The original's own letters of the lists, the settings key and the ship design key stay with the screens.
    for (const char c : {'n', 'p', 'f', 'i', 's', 'r', 'b'}) {
        CHECK_FALSE(ui::comfort_action("colonies-list", letter(c), on));
    }
    CHECK_FALSE(ui::comfort_action("leaders", letter('c'), on));
    // No list of keys over the settings, a help box or the list itself.
    for (const char* screen : {"settings", "help-box", "key-help"}) {
        CHECK_FALSE(ui::comfort_action(screen, function(1), on));
    }
    CHECK_FALSE(ui::comfort_action("galaxy-map", letter('d'), on));
    CHECK_FALSE(ui::comfort_action("galaxy-map", function(10), on));
    // Nothing leaves a screen with something unfinished.
    for (const char* screen : {"build", "confirm-box", "notice-box", "council", "landing"}) {
        CHECK_FALSE(ui::comfort_action(screen, function(2), on));
        CHECK_FALSE(ui::comfort_action(screen, function(9), on));
    }
    CHECK_FALSE(ui::comfort_action("tactical", function(2), on));  // F5 and F9 work there: battle_save_test.cpp
    ui::InputEvent ctrl = letter('c');
    ctrl.ctrl = true;
    CHECK_FALSE(ui::comfort_action("galaxy-map", ctrl, on));
}

TEST_CASE("comfort keys: F5 saves in every window of a game, in the Remake only (#1133)", "[ui][comforts][classic]") {
    const ComfortFeatures on;
    ComfortFeatures off;
    off.quick_save = false;
    for (const char* screen :
         {"build", "confirm-box", "notice-box", "council", "landing", "battle-target", "colony-popup", "monster-demand",
          "combat-report", "hand-over", "next-player", "news", "audience", "turn-summary", "settings", "score"}) {
        INFO(screen);
        CHECK(ui::comfort_action(screen, function(5), on) == ComfortAction::quick_save);
        CHECK_FALSE(ui::comfort_action(screen, function(5), off));
        CHECK_FALSE(ui::comfort_action(screen, function(5), ComfortFeatures::none()));  // what Classic has
    }
    // Every key skips a film, stops the turns that run by themselves, and may be the one the player binds.
    for (const char* screen : {"video", "event-clip", "run-turns", "turn-note", "key-page", "main-menu"}) {
        INFO(screen);
        CHECK_FALSE(ui::comfort_action(screen, function(5), on));
    }
}

TEST_CASE("comfort keys: F1 ends a film like every key and opens no list over it (#1402)", "[ui][comforts]") {
    for (const char* film : {"video", "event-clip"}) {
        INFO(film);
        CHECK_FALSE(ui::comfort_action(film, function(1), ComfortFeatures{}));
    }
    CHECK(ui::comfort_action("notice-box", function(1), ComfortFeatures{}) == ComfortAction::help);
}

TEST_CASE("comfort keys: Shift + T never ends a single turn", "[ui][comforts]") {
    ComfortFeatures on;
    ui::InputEvent run = letter('t');
    run.shift = true;
    CHECK_FALSE(ui::comfort_action("galaxy-map", run, on));  // off at first (S132): nothing, not one turn unasked
    CHECK(ui::comfort_action("galaxy-map", letter('t'), on) == ComfortAction::end_turn);
    on.run_turns = true;
    CHECK(ui::comfort_action("galaxy-map", run, on) == ComfortAction::run_turns);
    CHECK_FALSE(ui::comfort_action("galaxy-map", run, ComfortFeatures::none()));  // Classic: the map's own key
    CHECK(ui::comfort_action("galaxy-map", letter('t'), on) == ComfortAction::end_turn);
}

TEST_CASE("comfort keys: N jumps, F5 and F9 save and load, every switch takes its keys away", "[ui][comforts]") {
    const ComfortFeatures on;
    ui::InputEvent back = letter('n');
    back.shift = true;
    CHECK(ui::comfort_action("galaxy-map", letter('n'), on) == ComfortAction::next_colony);
    CHECK(ui::comfort_action("galaxy-map", back, on) == ComfortAction::next_fleet);
    CHECK(ui::comfort_action("fleet-panel", back, on) == ComfortAction::next_fleet);
    CHECK(ui::comfort_action("fleet-panel", letter('n'), on) == ComfortAction::mark_none);
    // Tab goes through the areas of the map (#1801).
    CHECK_FALSE(ui::comfort_action("galaxy-map", tab(false), on));
    CHECK_FALSE(ui::comfort_action("galaxy-map", tab(true), on));
    CHECK_FALSE(ui::comfort_action("rules", tab(false), on));
    CHECK(ui::comfort_action("fleets", function(5), on) == ComfortAction::quick_save);
    CHECK(ui::comfort_action("main-menu", function(9), on) == ComfortAction::quick_load);
    CHECK_FALSE(ui::comfort_action("main-menu", function(5), on));
    const ComfortFeatures off = ComfortFeatures::none();
    for (std::uint8_t n = 1; n <= 9; ++n) {
        CHECK_FALSE(ui::comfort_action("galaxy-map", function(n), off));
    }
    for (char c = 'a'; c <= 'z'; ++c) {
        CHECK_FALSE(ui::comfort_action("galaxy-map", letter(c), off));
    }
    CHECK_FALSE(ui::comfort_action("galaxy-map", tab(false), off));
    CHECK_FALSE(ui::comfort_action("galaxy-map", tab(true), off));
}

// The original's battle has no such key: without the switch the screen gets the W as it always did.
TEST_CASE("comfort keys: Shift + W lets all ships of a battle wait, in the Remake only (#699)",
          "[ui][comforts][classic]") {
    ui::InputEvent key = letter('w');
    CHECK_FALSE(ui::comfort_action("tactical", key, ComfortFeatures{}));  // W alone stays the original's WAIT
    key.shift = true;
    CHECK_FALSE(ui::comfort_action("tactical", key, ComfortFeatures{}));  // off at first (S132)
    ComfortFeatures on;
    on.battle_wait_all = true;
    CHECK(ui::comfort_action("tactical", key, on) == ComfortAction::battle_wait_all);
    CHECK_FALSE(ui::comfort_action("ground-combat", key, on));
    CHECK_FALSE(ui::comfort_action("galaxy-map", key, on));
    CHECK_FALSE(ui::comfort_action("tactical", key, ComfortFeatures::none()));  // what Classic has
}

TEST_CASE("comfort keys: the list shows the keys that are switched on, in both languages", "[ui][comforts]") {
    // A new player's list names neither of the two that are off at first (S132).
    const auto fresh = ui::active_key_help(ComfortFeatures{});
    CHECK(std::ranges::none_of(fresh, [](const ui::KeyHelp& line) {
        return line.on == &ComfortFeatures::run_turns || line.on == &ComfortFeatures::battle_wait_all;
    }));
    ComfortFeatures everything;
    everything.run_turns = everything.battle_wait_all = true;
    const auto all = ui::active_key_help(everything, true, true);
    CHECK(all.size() == ui::key_help().size());
    // The third: the goals of a campaign, only while one is played (#1066). The fourth and fifth: the pages and the
    // panels of mods, only in a game with their scripts (#2804, #2846). The sixth: the goals beside the map (#2927).
    CHECK(all.size() == fresh.size() + 6);
    const auto goals = [](const ui::KeyHelp& line) { return line.action == ui::kCampaignKeyLine; };
    CHECK(std::ranges::none_of(fresh, goals));
    CHECK(std::ranges::count_if(all, goals) == 1);
    CHECK(std::ranges::count(fresh, "X", &ui::KeyHelp::keys_english) == 0);
    CHECK(std::ranges::count(ui::active_key_help({}, true), "X", &ui::KeyHelp::keys_english) == 0);
    CHECK(std::ranges::count(ui::active_key_help({}, false, true), "X", &ui::KeyHelp::keys_english) == 1);
    CHECK(std::ranges::count(fresh, "Shift + X", &ui::KeyHelp::keys_english) == 0);
    CHECK(std::ranges::count(ui::active_key_help({}, false, true), "Shift + X", &ui::KeyHelp::keys_english) == 1);
    const auto beside_map = [](const ComfortFeatures& on, bool campaign) {
        return std::ranges::count_if(ui::active_key_help(on, campaign), [](const ui::KeyHelp& line) {
            return line.keys_english == "Shift + X" && line.english.starts_with("Campaign");
        });
    };
    CHECK(beside_map({}, true) == 1);
    CHECK(beside_map({}, false) == 0);
    CHECK(beside_map({.campaign_goals = false}, true) == 0);
    CHECK(beside_map({.screen_keys = false}, true) == 0);  // the key does nothing then
    CHECK(std::ranges::count(all, "1 to 5", &ui::KeyHelp::keys_english) == 1);
    CHECK(std::ranges::count(fresh, "Right click", &ui::KeyHelp::keys_english) == 1);  // #1524
    const auto few = ui::active_key_help(ComfortFeatures::none());
    CHECK_FALSE(few.empty());
    CHECK(few.size() < all.size());
    for (const ui::KeyHelp& line : all) {
        CHECK_FALSE(line.keys_english.empty());
        CHECK_FALSE(line.keys_german.empty());
        CHECK_FALSE(line.english.empty());
        CHECK_FALSE(line.german.empty());
    }
    ui::KeyHelpScreen help(nullptr, nullptr, ComfortFeatures{}, Language::english);
    CHECK_FALSE(help.opaque());
    CHECK(help.handle(letter('x')).kind == ui::Transition::Kind::pop);
}

TEST_CASE("comfort keys: without the quick save the list promises F5 and F9 nowhere (#1587)", "[ui][comforts]") {
    ComfortFeatures on;
    on.quick_save = false;
    REQUIRE(on.save_in_battle);
    for (const ui::KeyHelp& line : ui::active_key_help(on)) {
        for (const std::string_view keys : {line.keys_english, line.keys_german}) {
            INFO(keys);
            CHECK(keys.find("F5") == std::string_view::npos);
            CHECK(keys.find("F9") == std::string_view::npos);
        }
    }
}

TEST_CASE("comfort keys: the list names the sorts of the colonies list as their buttons do (#1373)", "[ui][comforts]") {
    const auto line = std::ranges::find(ui::key_help(), "M G D V", &ui::KeyHelp::keys_english);
    REQUIRE(line != ui::key_help().end());
    // The words are those on the four buttons themselves; English writes them small in the list.
    std::string english = "List: ", german = "Liste: ";
    for (std::size_t i = 0; i < ui::kExtraSortWidth.size(); ++i) {
        const std::string_view joint = i == 0 ? "" : ", ";
        std::string word{ui::further_sort_word(i, false)};
        word.front() = static_cast<char>(word.front() - 'A' + 'a');
        english += std::string{joint} + word;
        german += std::string{joint} + std::string{ui::further_sort_word(i, true)};
    }
    CHECK(line->english == english);
    CHECK(line->german == german);
}

TEST_CASE("comfort keys: a list of keys longer than the box is scrolled", "[ui][comforts]") {
    ui::KeyHelpScreen help(nullptr, nullptr, ComfortFeatures{}, Language::english);
    const std::size_t lines = ui::active_key_help(ComfortFeatures{}).size();
    REQUIRE(lines > ui::kKeyHelpRows);
    ui::InputEvent down;
    down.type = ui::InputEvent::Type::key_down;
    down.key = ui::Key::page_down;
    for (std::size_t n = 0; n < lines; n += ui::kKeyHelpRows) {
        CHECK(help.handle(down).kind == ui::Transition::Kind::stay);
    }
    CHECK(help.first() == lines - ui::kKeyHelpRows);  // the end, not past it
    ui::InputEvent wheel;
    wheel.type = ui::InputEvent::Type::mouse_wheel;
    wheel.wheel = 1;
    CHECK(help.handle(wheel).kind == ui::Transition::Kind::stay);
    CHECK(help.first() == lines - ui::kKeyHelpRows - 3);  // a notch moves three lines
    for (std::size_t n = 0; n < lines; ++n) {
        help.handle(wheel);
    }
    CHECK(help.first() == 0);
    CHECK(help.handle(letter('x')).kind == ui::Transition::Kind::pop);  // any other key still closes it
}

TEST_CASE("comfort keys: the wheel switch covers the lists and nothing else", "[ui][comforts]") {
    for (const std::string_view list :
         {"colonies-list", "planets-list", "fleets", "info", "colony-send-box", "turn-summary", "races"}) {
        CHECK(ui::is_wheel_list(list));
    }
    for (const std::string_view other : {"galaxy-map", "settings", "rules", "fleet-panel"}) {
        CHECK_FALSE(ui::is_wheel_list(other));
    }
}

TEST_CASE("comfort keys: I opens the information screen, the other keys lead on from it", "[ui][comforts]") {
    CHECK(ui::comfort_action("galaxy-map", letter('i'), ComfortFeatures{}) == ComfortAction::info);
    CHECK(ui::screen_of(ComfortAction::info) == "info");
    CHECK(ui::comfort_action("info", function(2), ComfortFeatures{}) == ComfortAction::colonies);
    CHECK_FALSE(ui::comfort_action("info", letter('i'), ComfortFeatures{}));
}

TEST_CASE("comfort keys: Shift + M is another piece of music, the letter alone stays the screen's (#1882)",
          "[ui][comforts]") {
    ui::InputEvent key = letter('m');
    CHECK(ui::comfort_action("galaxy-map", key, ComfortFeatures{}) != ComfortAction::next_track);
    CHECK(ui::comfort_action("galaxy-map", key, ComfortFeatures{}) == ComfortAction::message_log);
    key.shift = true;
    for (const char* screen :
         {"galaxy-map", "colonies-list", "fleets", "fleet-panel", "leaders", "colony", "tactical"}) {
        INFO(screen);
        CHECK(ui::comfort_action(screen, key, ComfortFeatures{}) == ComfortAction::next_track);
        CHECK_FALSE(ui::comfort_action(screen, key, ComfortFeatures::none()));  // what Classic has
        const auto bound = ui::apply_key_bindings(screen, key, KeyBindings{});
        REQUIRE(bound);
        CHECK(bound->shift);
    }
    for (const char* screen : {"main-menu", "build", "ship-design", "video"}) {
        INFO(screen);
        CHECK(ui::comfort_action(screen, key, ComfortFeatures{}) != ComfortAction::next_track);
    }
}

TEST_CASE("comfort keys: the line of the main menu names every letter the Remake adds there (#2467)",
          "[ui][comforts]") {
    const auto line =
        std::ranges::find_if(ui::key_help(), [](const ui::KeyHelp& l) { return l.english.starts_with("Main menu:"); });
    REQUIRE(line != ui::key_help().end());
    CHECK(line->keys_english == "O / A / D");
    CHECK(line->keys_german == "O / A / D");
    CHECK(line->english.find("mods") != std::string_view::npos);
    CHECK(line->german.find("Mods") != std::string_view::npos);
}
