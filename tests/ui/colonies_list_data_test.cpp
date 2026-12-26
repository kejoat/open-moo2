// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Data-gated comparison of the colonies list with DOSBox captures of the original (needs the player's own data and
// saves, owner's PC only; docs/re/colonies-list.md "Verification"). Runs when MOO2_LBX_DIR names the data folder and
// OPENMOO2_COLONIES_CASES a local text file with one case per line:
//
//   <save.GAM> <capture.png> [keys=<chars>] [click=x,y] [hover=x,y] [right=x,y] [ticks=n]
//       [ignore=x,y,w,h]...
//
// `keys` are replayed on a fresh list: n p f i s r b choose the sort order, '<' scrolls up one row, '>' down one;
// `click` presses the left button there without a release (a `hover` after it drags the scroll bar), `hover` moves the
// pointer, both replayed in their order after the keys; `right` clicks there with the right button (the planet
// summary), `ticks` lets the time run (the moving star of the small map). Every pixel of the 640x480 screen is compared
// with the capture except the `ignore` rectangles (the mouse pointer of the capture, for instance).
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
#include "openmoo2/save/colonies_list.hpp"
#include "openmoo2/save/game_state.hpp"
#include "openmoo2/ui/colonies_list_screen.hpp"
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
render::Point point_of(const std::string& text) {
    return {std::stoi(text.substr(0, text.find(','))), std::stoi(text.substr(text.find(',') + 1))};
}

// The classic rules from data/rules.
sim::EconomyRules classic_rules() {
    const auto file =
        content::load_rule_set(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules", content::kClassicRuleSet);
    REQUIRE(file.has_value());
    const auto rules = sim::EconomyRules::from_rule_file(*file);
    REQUIRE(rules.has_value());
    return *rules;
}

}  // namespace

TEST_CASE("colonies list: the screen equals DOSBox captures of the original (needs MOO2_LBX_DIR)",
          "[ui][colonies][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    const std::string cases_file = content::environment_variable("OPENMOO2_COLONIES_CASES");
    if (dir.empty() || cases_file.empty()) {
        SKIP("MOO2_LBX_DIR or OPENMOO2_COLONIES_CASES is not set");
    }
    std::ifstream cases(content::from_utf8(cases_file));
    REQUIRE(cases);
    content::DataFiles files{content::from_utf8(dir)};
    ui::Assets assets(files);
    const sim::EconomyRules rules = classic_rules();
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
        std::string keys;
        std::vector<ui::InputEvent> steps;
        std::optional<render::Point> right;
        int ticks = 0;
        std::string word;
        while (words >> word) {
            if (word.rfind("keys=", 0) == 0) {
                keys = word.substr(5);
            } else if (word.rfind("hover=", 0) == 0) {
                steps.push_back({.type = ui::InputEvent::Type::mouse_move, .pos = point_of(word.substr(6))});
            } else if (word.rfind("click=", 0) == 0) {
                steps.push_back({.type = ui::InputEvent::Type::mouse_move, .pos = point_of(word.substr(6))});
                steps.push_back({.type = ui::InputEvent::Type::mouse_down, .pos = point_of(word.substr(6))});
            } else if (word.rfind("right=", 0) == 0) {
                right = point_of(word.substr(6));
            } else if (word.rfind("ticks=", 0) == 0) {
                ticks = std::stoi(word.substr(6));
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
        auto view = save::to_colonies_list_view(*save, block->current_player, rules, save_path, {});
        REQUIRE(view);
        auto art = ui::load_colonies_list_art(assets, *view);
        REQUIRE(art);
        if (checked == 0) {
            speed_test::check_same_at_every_picture_rate(
                [&] { return std::make_unique<ui::ColoniesListScreen>(*view, *art, nullptr); });
        }
        ui::ColoniesListScreen screen(*view, *art, nullptr);
        openmoo2::test::walk_held(screen);
        screen.set_hidden_features(right.has_value());
        for (const char c : keys) {
            ui::InputEvent e;
            e.type = ui::InputEvent::Type::key_down;
            if (c == '<' || c == '>') {
                e.key = c == '<' ? ui::Key::up : ui::Key::down;
            } else {
                e.key = ui::Key::character;
                e.character = c;
            }
            screen.handle(e);
        }
        for (const ui::InputEvent& step : steps) {
            screen.handle(step);
        }
        if (right) {
            ui::InputEvent e;
            e.type = ui::InputEvent::Type::mouse_down;
            e.button = ui::MouseButton::right;
            e.pos = *right;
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
        CHECK(equal > 250000);
        WARN(capture_path << ": " << equal << " pixels equal, " << differ << " differ");
        ++checked;
    }
    CHECK(checked > 0);
}
