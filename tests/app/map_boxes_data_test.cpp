// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Data-gated comparison of the galaxy map and the boxes over it with DOSBox captures of the original (issues #243 and
// #242; needs the player's own data and saves, owner's PC only; docs/re/galaxy-map.md "The boxes behind the panel
// values"). Runs when MOO2_LBX_DIR names the data folder and OPENMOO2_MAP_BOX_CASES a local text file:
//
//   case <save.GAM> <capture.png> [step]...
//
// Steps: `click:x,y`, `rclick:x,y`, `down:x,y` (the button stays down), `move:x,y`, `k:X` a key (a character, esc or
// f1..f10, alt+f1..), `tick:N`, `ignore:x,y,w,h` (the capture's mouse pointer), `until:N` after the last step (the
// capture shows an unknown phase of the animations: up to N ticks until the screen is equal). The whole screen is
// compared; the game runs in Classic without options. OPENMOO2_SCREEN_DUMP: diff_dump.hpp.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#include "../test_tmp.hpp"
#include "../ui/diff_dump.hpp"
#include "../ui/speed_fixture.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/formats/png.hpp"
#include "openmoo2/ui/help_window.hpp"
#include "openmoo2/ui/screen_stack.hpp"

using namespace openmoo2;
namespace fs = std::filesystem;

namespace {

std::vector<int> numbers(const std::string& text, std::size_t count) {
    std::stringstream in(text);
    std::vector<int> out;
    for (std::string part; std::getline(in, part, ',');) {
        out.push_back(std::stoi(part));
    }
    REQUIRE(out.size() == count);
    return out;
}

void run_step(ui::ScreenStack& stack, const std::string& step) {
    const std::string name = step.substr(0, step.find(':'));
    const std::string value = step.substr(step.find(':') + 1);
    ui::InputEvent e;
    if (name == "k") {
        e.type = ui::InputEvent::Type::key_down;
        e.alt = value.starts_with("alt+");
        const std::string key = e.alt ? value.substr(4) : value;
        const bool function = key.size() > 1 && key[0] == 'f';
        e.key = value == "esc" ? ui::Key::escape : (function ? ui::Key::function : ui::Key::character);
        e.character = value.size() > 1 ? '\0' : value.at(0);
        e.number = function ? static_cast<std::uint8_t>(std::stoi(key.substr(1))) : std::uint8_t{0};
        stack.handle(e);
        return;
    }
    if (name == "tick") {
        for (int n = std::stoi(value); n > 0; --n) {
            stack.tick();
        }
        return;
    }
    const auto at = numbers(value, 2);
    e.pos = {at[0], at[1]};
    e.button = name == "rclick" ? ui::MouseButton::right : ui::MouseButton::left;
    if (name == "move") {
        e.type = ui::InputEvent::Type::mouse_move;
        stack.handle(e);
        return;
    }
    REQUIRE((name == "click" || name == "rclick" || name == "down"));
    e.type = ui::InputEvent::Type::mouse_down;
    stack.handle(e);
    if (name != "down") {
        e.type = ui::InputEvent::Type::mouse_up;
        stack.handle(e);
    }
}

}  // namespace

TEST_CASE("map boxes: the screen equals DOSBox captures of the original (needs MOO2_LBX_DIR)",
          "[app][map-boxes][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    const std::string cases_file = content::environment_variable("OPENMOO2_MAP_BOX_CASES");
    if (dir.empty() || cases_file.empty()) {
        SKIP("MOO2_LBX_DIR or OPENMOO2_MAP_BOX_CASES is not set");
    }
    std::ifstream cases(content::from_utf8(cases_file));
    REQUIRE(cases);
    auto rules = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(rules.has_value());
    const auto shared_rules = std::make_shared<content::GameRules>(std::move(*rules));
    int checked = 0;
    const fs::path folder = test::unique_root("openmoo2-map-boxes");
    fs::create_directories(folder);
    for (std::string line; std::getline(cases, line);) {
        std::stringstream words(line);
        std::string word;
        words >> word;
        if (word.empty() || word[0] == '#') {
            continue;
        }
        REQUIRE(word == "case");
        app::Options options;
        options.data_dir = dir;
        std::string capture;
        words >> options.load >> capture;
        INFO(line);
        app::Session session;
        session.rules = shared_rules;
        session.game_mode = save::SidecarMode::classic;
        session.program_mode = save::SidecarMode::classic;
        session.save_dir = folder;  // F10 saves there
        auto map = app::open_galaxy_map(options, session);
        INFO((map ? std::string{} : map.error()));
        REQUIRE(map.has_value());
        ui::ScreenStack stack;
        stack.set_help_opener([&session](std::size_t record, ui::HelpLook look) {
            return ui::open_help_window(*session.assets, record, look);
        });
        stack.push(std::move(*map));
        ui::Surface surface;
        stack.draw(surface);
        speed_test::expect_stack_is_still(stack, surface);
        std::vector<render::Rect> ignore;
        int until = 0;
        while (words >> word) {
            if (word.starts_with("ignore:")) {
                const auto r = numbers(word.substr(7), 4);
                ignore.push_back({r[0], r[1], r[2], r[3]});
                continue;
            }
            if (word.starts_with("until:")) {
                until = std::stoi(word.substr(6));
                continue;
            }
            run_step(stack, word);
            stack.draw(surface);
            speed_test::expect_stack_is_still(stack, surface);
        }
        std::ifstream cap(content::from_utf8(capture), std::ios::binary);
        const std::vector<std::uint8_t> bytes{std::istreambuf_iterator<char>(cap), {}};
        auto png = formats::decode_png(bytes);
        REQUIRE(png);
        REQUIRE(png->width == 640);
        REQUIRE(png->height == 480);
        int differ = 0;
        render::Point first{-1, -1};
        int best = 640 * 480 + 1;
        ui::Surface nearest;
        const auto compare = [&] {  // gives up where an earlier phase was already better
            differ = 0;
            const formats::Palette pal = surface.rgb_palette();
            for (std::int32_t y = 0; y < 480; ++y) {
                for (std::int32_t x = 0; x < 640; ++x) {
                    const formats::Rgb c = pal.colors[surface.pixels().at({x, y})];
                    const std::size_t at = (static_cast<std::size_t>(y) * 640 + static_cast<std::size_t>(x)) * 3;
                    const bool same = png->rgb[at] == c.r && png->rgb[at + 1] == c.g && png->rgb[at + 2] == c.b;
                    const bool skip =
                        std::ranges::any_of(ignore, [&](const render::Rect& r) { return r.contains({x, y}); });
                    if (!same && !skip) {
                        if (differ == 0) {
                            first = {x, y};
                        }
                        if (++differ >= best) {
                            return;
                        }
                    }
                }
            }
            best = differ;
            nearest = surface;
        };
        compare();
        for (int left = until; left > 0 && differ != 0; --left) {
            stack.tick();
            stack.draw(surface);
            speed_test::expect_stack_is_still(stack, surface);
            compare();
        }
        const formats::Palette pal = nearest.rgb_palette();
        test::dump_screen_case(capture, nearest, pal, *png);
        INFO(best << " pixels differ, first at " << first.x << "," << first.y);
        CHECK(best == 0);
        ++checked;
    }
    CHECK(checked > 0);
}
