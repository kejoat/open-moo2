// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Data-gated comparison of the help boxes with DOSBox captures of the original (needs the player's own data and saves,
// owner's PC only; docs/re/help-areas.md "Verification"). Runs when MOO2_LBX_DIR names the data folder and
// OPENMOO2_HELP_CASES a local text file with lines
//
//   <save.GAM|main> <capture.png> [step]...
//
// The steps drive the real screens from the galaxy map (or the main menu): `click:x,y`, `right:x,y`, `move:x,y`, `k:X`
// a key (a character or esc), `tick:N`, `ignore:x,y,w,h`, `pal191:r,g,b` the colour the pulsing palette entry 191 had
// in the capture. The last step opens the help box; every pixel of the box is compared.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

#include "../ui/speed_fixture.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/game_menu.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/formats/png.hpp"
#include "openmoo2/ui/help_window.hpp"
#include "openmoo2/ui/leaders_screen.hpp"
#include "openmoo2/ui/screen_stack.hpp"

using namespace openmoo2;
namespace fs = std::filesystem;

namespace {

// A comma separated list of numbers.
std::vector<int> numbers(const std::string& text) {
    std::stringstream in(text);
    std::vector<int> out;
    for (std::string part; std::getline(in, part, ',');) {
        out.push_back(std::stoi(part));
    }
    return out;
}

// Plays one scripted step of a case into the screen stack.
void run_step(ui::ScreenStack& stack, const std::string& step) {
    const std::string value = step.substr(step.find(':') + 1);
    ui::InputEvent e;
    if (step.starts_with("k:")) {
        e.type = ui::InputEvent::Type::key_down;
        e.key = value == "esc" ? ui::Key::escape : value == "enter" ? ui::Key::enter : ui::Key::character;
        e.character = value[0];
        // Enter as somebody presses it who has seen the window (#1420).
        for (int n = 0; e.key == ui::Key::enter && n < ui::kMarkRestTicks; ++n) {
            stack.tick();
        }
        stack.handle(e);
    } else if (step.starts_with("tick:")) {
        for (int n = std::stoi(value); n > 0; --n) {
            stack.tick();
        }
    } else {
        const auto at = numbers(value);
        REQUIRE(at.size() == 2);
        e.button = step.starts_with("right:") ? ui::MouseButton::right : ui::MouseButton::left;
        e.pos = {at[0], at[1]};
        for (const auto type :
             {ui::InputEvent::Type::mouse_move, ui::InputEvent::Type::mouse_down, ui::InputEvent::Type::mouse_up}) {
            e.type = type;
            stack.handle(e);
            if (step.starts_with("move:")) {
                break;
            }
        }
    }
}

}  // namespace

TEST_CASE("help boxes: they equal DOSBox captures of the original (needs MOO2_LBX_DIR)", "[app][help][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    const std::string cases_file = content::environment_variable("OPENMOO2_HELP_CASES");
    if (dir.empty() || cases_file.empty()) {
        SKIP("MOO2_LBX_DIR or OPENMOO2_HELP_CASES is not set");
    }
    const std::string dump = content::environment_variable("OPENMOO2_HELP_DUMP");  // folder for the own pictures
    std::ifstream cases(content::from_utf8(cases_file));
    REQUIRE(cases);
    auto rules = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(rules.has_value());
    const auto shared_rules = std::make_shared<content::GameRules>(std::move(*rules));
    int checked = 0;
    for (std::string line; std::getline(cases, line);) {
        std::stringstream words(line);
        std::string start;
        std::string capture;
        words >> start >> capture;
        if (start.empty() || start[0] == '#') {
            continue;
        }
        INFO(line);
        app::Options options;
        options.data_dir = dir;
        app::Session session;
        session.rules = shared_rules;
        session.game_mode = save::SidecarMode::classic;
        session.program_mode = save::SidecarMode::classic;
        app::GameMenuHost menu_host;
        session.game_menu = [&]() -> ui::Transition {
            auto menu = app::open_game_menu(options, session, menu_host);
            return menu ? ui::Transition::push(std::move(*menu)) : ui::Transition::stay();
        };
        ui::ScreenStack stack;
        if (start == "main") {
            auto menu = app::open_main_menu(options, session);
            REQUIRE(menu.has_value());
            stack.push(std::move(*menu));
        } else {
            options.load = start;
            auto map = app::open_galaxy_map(options, session);
            INFO((map ? std::string{} : map.error()));
            REQUIRE(map.has_value());
            stack.push(std::move(*map));
        }
        stack.set_fade_speed(0);
        stack.set_help_opener([&session](std::size_t record, ui::HelpLook look) {
            return ui::open_help_window(*session.assets, record, look);
        });
        std::vector<render::Rect> ignore;
        std::optional<formats::Rgb> pulse;
        for (std::string word; words >> word;) {
            if (word.starts_with("ignore:")) {
                const auto r = numbers(word.substr(7));
                REQUIRE(r.size() == 4);
                ignore.push_back({r[0], r[1], r[2], r[3]});
            } else if (word.starts_with("pal191:")) {
                const auto c = numbers(word.substr(7));
                REQUIRE(c.size() == 3);
                pulse = formats::Rgb{static_cast<std::uint8_t>(c[0]), static_cast<std::uint8_t>(c[1]),
                                     static_cast<std::uint8_t>(c[2])};
            } else {
                run_step(stack, word);
                if (auto* leaders = dynamic_cast<ui::LeadersScreen*>(stack.top())) {
                    leaders->end_first_pass();  // no pass of the screen loop runs here
                }
            }
        }
        ui::Surface surface;
        stack.draw(surface);
        speed_test::expect_stack_is_still(stack, surface);
        formats::Palette pal = surface.rgb_palette();
        if (pulse) {
            pal.colors[191] = *pulse;
        }
        std::vector<std::uint8_t> own;
        for (std::int32_t y = 0; y < 480; ++y) {
            for (std::int32_t x = 0; x < 640; ++x) {
                const formats::Rgb c = pal.colors[surface.pixels().at({x, y})];
                own.insert(own.end(), {c.r, c.g, c.b});
            }
        }
        if (!dump.empty()) {
            const std::vector<std::uint8_t> out = formats::encode_png_rgb(640, 480, own);
            std::ofstream(content::from_utf8(dump) / fs::path(content::from_utf8(capture)).filename(), std::ios::binary)
                .write(reinterpret_cast<const char*>(out.data()), static_cast<std::streamsize>(out.size()));
        }
        ++checked;
        const auto* window = dynamic_cast<const ui::HelpWindow*>(stack.top());
        CHECK(window != nullptr);
        if (window == nullptr) {
            continue;
        }
        std::ifstream cap(content::from_utf8(capture), std::ios::binary);
        const std::vector<std::uint8_t> bytes{std::istreambuf_iterator<char>(cap), {}};
        auto png = formats::decode_png(bytes);
        REQUIRE(png);
        REQUIRE(png->width == 640);
        REQUIRE(png->height == 480);
        const render::Rect box = window->box();
        int differ = 0;
        render::Point first{-1, -1};
        for (std::int32_t y = box.y; y < box.y + box.h; ++y) {
            for (std::int32_t x = box.x; x < box.x + box.w; ++x) {
                const std::size_t at = (static_cast<std::size_t>(y) * 640 + static_cast<std::size_t>(x)) * 3;
                if (!std::equal(&own[at], &own[at] + 3, &png->rgb[at]) &&
                    std::ranges::none_of(ignore, [&](const render::Rect& r) { return r.contains({x, y}); })) {
                    first = differ++ == 0 ? render::Point{x, y} : first;
                }
            }
        }
        INFO("box " << box.x << "," << box.y << " " << box.w << "x" << box.h << " first " << first.x << "," << first.y);
        CHECK(differ == 0);
    }
    CHECK(checked > 0);
}
