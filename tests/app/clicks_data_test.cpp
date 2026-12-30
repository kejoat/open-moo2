// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Clicks on the screens of a running game, with the player's data (the owner's PC only: MOO2_LBX_DIR names the data
// folder, MOO2_SAVE_DIR the folder of the recorded saves). The sounds are those of the original's own click fields,
// read from its running program with the same save (docs/re/game-audio.md, #1419, #1422); the fleet panel comes back
// over another screen as it does there (docs/re/fleet-panel.md, #1250).
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include "../test_tmp.hpp"
#include "battle_play.hpp"
#include "new_game_walk.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/ui/fleet_panel.hpp"

using namespace openmoo2;
using namespace openmoo2::test;
namespace fs = std::filesystem;

namespace {

constexpr ui::ClickSound kButton = ui::ClickSound::button, kField = ui::ClickSound::field, kNone = ui::ClickSound::none;

// The game of the recordings, or a skipped test.
std::unique_ptr<Game> recorded_game(save::SidecarMode mode, const fs::path& folder,
                                    const std::string& name = "SAVE_011.GAM") {
    const std::string data = content::environment_variable("MOO2_LBX_DIR");
    const std::string saves = content::environment_variable("MOO2_SAVE_DIR");
    if (data.empty() || saves.empty()) {
        SKIP("MOO2_LBX_DIR or MOO2_SAVE_DIR is not set");
    }
    const fs::path save = content::from_utf8(saves) / name;
    if (!fs::exists(save)) {
        SKIP("the save of the recordings is not there");
    }
    static const auto rules = [] {
        auto loaded = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
        REQUIRE(loaded);
        return std::make_shared<const content::GameRules>(std::move(*loaded));
    }();
    fs::create_directories(folder);
    auto g = open(save, data, mode, rules, folder);
    for (int n = 0; n < 20 && g->shown() != "galaxy-map"; ++n) {
        g->key(ui::Key::escape);  // the choice of the rules over a save of the original
        g->run(30);
    }
    g->run(60);
    REQUIRE(g->shown() == "galaxy-map");
    return g;
}

struct Field {
    render::Rect at;  // of the original's table
    ui::ClickSound sound;
};
struct Shown {
    std::string name;
    std::vector<render::Point> way;  // clicks from the map
    std::vector<Field> fields;
};

// A few fields of every kind of each screen, and places without one.
std::vector<Shown> recorded_fields() {
    return {
        {"colonies-list",
         {{46, 452}},
         {{{619, 15, 10, 20}, kButton},
          {{619, 316, 11, 22}, kButton},
          {{531, 445, 85, 26}, kButton},
          {{89, 446, 50, 24}, kField},
          {{393, 446, 86, 24}, kField},
          {{12, 35, 90, 31}, kNone},    // a name
          {{101, 34, 134, 31}, kNone},  // farmers
          {{512, 35, 86, 31}, kNone},   // the building
          {{12, 200, 90, 20}, kNone},   // an empty row
          {{250, 380, 40, 40}, kNone}}},
        {"planets-list",
         {{114, 452}},
         {{{422, 16, 11, 19}, kButton},
          {{421, 448, 12, 19}, kButton},
          {{454, 440, 156, 25}, kButton},
          {{441, 200, 60, 24}, kField},
          {{441, 312, 183, 22}, kField},
          {{454, 386, 156, 23}, kField},
          {{18, 36, 397, 51}, kField},
          {{562, 66, 6, 6}, kField},
          {{418, 200, 16, 40}, kNone}}},
        {"fleets",
         {{196, 452}},
         {{{348, 380, 74, 28}, kButton},
          {{556, 430, 73, 27}, kButton},
          {{19, 249, 32, 19}, kButton},
          {{342, 430, 73, 27}, kButton},
          {{441, 380, 90, 29}, kField},
          {{425, 435, 61, 19}, kField},
          {{487, 435, 60, 19}, kField},
          {{549, 380, 73, 28}, kNone},  // SCRAP without a marked ship
          {{606, 59, 13, 24}, kNone},   // the arrows of a grid that shows every ship
          {{605, 325, 14, 25}, kNone},
          {{347, 53, 59, 58}, kField},
          {{214, 127, 12, 13}, kField},
          {{471, 230, 50, 50}, kNone},
          {{60, 300, 100, 60}, kNone}}},
        {"leaders",
         {{356, 452}},
         {{{538, 441, 80, 27}, kButton},
          {{568, 205, 35, 21}, kButton},
          {{327, 205, 35, 21}, kButton},
          {{463, 441, 75, 28}, kField},
          {{388, 441, 75, 28}, kField},
          {{156, 11, 141, 24}, kField},
          {{94, 50, 191, 16}, kField},
          {{462, 121, 23, 23}, kField},
          {{514, 304, 12, 13}, kField},
          {{40, 300, 100, 60}, kNone}}},
        {"races", {{420, 452}}, {{{535, 433, 73, 18}, kButton}, {{40, 100, 200, 60}, kNone}}},
        {"info",
         {{496, 452}},
         {{{535, 434, 91, 30}, kButton}, {{21, 77, 164, 25}, kField}, {{21, 154, 164, 27}, kField}}},
        {"info",
         {{496, 452}, {100, 62}},
         {{{233, 427, 86, 19}, kButton}, {{457, 427, 41, 19}, kButton}, {{300, 200, 100, 40}, kNone}}},
        {"info",
         {{496, 452}, {100, 88}},
         {{{216, 427, 102, 18}, kButton},
          {{438, 427, 77, 18}, kButton},
          {{410, 65, 13, 15}, kNone},  // an arrow without another page
          {{223, 64, 178, 27}, kNone}}},
        {"colony",
         {{46, 452}, {56, 50}},
         {{{556, 459, 73, 20}, kButton},
          {{556, 427, 73, 20}, kButton},
          {{519, 123, 62, 22}, kButton},
          {{590, 123, 39, 23}, kButton},
          {{525, 26, 106, 12}, kField},
          {{128, 62, 174, 30}, kNone},
          {{310, 62, 100, 30}, kNone},
          {{33, 28, 81, 21}, kNone},
          {{20, 300, 80, 60}, kNone}}},
        {"build",
         {{46, 452}, {56, 50}, {549, 134}},
         {{{493, 447, 62, 19}, kButton},
          {{560, 447, 64, 19}, kButton},
          {{503, 411, 113, 21}, kButton},
          {{490, 342, 134, 22}, kField},
          {{207, 349, 252, 22}, kField},
          {{13, 20, 172, 19}, kField},
          {{485, 58, 139, 19}, kField},
          {{40, 300, 80, 60}, kNone}}},
        {"tax-box",
         {{580, 85}},
         {{{234, 198, 40, 22}, kField}, {{357, 198, 44, 22}, kField}, {{237, 254, 73, 19}, kButton}}},
        {"fleet-panel",
         {{374, 38}},
         {{{36, 267, 54, 54}, kField},
          {{152, 267, 54, 54}, kField},
          {{39, 324, 48, 21}, kButton},
          {{24, 357, 195, 32}, kButton},
          {{24, 389, 195, 32}, kButton},
          {{60, 235, 120, 20}, kNone}}},
    };
}

// The fleet panel in front.
ui::FleetPanel& panel_of(Game& g) {
    auto* panel = dynamic_cast<ui::FleetPanel*>(g.stack.top());
    REQUIRE(panel != nullptr);
    return *panel;
}

// The places of one screen of a new game sound as the original's fields there.
void check_sounds(ui::ScreenStack& stack, const std::string& name, const std::vector<Field>& fields) {
    REQUIRE(stack.top()->name() == name);
    for (const Field& f : fields) {
        INFO(name << " " << f.at.x << "," << f.at.y);
        CHECK(stack.click_sound({f.at.x + f.at.w / 2, f.at.y + f.at.h / 2}) == f.sound);
    }
}

}  // namespace

TEST_CASE("clicks: the screens of a new game sound as the original's fields do (#1827)", "[app][audio][data]") {
    const std::string data = content::environment_variable("MOO2_LBX_DIR");
    if (data.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    for (const auto mode : {save::SidecarMode::classic, save::SidecarMode::modern}) {
        INFO("mode " << static_cast<int>(mode));
        new_game_walk::Menu g(data, mode);
        g.options.headless = true;
        check_sounds(g.stack, "main-menu", {{{415, 217, 153, 22}, kField}, {{60, 60, 40, 40}, kNone}});
        new_game_walk::press(g.stack, ui::Key::character, 'n');
        check_sounds(g.stack, "new-game-options",
                     {{{136, 124, 68, 66}, kNone},  // a picture and its plate change without a sound
                      {{276, 354, 101, 21}, kNone},
                      {{395, 300, 144, 30}, kField},
                      {{395, 335, 144, 31}, kField},
                      {{395, 264, 144, 32}, kField},
                      {{115, 391, 95, 22}, kButton},
                      {{433, 392, 95, 23}, kButton},
                      {{20, 440, 40, 30}, kNone}});
        new_game_walk::click(g.stack, {480, 403});
        new_game_walk::press(g.stack, ui::Key::enter);  // the window of the rules
        const std::vector<Field> races{
            {{351, 90, 123, 45}, kButton}, {{477, 330, 123, 45}, kButton}, {{100, 100, 100, 100}, kNone}};
        check_sounds(g.stack, "race-select", races);
        new_game_walk::click(g.stack, {538, 400});
        check_sounds(g.stack, "race-select", races);  // the choice of a picture
        new_game_walk::click(g.stack, {410, 110});
        check_sounds(g.stack, "custom-race",
                     {{{506, 448, 67, 21}, kButton},
                      {{76, 448, 68, 21}, kButton},
                      {{60, 72, 145, 10}, kField},
                      {{234, 411, 159, 10}, kField},
                      {{422, 408, 173, 10}, kField},
                      {{248, 15, 151, 15}, kNone},  // the name
                      {{600, 460, 30, 15}, kNone}});
        new_game_walk::click(g.stack, {540, 458});
        check_sounds(g.stack, "ruler-name",
                     {{{273, 225, 99, 29}, kButton}, {{211, 179, 103, 27}, kField}, {{320, 300, 40, 40}, kNone}});
        new_game_walk::click(g.stack, {320, 239});
        check_sounds(g.stack, "banner-select",
                     {{{96, 144, 84, 99}, kField}, {{467, 280, 84, 99}, kField}, {{600, 440, 30, 30}, kNone}});
    }
}

TEST_CASE("clicks: the screens of a game sound as the original's fields do (#1422)", "[app][audio][data]") {
    const fs::path folder = unique_root("openmoo2-click-sounds");
    for (const auto mode : {save::SidecarMode::classic, save::SidecarMode::modern}) {
        for (const Shown& screen : recorded_fields()) {
            INFO("mode " << static_cast<int>(mode) << ", " << screen.name << ", clicks " << screen.way.size());
            auto g = recorded_game(mode, folder);
            // The Remake has the original's five pages of the information screen while the encyclopedia is off (#2415).
            g->session.comforts.encyclopedia = g->session.comforts.encyclopedia && screen.name != "info";
            for (const render::Point at : screen.way) {
                g->click(at);
                g->run(90);
            }
            REQUIRE(g->shown() == screen.name);
            for (const Field& f : screen.fields) {
                INFO(f.at.x << "," << f.at.y);
                CHECK(g->stack.click_sound({f.at.x + f.at.w / 2, f.at.y + f.at.h / 2}) == f.sound);
            }
        }
    }
    fs::remove_all(folder);
}

TEST_CASE("clicks: in Classic a key sounds as the original's field it presses, in the Remake it is silent (#1827)",
          "[app][audio][data]") {
    const fs::path folder = unique_root("openmoo2-key-sounds");
    struct Keys {
        std::vector<render::Point> way;  // clicks from the map
        std::string buttons, fields, silent;
        std::string save = "SAVE_011.GAM";
    };
    // Nobody is known in the first save and one governor is there; the second has other empires.
    const std::string known = "SAVE_058.GAM";
    const std::vector<Keys> screens{{{}, "tcpflri+-", "g", "xz1"},
                                    {{{46, 452}}, "+-", "npfisrb", "\x1bx"},
                                    {{{114, 452}}, "+-\x1b", "12345c", "xo"},
                                    {{{196, 452}}, ",.al\x1b", "ruc", "xs+-"},
                                    {{{196, 452}, {376, 82}}, ",.als\x1b", "ruc", "x+-"},
                                    {{{356, 452}}, ",.\x1b", "scpd", "zhx"},
                                    {{{356, 452}, {226, 22}}, ",.+-\x1b", "sc", "pdhx"},
                                    {{{420, 452}}, "\x1b", "", "ardi"},
                                    {{{420, 452}}, "ardi\x1b", "", "x", known},
                                    {{{580, 85}}, "\x1b", "012345", "x"},
                                    {{{46, 452}, {56, 50}, {549, 134}}, "red", "", "<>b\x1b"},
                                    {{{46, 452}, {56, 50}, {549, 134}, {590, 388}, {529, 141}}, "lb\x1b", "", "axc"},
                                    {{{496, 452}}, "\x1b", "", "x"},
                                    {{{374, 38}}, "t\x1b", "g", "x"},
                                    {{{46, 452}, {56, 50}}, "lb<", "a\x1b", ">cx"}};
    for (const auto mode : {save::SidecarMode::classic, save::SidecarMode::modern}) {
        const bool classic = mode == save::SidecarMode::classic;
        for (const Keys& screen : screens) {
            auto g = recorded_game(mode, folder, screen.save);
            g->stack.set_original_keys([classic] { return classic; });
            for (const render::Point at : screen.way) {
                g->click(at);
                g->run(90);
            }
            const auto check = [&](const std::string& keys, ui::ClickSound sound) {
                for (const char c : keys) {
                    INFO("mode " << static_cast<int>(mode) << ", " << g->shown() << ", key " << static_cast<int>(c));
                    ui::InputEvent e;
                    e.key = c == '\x1b' ? ui::Key::escape : ui::Key::character;
                    e.character = c == '\x1b' ? '\0' : c;
                    CHECK(g->stack.key_sound(e) == (classic ? sound : kNone));
                }
            };
            check(screen.buttons, kButton);
            check(screen.fields, kField);
            check(screen.silent, kNone);
        }
        // Enter clicks at the pointer and sounds as what lies there.
        auto g = recorded_game(mode, folder);
        g->stack.set_original_keys([classic] { return classic; });
        ui::InputEvent e;
        e.type = ui::InputEvent::Type::mouse_move;
        e.pos = {46, 452};
        g->stack.handle(e);
        ui::InputEvent enter;
        enter.key = ui::Key::enter;
        CHECK(g->stack.key_sound(enter) == (classic ? kButton : kNone));
    }
    fs::remove_all(folder);
}

TEST_CASE("clicks: a double click opens one screen, whatever lies under its second half (#2480)", "[app][book][data]") {
    const fs::path folder = unique_root("openmoo2-double-click");
    const auto twice = [](Game& g, render::Point at) {
        g.click(at);
        g.run(8);  // the next screen is there now
        ui::InputEvent e;
        e.pos = at;
        e.clicks = 2;
        for (const auto type : {ui::InputEvent::Type::mouse_down, ui::InputEvent::Type::mouse_up}) {
            e.type = type;
            g.stack.handle(e);
        }
        g.run(90);
    };
    auto g = recorded_game(save::SidecarMode::modern, folder);
    g->session.comforts.encyclopedia = true;
    twice(*g, {496, 452});  // INFO of the map, under it CODEX
    CHECK(g->shown() == "info");
    twice(*g, {498, 446});  // CODEX, under it Close
    CHECK(g->shown() == "encyclopedia");
    twice(*g, {498, 446});  // Close, under it CODEX
    CHECK(g->shown() == "info");
    g->click({537, 449});  // the right end of CODEX's plate
    g->run(90);
    CHECK(g->shown() == "encyclopedia");
}

TEST_CASE("clicks: the panel of a split fleet comes back over another screen with the ships it showed (#1250)",
          "[app][fleet][data]") {
    const fs::path folder = unique_root("openmoo2-split-fleet");
    for (const auto mode : {save::SidecarMode::classic, save::SidecarMode::modern}) {
        INFO("mode " << static_cast<int>(mode));
        auto g = recorded_game(mode, folder);
        g->click({374, 38});
        g->run(30);
        const std::vector<std::uint16_t> all = panel_of(*g).slots();
        REQUIRE(all.size() == 3);
        g->click({120, 290});
        g->click({178, 290});
        const std::vector<std::uint16_t> sent = panel_of(*g).marked_slots();
        REQUIRE(sent.size() == 1);
        g->click({365, 102});  // a star
        g->run(30);
        const std::vector<std::uint16_t> stay = panel_of(*g).slots();
        REQUIRE(stay.size() == 2);
        REQUIRE(std::ranges::find(stay, sent.front()) == stay.end());
        for (int n = 0; n < 2; ++n) {
            g->click({46, 452});
            g->run(90);
            REQUIRE(g->shown() == "colonies-list");
            g->click({570, 458});
            g->run(90);
            CHECK(panel_of(*g).slots() == stay);
            CHECK(panel_of(*g).marked_slots().empty());
        }
    }
    fs::remove_all(folder);
}
