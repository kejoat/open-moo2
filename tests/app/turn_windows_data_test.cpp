// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Data-gated comparison of the windows after a turn (issue #257, docs/re/turn-reports.md section 1) with DOSBox
// captures of the original: the scene of a finished research field, the advisor dialog, the arrival report with its
// find, the messages of other empires. Owner's PC only (the player's own data and saves). Runs when MOO2_LBX_DIR names
// the data folder and OPENMOO2_TURN_WINDOW_CASES a local text file with one case per line:
//
//   <screen> <save.GAM> <capture.png> [clicks=x,y;x,y...] [hover=x,y | hold=x,y [drag=x,y]] [wait=<ticks>] [still]
//   [settle] [only=x,y,w,h] [tolerance=n] [ticks=<n>] [ignore=x,y,w,h]...
//
// The save is one whose reports are not through; the clicks lead from the first window to the one of the capture
// (`screen` = its name), `wait` ticks of 1/60 s before each of them; `still` = the GAME menu's animations are off.
// `hold` = the left mouse button is held down there in the capture (a pressed button, docs/re/input-fields.md).
// `tolerance` = colours of a pixel count as equal when no channel differs by more than n (the original keeps palette
// entries of the dialogs before, the remake maps to the nearest colour it has), `only` = compare nothing but this
// rectangle (the box of a window over a map that is not known exactly), `ticks` = compare at most that many ticks (a
// battle is slow to draw). Neither the picture of an animation nor the
// wording of a message is known from a capture, so every tick and every wording is tried: one must equal the capture in
// every pixel except the `ignore` rectangles.
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <limits>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include "../ui/diff_dump.hpp"
#include "../ui/speed_fixture.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/formats/png.hpp"
#include "openmoo2/ui/galaxy_map.hpp"
#include "openmoo2/ui/screen_stack.hpp"

using namespace openmoo2;

namespace {

// A comma separated list of numbers.
std::vector<int> numbers(const std::string& text) {
    std::vector<int> out;
    std::stringstream in(text);
    std::string part;
    while (std::getline(in, part, ',')) {
        out.push_back(std::stoi(part));
    }
    return out;
}

// Reads a capture PNG.
formats::RgbImage read_capture(const std::string& path) {
    std::ifstream in(content::from_utf8(path), std::ios::binary);
    const std::vector<std::uint8_t> bytes{std::istreambuf_iterator<char>(in), {}};
    auto png = formats::decode_png(bytes);
    INFO(path);
    REQUIRE(png);
    REQUIRE(png->width == 640);
    REQUIRE(png->height == 480);
    return std::move(*png);
}

// Counts the pixels that differ from the capture and says where.
int differing(const ui::Surface& surface, const formats::RgbImage& capture, const std::vector<render::Rect>& ignore,
              const std::optional<render::Rect>& only, int tolerance, int stop_at, std::string& where) {
    int count = 0;
    where.clear();
    const formats::Palette pal = surface.rgb_palette();
    for (std::int32_t y = 0; y < 480 && count < stop_at; ++y) {
        for (std::int32_t x = 0; x < 640; ++x) {
            const formats::Rgb c = pal.colors[surface.pixels().at({x, y})];
            const std::size_t at = (static_cast<std::size_t>(y) * 640 + static_cast<std::size_t>(x)) * 3;
            if (std::abs(capture.rgb[at] - c.r) <= tolerance && std::abs(capture.rgb[at + 1] - c.g) <= tolerance &&
                std::abs(capture.rgb[at + 2] - c.b) <= tolerance) {
                continue;
            }
            bool skip = only && !only->contains({x, y});
            for (const render::Rect& r : ignore) {
                skip = skip || r.contains({x, y});
            }
            if (!skip && count++ < 8) {
                where += " " + std::to_string(x) + "," + std::to_string(y);
            }
        }
    }
    return count;
}

// Clicks at a canvas position.
void click(ui::ScreenStack& stack, std::int32_t x, std::int32_t y) {
    ui::InputEvent e;
    e.button = ui::MouseButton::left;
    e.pos = {x, y};
    for (const auto type :
         {ui::InputEvent::Type::mouse_move, ui::InputEvent::Type::mouse_down, ui::InputEvent::Type::mouse_up}) {
        e.type = type;
        stack.handle(e);
    }
}

// A turn runs in its own thread while the map stays on top: give it real time before the next click, however busy the
// machine is. Most clicks run no turn, so the wait ends when nothing has happened for a moment.
void wait_for_turn(ui::ScreenStack& stack) {
    const std::string_view before = stack.empty() ? std::string_view{} : stack.top()->name();
    for (int ms = 0; before == "galaxy-map" && ms < 3000 && !stack.empty() && stack.top()->name() == before; ++ms) {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
        stack.tick();
    }
}

}  // namespace

TEST_CASE("the windows after a turn equal DOSBox captures of the original", "[app][reports][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    const std::string cases_file = content::environment_variable("OPENMOO2_TURN_WINDOW_CASES");
    if (dir.empty() || cases_file.empty()) {
        SKIP("MOO2_LBX_DIR or OPENMOO2_TURN_WINDOW_CASES is not set");
    }
    constexpr int kAllTicks = 1400;  // as long as the pictures of a scene take to come together again
    std::ifstream cases(content::from_utf8(cases_file));
    REQUIRE(cases);
    auto rules = content::load_game_rules(std::filesystem::path{OPENMOO2_SOURCE_DIR} / "data" / "rules");
    REQUIRE(rules);
    const auto shared_rules = std::make_shared<const content::GameRules>(std::move(*rules));
    int checked = 0;
    std::string line;
    while (std::getline(cases, line)) {
        if (line.empty() || line[0] == '#') {
            continue;
        }
        INFO(line);
        std::stringstream words(line);
        std::string screen, save_path, capture_path, word;
        words >> screen >> save_path >> capture_path;
        std::vector<render::Point> clicks;
        std::vector<render::Rect> ignore;
        std::optional<render::Rect> only;
        int tolerance = 0;
        int most_ticks = kAllTicks;
        std::optional<render::Point> hover;  // where the pointer stands in the capture
        bool hold = false;                   // with the left mouse button down
        std::optional<render::Point> drag;   // and moved there with it
        int before_click = 40;
        bool animations = true;
        bool settle = false;
        while (words >> word) {
            if (word == "still") {
                animations = false;
            } else if (word == "settle") {
                settle = true;
            } else if (word.rfind("wait=", 0) == 0) {
                before_click = std::stoi(word.substr(5));
            } else if (word.rfind("clicks=", 0) == 0) {
                std::stringstream list(word.substr(7));
                std::string at;
                while (std::getline(list, at, ';')) {
                    const std::vector<int> v = numbers(at);
                    REQUIRE(v.size() == 2);
                    clicks.push_back({v[0], v[1]});
                }
            } else if (word.rfind("hover=", 0) == 0 || word.rfind("hold=", 0) == 0) {
                hold = word.rfind("hold=", 0) == 0;
                const std::vector<int> v = numbers(word.substr(word.find('=') + 1));
                REQUIRE(v.size() == 2);
                hover = render::Point{v[0], v[1]};
            } else if (word.rfind("drag=", 0) == 0) {
                const std::vector<int> v = numbers(word.substr(5));
                REQUIRE(v.size() == 2);
                drag = render::Point{v[0], v[1]};
            } else if (word.rfind("tolerance=", 0) == 0) {
                tolerance = std::stoi(word.substr(10));
            } else if (word.rfind("ticks=", 0) == 0) {
                most_ticks = std::stoi(word.substr(6));
            } else if (word.rfind("only=", 0) == 0) {
                const std::vector<int> v = numbers(word.substr(5));
                REQUIRE(v.size() == 4);
                only = render::Rect{v[0], v[1], v[2], v[3]};
            } else {
                REQUIRE(word.rfind("ignore=", 0) == 0);
                const std::vector<int> v = numbers(word.substr(7));
                REQUIRE(v.size() == 4);
                ignore.push_back({v[0], v[1], v[2], v[3]});
            }
        }
        const formats::RgbImage capture = read_capture(capture_path);
        ui::Surface best_surface;
        int best = std::numeric_limits<int>::max();
        std::string best_where;
        bool reached = false;
        app::Options options;
        options.load = save_path;
        options.data_dir = dir;
        app::Session session;
        session.rules = shared_rules;
        // The original's pictures: Classic, else the save taken over gets the repairs the Remake always had (#1052).
        session.game_mode = save::SidecarMode::classic;
        session.program_mode = save::SidecarMode::classic;
        session.options.animations = animations;
        session.game_menu = [] { return ui::Transition::stay(); };  // the GAME button can be pressed
        auto map = app::open_galaxy_map(options, session);
        INFO((map ? std::string{} : map.error()));
        REQUIRE(map);
        ui::ScreenStack stack;
        stack.set_fade_speed(0);
        stack.push(std::move(*map));
        const auto wait = [&stack](int ticks) {
            for (int t = 0; t < ticks; ++t) {
                stack.tick();
            }
        };
        wait(2);
        std::string trail;  // the window on top before every click, for the message of a failure
        for (const render::Point at : clicks) {
            wait(before_click);
            trail += (stack.empty() ? std::string{"-"} : std::string{stack.top()->name()}) + ",";
            {  // the program draws in every pass; the boxes look for their colours in the palette on the screen
                ui::Surface seen;
                stack.draw(seen);
            }
            const ui::Screen* covered = stack.empty() ? nullptr : stack.top();
            click(stack, at.x, at.y);
            wait(2);
            if (ui::kTurnButton.contains(at)) {
                wait_for_turn(stack);
            }
            if (settle && !stack.empty() && stack.top()->name() != "tactical") {  // a click in a battle runs no turn
                for (int ms = 0; ms < 3000 && !stack.empty() && stack.top() == covered; ++ms) {
                    std::this_thread::sleep_for(std::chrono::milliseconds(1));
                    stack.tick();
                }
            }
        }
        // The window may need a while to come (the monitor of the scene closes first).
        for (int t = 0; t < kAllTicks && !stack.empty() && stack.top()->name() != screen; ++t) {
            stack.tick();
        }
        INFO("windows before the clicks: " << trail << " now " << (stack.empty() ? "-" : stack.top()->name()));
        if (hover) {
            ui::InputEvent e;
            e.type = ui::InputEvent::Type::mouse_move;
            e.pos = *hover;
            stack.handle(e);
            if (hold) {
                e.type = ui::InputEvent::Type::mouse_down;
                stack.handle(e);
            }
            if (hold && drag) {
                e.type = ui::InputEvent::Type::mouse_move;
                e.pos = *drag;
                stack.handle(e);
            }
        }
        for (int t = 0; best > 0 && t < most_ticks && !stack.empty() && stack.top()->name() == screen; ++t) {
            reached = true;
            ui::Surface now;
            stack.draw(now);
            speed_test::expect_stack_is_still(stack, now);
            std::string where;
            if (const int n = differing(now, capture, ignore, only, tolerance, best, where); n < best) {
                best = n;
                best_where = where;
                best_surface = std::move(now);
            }
            stack.tick();
        }
        CHECK(reached);
        INFO(best << " pixels differ, first" << best_where);
        CHECK(best == 0);
        if (reached && best != 0) {
            test::dump_screen_case(capture_path, best_surface, best_surface.rgb_palette(), capture);
        }
        ++checked;
    }
    CHECK(checked > 0);
}
