// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Data-gated comparison of the game menu and the load list of the main menu with DOSBox captures of the original
// (needs the player's own data and saves, owner's PC only; docs/re/game-menu.md "Verification"). Runs when
// MOO2_LBX_DIR names the data folder and OPENMOO2_GAME_MENU_CASES a local text file with these lines:
//
//   game <save.GAM>                               the running game behind the menu
//   slot <n> <save.GAM> <Y> <M> <D> <h> <m> [name] what the save folder holds from here on ("_" in the name = space)
//   clear <n>                                     the slot is empty again
//   case <capture.png> [step]...
//
// Steps: `main` the load list of the main menu; `last:N` the slot used last; `music:N` `effects:N` volumes (percent);
// `toggle:N` an option; `k:X` a key (a character, or esc enter back del left right); `click:x,y`, `down:x,y` (the
// button stays down); `tick:N`; `region:x,y,w,h` what is compared (default: the menu's panel, with `main` the whole
// screen); `ignore:x,y,w,h` (the capture's mouse pointer).
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <sstream>
#include <string>
#include <vector>

#include "../test_tmp.hpp"
#include "../ui/speed_fixture.hpp"
#include "openmoo2/app/game_menu.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/formats/png.hpp"
#include "openmoo2/save/save.hpp"
#include "openmoo2/ui/screen_stack.hpp"

using namespace openmoo2;
namespace fs = std::filesystem;

namespace {

// Parses numbers and rectangles of the case file.
std::vector<int> numbers(const std::string& text) {
    std::stringstream in(text);
    std::vector<int> out;
    for (std::string part; std::getline(in, part, ',');) {
        out.push_back(std::stoi(part));
    }
    return out;
}
render::Rect rect(const std::string& text) {
    const auto v = numbers(text);
    REQUIRE(v.size() == 4);
    return {v[0], v[1], v[2], v[3]};
}

// Input events for the screen under test.
ui::InputEvent key(const std::string& name) {
    ui::InputEvent e;
    e.type = ui::InputEvent::Type::key_down;
    const std::pair<std::string_view, ui::Key> names[] = {{"esc", ui::Key::escape},     {"enter", ui::Key::enter},
                                                          {"back", ui::Key::backspace}, {"del", ui::Key::del},
                                                          {"left", ui::Key::left},      {"right", ui::Key::right}};
    for (const auto& [n, k] : names) {
        if (n == name) {
            e.key = k;
            return e;
        }
    }
    REQUIRE(name.size() == 1);
    e.key = ui::Key::character;
    e.shift = name[0] >= 'A' && name[0] <= 'Z';
    e.character = e.shift ? static_cast<char>(name[0] - 'A' + 'a') : name[0];
    return e;
}

// Writes one save slot as a case line describes it.
void write_slot(const fs::path& dir, std::stringstream& words) {
    int n = 0;
    std::string from;
    std::tm when{};
    std::string name;
    words >> n >> from >> when.tm_year >> when.tm_mon >> when.tm_mday >> when.tm_hour >> when.tm_min >> name;
    when.tm_year -= 1900;
    when.tm_mon -= 1;
    when.tm_isdst = -1;
    const fs::path to = dir / ("SAVE" + std::to_string(n) + ".GAM");
    if (name.empty()) {
        fs::copy_file(content::from_utf8(from), to, fs::copy_options::overwrite_existing);
    } else {
        auto save = save::read_save_file(content::from_utf8(from));
        REQUIRE(save);
        for (char& c : name) {
            c = c == '_' ? ' ' : c;
        }
        save->header.description = name;
        REQUIRE(save::write_original_save_file(to, *save).has_value());
    }
    const auto age = std::chrono::system_clock::now() - std::chrono::system_clock::from_time_t(std::mktime(&when));
    fs::last_write_time(to, fs::file_time_type::clock::now() - std::chrono::duration_cast<fs::file_time_type::duration>(
                                                                   age - std::chrono::seconds{20}));
}

}  // namespace

TEST_CASE("game menu: the pages equal DOSBox captures of the original (needs MOO2_LBX_DIR)", "[app][game-menu][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    const std::string cases_file = content::environment_variable("OPENMOO2_GAME_MENU_CASES");
    if (dir.empty() || cases_file.empty()) {
        SKIP("MOO2_LBX_DIR or OPENMOO2_GAME_MENU_CASES is not set");
    }
    const std::string dump = content::environment_variable("OPENMOO2_GAME_MENU_DUMP");  // folder for the own pictures
    std::ifstream cases(content::from_utf8(cases_file));
    REQUIRE(cases);
    const fs::path saves = test::unique_root("openmoo2-game-menu-data");
    fs::remove_all(saves);
    fs::create_directories(saves);
    auto rules = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(rules.has_value());
    const auto shared_rules = std::make_shared<content::GameRules>(std::move(*rules));
    std::string game;
    int checked = 0;
    for (std::string line; std::getline(cases, line);) {
        std::stringstream words(line);
        std::string word;
        words >> word;
        if (word.empty() || word[0] == '#') {
            continue;
        }
        if (word == "game") {
            words >> game;
            continue;
        }
        if (word == "slot") {
            write_slot(saves, words);
            continue;
        }
        if (word == "clear") {
            words >> word;
            fs::remove(saves / ("SAVE" + word + ".GAM"));
            continue;
        }
        REQUIRE(word == "case");
        std::string capture;
        words >> capture;
        INFO(line);
        app::Options options;
        options.data_dir = dir;
        options.load = game;
        app::Session session;
        session.rules = shared_rules;
        session.game_mode = save::SidecarMode::classic;
        session.program_mode = save::SidecarMode::classic;
        session.save_dir = saves;
        auto map = app::open_galaxy_map(options, session);
        REQUIRE(map.has_value());
        bool main = false;
        render::Rect region{144, 25, 279, 378};
        std::vector<render::Rect> ignore;
        std::pair<int, int> volumes{100, 100};
        std::vector<std::string> steps;
        while (words >> word) {
            const std::string value = word.substr(word.find(':') + 1);
            if (word == "main") {
                main = true;
                region = {0, 0, 640, 480};
            } else if (word.starts_with("last:")) {
                session.options.last_slot = std::stoi(value);
            } else if (word.starts_with("toggle:")) {
                bool& option = session.options.*(kGameOptionFields[std::stoul(value)].field);
                option = !option;
            } else if (word.starts_with("music:")) {
                volumes.first = std::stoi(value);
            } else if (word.starts_with("effects:")) {
                volumes.second = std::stoi(value);
            } else if (word.starts_with("region:")) {
                region = rect(value);
            } else if (word.starts_with("ignore:")) {
                ignore.push_back(rect(value));
            } else {
                steps.push_back(word);
            }
        }
        ui::ScreenStack stack;
        stack.push(std::move(*map));
        app::GameMenuHost host;
        host.volumes = [volumes] { return volumes; };
        auto menu = main ? app::open_load_list(options, session) : app::open_game_menu(options, session, host);
        INFO((menu ? std::string{} : menu.error()));
        REQUIRE(menu.has_value());
        stack.push(std::move(*menu));
        for (int n = 0; n < 14; ++n) {
            stack.tick();  // the panel has come out
        }
        for (const std::string& step : steps) {
            const std::string value = step.substr(step.find(':') + 1);
            if (step.starts_with("k:")) {
                stack.handle(key(value));
            } else if (step.starts_with("tick:")) {
                for (int n = std::stoi(value); n > 0; --n) {
                    stack.tick();
                }
            } else {
                const auto at = numbers(value);
                REQUIRE(at.size() == 2);
                ui::InputEvent e;
                e.button = ui::MouseButton::left;
                e.pos = {at[0], at[1]};
                e.type = ui::InputEvent::Type::mouse_down;
                stack.handle(e);
                if (step.starts_with("click:")) {
                    e.type = ui::InputEvent::Type::mouse_up;
                    stack.handle(e);
                }
            }
        }
        ui::Surface surface;
        stack.draw(surface);
        speed_test::expect_stack_is_still(stack, surface);
        const formats::Palette pal = surface.rgb_palette();
        std::ifstream cap(content::from_utf8(capture), std::ios::binary);
        const std::vector<std::uint8_t> bytes{std::istreambuf_iterator<char>(cap), {}};
        auto png = formats::decode_png(bytes);
        REQUIRE(png);
        REQUIRE(png->width == 640);
        REQUIRE(png->height == 480);
        int differ = 0;
        render::Point first{-1, -1};
        render::Point last{-1, -1};
        std::vector<std::uint8_t> own;
        for (std::int32_t y = 0; y < 480; ++y) {
            for (std::int32_t x = 0; x < 640; ++x) {
                const formats::Rgb c = pal.colors[surface.pixels().at({x, y})];
                own.insert(own.end(), {c.r, c.g, c.b});
                const bool skip = !region.contains({x, y}) || std::ranges::any_of(ignore, [&](const render::Rect& r) {
                    return r.contains({x, y});
                });
                const std::size_t at = (static_cast<std::size_t>(y) * 640 + static_cast<std::size_t>(x)) * 3;
                if (!skip && (png->rgb[at] != c.r || png->rgb[at + 1] != c.g || png->rgb[at + 2] != c.b)) {
                    first = differ == 0 ? render::Point{x, y} : first;
                    last = {x, y};
                    ++differ;
                }
            }
        }
        if (!dump.empty()) {
            const std::vector<std::uint8_t> out = formats::encode_png_rgb(640, 480, own);
            std::ofstream(content::from_utf8(dump) / fs::path(content::from_utf8(capture)).filename(), std::ios::binary)
                .write(reinterpret_cast<const char*>(out.data()), static_cast<std::streamsize>(out.size()));
        }
        INFO("first " << first.x << "," << first.y << " last " << last.x << "," << last.y);
        CHECK(differ == 0);
        ++checked;
    }
    CHECK(checked > 0);
    fs::remove_all(saves);
}
