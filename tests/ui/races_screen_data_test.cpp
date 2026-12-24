// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Data-gated comparison of the diplomacy screen with DOSBox captures of the original (needs the player's own data and
// saves, owner's PC only; docs/re/diplomacy-screen.md "Verification"). Runs when MOO2_LBX_DIR names the data folder and
// OPENMOO2_RACES_SCREEN_CASES a local text file with one case per line:
//
//   <save.GAM> <capture.png> [key=<c>] [click=x,y] [hover=x,y] [pal255=r,g,b] [ignore=x,y,w,h]...
//
// The steps replay in order on a fresh screen: `key=` sends a key (`x` escape), `click=` a left click, `hover=` moves
// the pointer. Every pixel of the 640x480 screen is compared with the capture except the `ignore` rectangles (the
// mouse pointer of the capture, for instance). Spies that are put down go there (#935); `pal255` is the colour that the
// frames which follow the pointer had in the capture (it swings).
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

#include "held_walk.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/formats/png.hpp"
#include "openmoo2/save/game_state.hpp"
#include "openmoo2/save/races_screen.hpp"
#include "openmoo2/ui/races_screen.hpp"
#include "speed_fixture.hpp"

using namespace openmoo2;

namespace {

// True when the pixel lies in one of the ignored rectangles.
bool inside(const std::vector<render::Rect>& rects, render::Point p) {
    for (const render::Rect& r : rects) {
        if (r.contains(p)) {
            return true;
        }
    }
    return false;
}

// The rule groups the view reads.
struct Rules {
    sim::EconomyRules economy;
    sim::ResearchRules research;
    sim::DiplomacyRules diplomacy;
    sim::EspionageRules espionage;
};

// The classic rules from data/rules.
Rules classic_rules() {
    const auto game = content::load_game_rules(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(game.has_value());
    return {game->economy, game->research, game->diplomacy, game->espionage};
}

// Parses "x,y".
render::Point parse_point(const std::string& text) {
    const auto comma = text.find(',');
    return {std::stoi(text.substr(0, comma)), std::stoi(text.substr(comma + 1))};
}

}  // namespace

TEST_CASE("diplomacy screen: the screen equals DOSBox captures of the original (needs MOO2_LBX_DIR)",
          "[ui][races][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    const std::string cases_file = content::environment_variable("OPENMOO2_RACES_SCREEN_CASES");
    if (dir.empty() || cases_file.empty()) {
        SKIP("MOO2_LBX_DIR or OPENMOO2_RACES_SCREEN_CASES is not set");
    }
    std::ifstream cases(content::from_utf8(cases_file));
    REQUIRE(cases);
    content::DataFiles files{content::from_utf8(dir)};
    ui::Assets assets(files);
    const Rules rules = classic_rules();
    std::string line;
    int checked = 0;
    while (std::getline(cases, line)) {
        if (line.empty() || line[0] == '#') {
            continue;
        }
        std::stringstream words(line);
        std::string save_path;
        std::string capture_path;
        words >> save_path >> capture_path;
        std::vector<render::Rect> ignore;
        std::optional<formats::Rgb> swing;
        std::vector<ui::InputEvent> steps;
        std::string word;
        while (words >> word) {
            ui::InputEvent e;
            if (word.rfind("key=", 0) == 0) {
                const char c = word[4];
                e.type = ui::InputEvent::Type::key_down;
                if (c == 'u' || c == 'd') {
                    e.key = c == 'u' ? ui::Key::up : ui::Key::down;
                } else if (c == 'x') {
                    e.key = ui::Key::escape;
                } else {
                    e.key = ui::Key::character;
                    e.character = c;
                }
                steps.push_back(e);
            } else if (word.rfind("click=", 0) == 0) {
                e.type = ui::InputEvent::Type::mouse_move;
                e.pos = parse_point(word.substr(6));
                steps.push_back(e);
                e.type = ui::InputEvent::Type::mouse_down;
                steps.push_back(e);
            } else if (word.rfind("hover=", 0) == 0) {
                e.type = ui::InputEvent::Type::mouse_move;
                e.pos = parse_point(word.substr(6));
                steps.push_back(e);
            } else if (word.rfind("pal255=", 0) == 0) {
                std::stringstream numbers(word.substr(7));
                std::array<int, 3> v{};
                char comma = ',';
                numbers >> v[0] >> comma >> v[1] >> comma >> v[2];
                REQUIRE(numbers);
                swing = formats::Rgb{static_cast<std::uint8_t>(v[0]), static_cast<std::uint8_t>(v[1]),
                                     static_cast<std::uint8_t>(v[2])};
            } else {
                REQUIRE(word.rfind("ignore=", 0) == 0);
                std::stringstream numbers(word.substr(7));
                std::string part;
                std::vector<int> v;
                while (std::getline(numbers, part, ',')) {
                    v.push_back(std::stoi(part));
                }
                REQUIRE(v.size() == 4);
                ignore.push_back({v[0], v[1], v[2], v[3]});
            }
        }
        auto save = save::read_save_file(content::from_utf8(save_path));
        REQUIRE(save);
        auto block = save::read_galaxy_block(*save, save_path);
        REQUIRE(block);
        auto view = save::to_races_view(*save, block->current_player, rules.economy, rules.research, rules.diplomacy,
                                        rules.espionage, save_path);
        REQUIRE(view);
        auto art = ui::load_races_art(assets);
        REQUIRE(art);
        ui::RacesScreen screen(*view, *art);
        screen.set_spies_handler([](std::uint8_t, std::uint8_t, std::uint8_t) { return true; });
        openmoo2::test::walk_held(screen);
        for (const ui::InputEvent& e : steps) {
            screen.handle(e);
        }
        ui::Surface surface;
        screen.draw(surface);
        speed_test::expect_draw_is_still(screen, surface);
        formats::Palette pal = surface.rgb_palette();
        if (swing) {
            // The capture's colour is one of the twelve steps.
            bool known = false;
            for (int k = 0; k < ui::kRacesPulseSteps; ++k) {
                ui::Surface step;
                formats::Vga6Palette six = step.palette();
                six[255] = ui::races_pulse(k);
                step.set_palette(six);
                known = known || step.rgb_palette().colors[255] == *swing;
            }
            CHECK(known);
            pal.colors[255] = *swing;
        }
        std::ifstream cap(content::from_utf8(capture_path), std::ios::binary);
        const std::vector<std::uint8_t> bytes{std::istreambuf_iterator<char>(cap), {}};
        auto png = formats::decode_png(bytes);
        REQUIRE(png);
        REQUIRE(png->width == 640);
        REQUIRE(png->height == 480);
        int equal = 0;
        int differ = 0;
        render::Point first{-1, -1};
        for (std::int32_t y = 0; y < 480; ++y) {
            for (std::int32_t x = 0; x < 640; ++x) {
                if (inside(ignore, {x, y})) {
                    continue;
                }
                const formats::Rgb c = pal.colors[surface.pixels().at({x, y})];
                const std::size_t at = (static_cast<std::size_t>(y) * 640 + static_cast<std::size_t>(x)) * 3;
                if (png->rgb[at] == c.r && png->rgb[at + 1] == c.g && png->rgb[at + 2] == c.b) {
                    ++equal;
                } else {
                    if (differ == 0) {
                        first = {x, y};
                    }
                    ++differ;
                }
            }
        }
        INFO(save_path << " vs " << capture_path << ": " << equal << " equal, " << differ << " differ (first at "
                       << first.x << "," << first.y << ")");
        CHECK(differ == 0);
        CHECK(equal > 200000);
        WARN(capture_path << ": " << equal << " pixels equal, " << differ << " differ");
        ++checked;
    }
    CHECK(checked > 0);
}
