// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Data-gated comparison of the fleets screen with DOSBox captures of the original (needs the player's own data and
// saves, owner's PC only; docs/re/fleets-screen.md "Verification"). Runs when MOO2_LBX_DIR names the data folder and
// OPENMOO2_FLEETS_CASES a local text file with one case per line:
//
//   <save.GAM> <capture.png> [tick=N] [click=x,y] [hover=x,y] [ignore=x,y,w,h]...
//
// The steps replay in order on a fresh screen: `tick=N` runs N screen ticks (the blinking icon of the map shows frame
// N mod 11), `click=` a left click, `hover=` moves the pointer. Every pixel of the
// 640x480 screen is compared with the capture except the `ignore` rectangles (the mouse pointer of the capture, for
// instance).
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <sstream>
#include <string>
#include <vector>

#include "held_walk.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/formats/png.hpp"
#include "openmoo2/save/fleets.hpp"
#include "openmoo2/save/game_state.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/sim/fleet_details.hpp"
#include "openmoo2/ui/fleets_screen.hpp"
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

// Parses "x,y".
render::Point parse_point(const std::string& text) {
    const auto comma = text.find(',');
    return {std::stoi(text.substr(0, comma)), std::stoi(text.substr(comma + 1))};
}

}  // namespace

TEST_CASE("fleets screen: the screen equals DOSBox captures of the original (needs MOO2_LBX_DIR)",
          "[ui][fleets][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    const std::string cases_file = content::environment_variable("OPENMOO2_FLEETS_CASES");
    if (dir.empty() || cases_file.empty()) {
        SKIP("MOO2_LBX_DIR or OPENMOO2_FLEETS_CASES is not set");
    }
    std::ifstream cases(content::from_utf8(cases_file));
    REQUIRE(cases);
    content::DataFiles files{content::from_utf8(dir)};
    ui::Assets assets(files);
    const auto file =
        content::load_rule_set(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules", content::kClassicRuleSet);
    REQUIRE(file.has_value());
    const auto rules = sim::TurnRules::from_rule_file(*file);
    REQUIRE(rules.has_value());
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
        std::vector<ui::InputEvent> steps;
        int ticks = 0;
        std::string word;
        while (words >> word) {
            ui::InputEvent e;
            if (word.rfind("tick=", 0) == 0) {
                ticks += std::stoi(word.substr(5));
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
        auto view = save::to_fleets_view(*save, block->current_player, save_path, {});
        REQUIRE(view);
        auto state = save::to_turn_state(*save, save_path);
        REQUIRE(state);
        sim::fill_fleet_details(*view, *state, *rules);  // the data panel and the damage bars
        auto art = ui::load_fleets_art(assets, *view);
        REQUIRE(art);
        if (checked == 0) {  // the same picture after the same seconds at every picture rate (#277)
            speed_test::check_same_at_every_picture_rate(
                [&] { return std::make_unique<ui::FleetsScreen>(*view, *art); });
        }
        ui::FleetsScreen screen(*view, *art);
        openmoo2::test::walk_held(screen);
        for (const ui::InputEvent& e : steps) {
            screen.handle(e);
        }
        for (int t = 0; t < ticks; ++t) {
            screen.tick();
        }
        ui::Surface surface;
        screen.draw(surface);
        speed_test::expect_draw_is_still(screen, surface);
        const formats::Palette pal = surface.rgb_palette();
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
        CHECK(equal > 150000);  // the ignore rectangles must not hide most of the screen
        WARN(capture_path << ": " << equal << " pixels equal, " << differ << " differ");
        ++checked;
    }
    CHECK(checked > 0);
}
