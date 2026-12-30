// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The options panel and the switches' overlays of the tactical screen against DOSBox captures of the original (issue
// #252, docs/re/tactical-combat-screen.md "Options panel"; needs the player's data, owner's PC only). Runs when
// MOO2_LBX_DIR names the data and OPENMOO2_OPTIONS_CASES a local text file, one case per line:
//
//   <state.txt> <capture.png> <panel open|closed> <switches: five digits, 1 = on, in the order missile warning, fast
//   animations, legal moves, shield arcs, grid> [ignore=x,y,w,h]...
//   <state.txt> <capture.png> held [whole] [lights] [click=x,y]... held=x,y [ignore=x,y,w,h]...
//
// held: the clicks of the player, then the left mouse button is held at a place; whole: the panel's texts are compared
// too; lights: the picture of the warning box's running lights is searched. The state is the battle at the moment of
// the capture (tactical_frames.py --as-is); the screen gets there by its own clicks: open the panel, flip the lamps
// that differ from the battle's start, close it again when asked.
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#include "diff_dump.hpp"
#include "held_walk.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/formats/png.hpp"
#include "openmoo2/sim/tactical.hpp"
#include "openmoo2/ui/screen_stack.hpp"
#include "openmoo2/ui/tactical_options.hpp"
#include "openmoo2/ui/tactical_panel.hpp"
#include "openmoo2/ui/tactical_screen.hpp"

using namespace openmoo2;

namespace {

// The whole file, and a left click on the screen.
std::string read_all(const std::string& path) {
    std::ifstream f(content::from_utf8(path), std::ios::binary);
    return std::string{std::istreambuf_iterator<char>(f), {}};
}

// Ship name, systems title, tab row, weapon list, portrait, systems list and the radar of the bottom panel.
const std::vector<render::Rect> kTextWindows{{15, 360, 88, 16},   {401, 360, 89, 16}, {100, 360, 180, 20},
                                             {114, 378, 150, 89}, {10, 375, 96, 80},  {401, 379, 88, 89},
                                             {498, 355, 130, 115}};

void click(ui::TacticalScreen& screen, render::Point at) {
    ui::InputEvent e;
    e.type = ui::InputEvent::Type::mouse_down;
    e.pos = at;
    e.button = ui::MouseButton::left;
    screen.handle(e);
}

}  // namespace

TEST_CASE("tactical options: the panel and the overlays equal DOSBox captures of the original (needs MOO2_LBX_DIR)",
          "[ui][tactical][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    const std::string cases_file = content::environment_variable("OPENMOO2_OPTIONS_CASES");
    if (dir.empty() || cases_file.empty()) {
        SKIP("MOO2_LBX_DIR or OPENMOO2_OPTIONS_CASES is not set");
    }
    std::ifstream cases(content::from_utf8(cases_file));
    REQUIRE(cases);
    content::DataFiles files{content::from_utf8(dir)};
    ui::Assets assets(files);
    const auto rule_file =
        content::load_rule_set(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules", content::kClassicRuleSet);
    REQUIRE(rule_file.has_value());
    const auto combat = sim::CombatRules::from_rule_file(*rule_file);
    const auto tactical = sim::TacticalRules::from_rule_file(*rule_file);
    REQUIRE(combat.has_value());
    REQUIRE(tactical.has_value());
    auto panel_art = ui::load_tactical_panel_art(assets);
    REQUIRE(panel_art);
    std::string line;
    int checked = 0;
    while (std::getline(cases, line)) {
        if (line.empty() || line[0] == '#') {
            continue;
        }
        std::stringstream words(line);
        std::string state_path, capture_path, open, bits;
        words >> state_path >> capture_path >> open;
        const bool holding = open == "held";
        if (!holding) {
            words >> bits;
            REQUIRE(bits.size() == 5);
        }
        std::vector<render::Rect> ignore = kTextWindows;
        std::vector<render::Point> clicks;
        render::Point held{-1, -1};
        std::string word;
        bool lights = false;
        while (words >> word) {
            if (word == "lights") {
                lights = true;
                continue;
            }
            if (word == "whole") {
                ignore.clear();
                continue;
            }
            const std::string key = word.substr(0, word.find('=') + 1);
            REQUIRE((key == "ignore=" || (holding && (key == "click=" || key == "held="))));
            std::stringstream numbers(word.substr(key.size()));
            std::string part;
            std::vector<int> v;
            while (std::getline(numbers, part, ',')) {
                v.push_back(std::stoi(part));
            }
            if (key != "ignore=") {
                REQUIRE(v.size() == 2);
                key == "held=" ? void(held = {v[0], v[1]}) : clicks.push_back({v[0], v[1]});
                continue;
            }
            REQUIRE(v.size() == 4);
            ignore.push_back({v[0], v[1], v[2], v[3]});
        }
        auto file = sim::parse_tactical_state(read_all(state_path));
        INFO(state_path << ": " << (file ? std::string{} : file.error()));
        REQUIRE(file);
        auto run = std::make_unique<ui::TacticalRun>();
        run->state = file->state;
        run->pictures = file->pictures;
        run->combat = &*combat;
        run->rules = &*tactical;
        run->panel = *panel_art;
        run->animations = false;
        run->box_lights_weapons = true;  // as the original (#615)
        auto setup = ui::tactical_setup_from_state(run->state, ui::tactical_human_side(run->state));
        auto map_art = ui::load_tactical_art(assets, setup);
        REQUIRE(map_art);
        auto opened = std::make_unique<ui::TacticalScreen>(std::move(setup), *map_art, std::move(run));
        ui::TacticalScreen& screen = *opened;
        ui::ScreenStack stack;
        stack.set_fade_speed(0);
        stack.push(std::move(opened));
        for (int k = 0; k < 5000 && !screen.waiting() && !screen.ended(); ++k) {
            screen.tick();
        }
        REQUIRE(screen.waiting());
        if (holding) {
            CHECK(test::walk_held(screen) >= 9);  // seven buttons, two tabs
            using Type = ui::InputEvent::Type;
            const auto mouse = [&stack](Type type, render::Point at) {
                ui::InputEvent e;
                e.type = type;
                e.pos = at;
                e.button = ui::MouseButton::left;
                stack.handle(e);
                for (int k = 0; k < 40; ++k) {
                    stack.tick();
                }
            };
            for (const render::Point& at : clicks) {
                mouse(Type::mouse_down, at);
                mouse(Type::mouse_up, at);
            }
            mouse(Type::mouse_down, held);
        } else {
            const render::ClipRect& button =
                ui::kTacticalButtons[static_cast<std::size_t>(ui::TacticalButton::options)].hit;
            click(screen, {(button.x1 + button.x2) / 2, (button.y1 + button.y2) / 2});
            for (int k = 0; k < 40; ++k) {
                screen.tick();
            }
            REQUIRE(screen.options().is_open());
            for (std::size_t k = 0; k < ui::kTacticalSwitchCount; ++k) {
                const auto which = static_cast<ui::TacticalSwitch>(k);
                if (screen.options().switches[which] != (bits[k] == '1')) {
                    const auto& rows = ui::kLampZoneY[k];
                    click(screen, {ui::kLampZoneX1 + 10, (rows[0] + rows[1]) / 2});
                }
            }
            if (open == "closed") {
                click(screen, ui::kOptionsInfoAt);
                for (int k = 0; k < 40; ++k) {
                    screen.tick();
                }
                REQUIRE_FALSE(screen.options().shown());
            }
        }
        const std::string bytes = read_all(capture_path);
        auto png = formats::decode_png(std::vector<std::uint8_t>(bytes.begin(), bytes.end()));
        REQUIRE(png);
        screen.set_remake_input(false);  // the original's picture is Classic's: the Remake has no black edge (#2616)
        int equal = 0, differ = 0;
        std::ostringstream where;
        std::map<int, int> rows_hit;
        for (int pass = 0; pass < (lights ? 200 : 1) && (pass == 0 || differ > 0); ++pass) {
            if (pass > 0) {
                stack.tick();
            }
            equal = differ = 0;
            where.str({});
            rows_hit.clear();
            ui::Surface surface;
            stack.draw(surface);
            const formats::Palette pal = surface.rgb_palette();
            for (std::int32_t y = 0; y < 480; ++y) {
                for (std::int32_t x = 0; x < 640; ++x) {
                    bool skip = false;
                    for (const render::Rect& r : ignore) {
                        skip = skip || r.contains({x, y});
                    }
                    if (skip) {
                        continue;
                    }
                    const formats::Rgb c = pal.colors[surface.pixels().at({x, y})];
                    const std::size_t at = (static_cast<std::size_t>(y) * 640 + static_cast<std::size_t>(x)) * 3;
                    if (png->rgb[at] == c.r && png->rgb[at + 1] == c.g && png->rgb[at + 2] == c.b) {
                        ++equal;
                    } else {
                        if (differ < 10) {
                            where << " (" << x << ',' << y << ") got " << int(c.r) << ',' << int(c.g) << ',' << int(c.b)
                                  << " want " << int(png->rgb[at]) << ',' << int(png->rgb[at + 1]) << ','
                                  << int(png->rgb[at + 2]) << ';';
                        }
                        ++rows_hit[y / 20];
                        ++differ;
                    }
                }
            }
            test::dump_screen_case(capture_path, surface, pal, *png);
        }
        for (const auto& [band, n] : rows_hit) {
            where << " rows" << band * 20 << ":" << n;
        }
        INFO(capture_path << ": " << equal << " equal, " << differ << " differ" << where.str());
        CHECK(differ == 0);
        CHECK(equal > 20000);
        WARN(capture_path << ": " << equal << " pixels equal, " << differ << " differ" << where.str());
        ++checked;
    }
    CHECK(checked > 0);
}
