// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// No screen that moves shows a single dark or light picture that does not belong to it (#2408). The program runs each
// of them for some seconds, and flash_check.hpp looks at every picture. The check itself is tested with made-up flashes
// first. Data-gated part: MOO2_LBX_DIR names the data folder, OPENMOO2_SPEECH_SAVE a save, OPENMOO2_TACTICAL_BATTLES
// the folder of recorded battles.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <filesystem>
#include <format>
#include <fstream>
#include <functional>
#include <iostream>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

#include "../flash_check.hpp"
#include "../test_tmp.hpp"
#include "battle_play.hpp"
#include "flash_battles.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/render/framebuffer.hpp"
#include "openmoo2/ui/access.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/game_menu.hpp"
#include "openmoo2/ui/invader_room_screen.hpp"
#include "openmoo2/ui/news_screen.hpp"
#include "seat_table.hpp"

using namespace openmoo2;
namespace fs = std::filesystem;

namespace {

constexpr int kTicks = 60;  // a second
constexpr double kMostOfView = test::FlashCheck::kMostOfView;
constexpr double kBlink = 0.02;  // of the whole picture's light, by one picture alone

// Two seconds of a dark picture in which the part `width` x `height` has the shade `shade(picture)`.
test::FlashCheck made_up(int width, int height, const std::function<int(int)>& shade) {
    test::FlashCheck check(kTicks);
    std::vector<std::uint8_t> pixels(std::size_t{640} * 480 * 3);
    for (int n = 0; n < 2 * kTicks; ++n) {
        for (int y = 0; y < 480; ++y) {
            for (int x = 0; x < 640; ++x) {
                const auto value = static_cast<std::uint8_t>(x < width && y < height ? shade(n) : 40);
                std::fill_n(pixels.begin() + (((y * 640) + x) * 3), 3, value);
            }
        }
        check.add(pixels.data(), 640, 480, 3);
    }
    return check;
}

// The program without a window, a picture after every tick from `from` on.
test::FlashCheck watch(app::Options o, const fs::path& folder, int from, int count,
                       std::vector<std::string>* screens = nullptr, render::Size window = {640, 480}) {
    fs::create_directories(folder / "saves");
    o.headless = o.mute = true;
    o.window_size = window;
    o.rules_dir = content::to_utf8(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    o.save_dir = content::to_utf8(folder / "saves");
    o.frames = from + count;
    test::FlashCheck check(kTicks);
    int seen = 0;
    o.test_picture = [&](const render::Rgba32Image& picture, std::string_view screen) {
        if (seen++ >= from) {
            check.add(picture.bytes.data(), picture.size.w, picture.size.h, 4);
            if (screens != nullptr) {
                screens->emplace_back(screen);
            }
        }
    };
    REQUIRE(app::run(o) == 0);
    return check;
}

// A screen alone, a picture after every tick.
test::FlashCheck watch(ui::Screen& screen, int count) {
    test::FlashCheck check(kTicks);
    render::Rgba32Image picture;
    for (int n = 0; n < count; ++n) {
        (void)screen.tick();
        ui::Surface surface;
        screen.draw(surface);
        render::to_rgba32(surface.pixels(), surface.rgb_palette(), picture);
        check.add(picture.bytes.data(), picture.size.w, picture.size.h, 4);
    }
    return check;
}

void judge(const std::string& name, const test::FlashCheck& check, int count) {
    CAPTURE(name, check.worst(), check.blink());
    std::cout << std::format("flashes: {}: {} pictures, {} of them new, {:.3f} of a view, blink {:.5f}\n", name,
                             check.pictures(), check.moved(), check.worst(), check.blink());
    CHECK(check.moved() > 2);  // or nothing was looked at
    // A moment with nothing to show leaves the picture before it (#2408), so some may be missing.
    CHECK(check.pictures() <= count);
    CHECK(check.pictures() > count - (kTicks / 10));
    // worst() is only told: how often an effect of the original flashes is the original's own.
    CHECK(check.blink() < kBlink);
}

}  // namespace

TEST_CASE("flashes: made-up ones are found, and what is none is not", "[app][flash]") {
    // The whole picture lighter for one tick, four times a second.
    const auto often = made_up(640, 480, [](int n) { return n % 15 == 7 ? 160 : 40; });
    CHECK(often.worst() == 1);
    CHECK(often.blink() > 0.2);
    // Three times a second is allowed by the guideline, but the second look sees every one.
    const auto seldom = made_up(640, 480, [](int n) { return n % 20 == 7 ? 160 : 40; });
    CHECK(seldom.worst() == 0);
    CHECK(seldom.blink() > 0.2);
    CHECK(made_up(640, 480, [](int n) { return n == 60 ? 80 : 40; }).blink() > kBlink);  // faint, once
    // A gap of some pictures, dark or light, up to a tenth of a second; a longer one is another screen.
    for (const int gap : {1, 2, 3, 6}) {
        CAPTURE(gap);
        CHECK(made_up(640, 480, [&](int n) { return n >= 60 && n < 60 + gap ? 0 : 120; }).blink() > 0.1);
        CHECK(made_up(640, 480, [&](int n) { return n >= 60 && n < 60 + gap ? 200 : 60; }).blink() > 0.1);
    }
    CHECK(made_up(640, 480, [](int n) { return n >= 60 && n < 75 ? 0 : 120; }).blink() < kBlink);
    // Longer light and dark, ten times in the two seconds.
    CHECK(made_up(640, 480, [](int n) { return n % 12 < 6 ? 160 : 40; }).worst() == 1);
    // A small lamp may blink; a larger one in the corner of the eye not.
    const auto lamp = made_up(60, 60, [](int n) { return n % 12 < 6 ? 160 : 40; });
    CHECK(lamp.worst() > 0);
    CHECK(lamp.worst() < kMostOfView);
    CHECK(made_up(200, 100, [](int n) { return n % 12 < 6 ? 160 : 40; }).worst() > kMostOfView);
    // The view is a third of the height, however wide the picture is: a strip at the side is not lost in it.
    test::FlashCheck wide(kTicks);
    std::vector<std::uint8_t> strip(std::size_t{1138} * 480 * 3, 40);
    for (int n = 0; n < 2 * kTicks; ++n) {
        for (std::size_t y = 0; y < 480; ++y) {
            std::fill_n(strip.begin() + static_cast<std::ptrdiff_t>(y * 1138 * 3), 70 * 3,
                        static_cast<std::uint8_t>(n % 12 < 6 ? 160 : 40));
        }
        wide.add(strip.data(), 1138, 480, 3);
    }
    CHECK(wide.worst() > kMostOfView);
    CHECK(wide.rate() == 5);
    // A saturated red that comes and goes counts although it is hardly lighter.
    test::FlashCheck red(kTicks);
    std::vector<std::uint8_t> lamp_red(std::size_t{640} * 480 * 3, 0);
    for (int n = 0; n < kTicks; ++n) {
        for (std::size_t i = 0; i < lamp_red.size(); i += 3) {
            lamp_red[i] = static_cast<std::uint8_t>(n % 12 < 6 ? 150 : 0);
        }
        red.add(lamp_red.data(), 640, 480, 3);
    }
    CHECK(red.worst() == 1);
    // A fade and a flicker below a tenth are no flashes.
    const auto fade = made_up(640, 480, [](int n) { return 40 + n; });
    CHECK(fade.worst() == 0);
    CHECK(fade.blink() < kBlink);
    CHECK(made_up(640, 480, [](int n) { return n % 2 == 0 ? 40 : 44; }).worst() == 0);
}

TEST_CASE("flashes: none on the screens that move (needs MOO2_LBX_DIR)", "[app][flash][data]") {
    const std::string data = content::environment_variable("MOO2_LBX_DIR");
    const std::string save = content::environment_variable("OPENMOO2_SPEECH_SAVE");
    const std::string battles = content::environment_variable("OPENMOO2_TACTICAL_BATTLES");
    if (data.empty() || save.empty() || battles.empty()) {
        SKIP("MOO2_LBX_DIR, OPENMOO2_SPEECH_SAVE or OPENMOO2_TACTICAL_BATTLES is not set");
    }
    const fs::path root = test::unique_root("openmoo2-flashes");
    app::Options plain;
    plain.data_dir = data;
    plain.skip_intro = true;
    app::Options game = plain;
    game.load = save;
    // Loaded in the Remake, a save of the original first asks for its rules: Enter takes them.
    const std::string taken = "at 25 key enter\n";
    struct Way {
        std::string name;
        std::string screen;  // must have been looked at
        app::Options options;
        std::string script;
        int from = 70;
        int count = 4 * kTicks;
    };
    std::vector<Way> ways{
        {"menu", "main-menu", plain, "", 30},
        {"map", "galaxy-map", game, taken + "at 80 key pad_plus\nat 130 key pad_plus\nat 180 key pad_minus\n"},
        {"audience", "audience", game, taken},
        {"turn", "audience", game, taken + "at 80 key t\nat 120 key enter\n", 70, 10 * kTicks},  // a speech follows
        {"battle", "tactical", plain, "at 5 key a\n", 30, 10 * kTicks}};
    ways[2].options.audience = 1;
    ways[4].options.tactical = content::to_utf8(content::from_utf8(battles) / "cap-fig-v5000.case");
    fs::create_directories(root);
    for (Way& way : ways) {
        if (!way.script.empty()) {
            const fs::path script = root / (way.name + ".txt");
            std::ofstream(script, std::ios::binary) << way.script;
            way.options.input_script = content::to_utf8(script);
        }
    }
    for (const Way& way : ways) {
        CAPTURE(way.name);
        std::vector<std::string> screens;
        judge(way.name, watch(way.options, root / way.name, way.from, way.count, &screens), way.count);
        CHECK(std::ranges::find(screens, way.screen) != screens.end());
    }
    content::DataFiles files{content::from_utf8(data)};
    ui::Assets assets(files);
    const auto stories = ui::load_news_art(assets, {{.kind = 1, .intro = "a", .text = "b"}});
    REQUIRE(stories);
    ui::NewsScreen news(*stories, true);
    judge("news", watch(news, 10 * kTicks), 10 * kTicks);
    const auto room = ui::load_invader_room_art(assets, 0);
    REQUIRE(room);
    ui::InvaderRoomScreen invaders(*room);
    judge("invaders", watch(invaders, 20 * kTicks), 20 * kTicks);
    fs::remove_all(root);
}

namespace {

// What stands in for the map while a turn runs, after every tick of it.
struct Between {
    int ticks = 0;
    int keeps_picture = 0;  // the window goes on with the picture before
    int black = 0;
};

// Presses TURN and looks at each tick until something else is open for good.
template <typename Program>
Between turn_seen(Program& program, render::Point turn) {
    ui::InputEvent e;
    e.pos = turn;
    e.button = ui::MouseButton::left;
    for (const auto type :
         {ui::InputEvent::Type::mouse_move, ui::InputEvent::Type::mouse_down, ui::InputEvent::Type::mouse_up}) {
        e.type = type;
        program.stack.handle(e);
    }
    Between out;
    for (int n = 0; n < 200; ++n) {
        if (program.stack.top()->name() == "turn-battles") {
            ++out.ticks;
            out.keeps_picture += program.stack.top()->shows_nothing() ? 1 : 0;
            ui::Surface surface;
            surface.fill(7);
            program.stack.draw(surface);
            out.black += std::ranges::all_of(surface.pixels().pixels(), [](std::uint8_t c) { return c == 0; }) ? 1 : 0;
        }
        program.stack.tick();
    }
    return out;
}

}  // namespace

TEST_CASE("flashes: only the Remake with one player keeps the picture while a turn has none (needs MOO2_LBX_DIR)",
          "[app][flash][data]") {
    const std::string save = content::environment_variable("OPENMOO2_SPEECH_SAVE");
    const seat_test::Given given;
    if (save.empty()) {
        SKIP("OPENMOO2_SPEECH_SAVE is not set");
    }
    for (const auto mode : {save::SidecarMode::classic, save::SidecarMode::modern}) {
        const bool remake = mode == save::SidecarMode::modern;
        CAPTURE(remake);
        const auto g = test::open(content::from_utf8(save), given.dir, mode, given.rules, given.folder / "saves");
        for (int n = 0; n < 60; ++n) {
            g->stack.tick();
        }
        const Between seen = turn_seen(*g, seat_test::kTurn);
        CHECK(seen.ticks > 0);
        CHECK(seen.black > 0);  // drawn it would be black, in both
        CHECK((seen.keeps_picture > 0) == remake);
    }
    // Several people at one computer: the picture before may be the map of another one.
    const auto t = given.open(content::from_utf8(given.save));  // this turn has battles
    t->sit(1);
    t->end_turn();
    t->sit(0);
    for (int n = 0; n < 20 && t->shown() != "galaxy-map"; ++n) {
        ui::InputEvent e;
        e.type = ui::InputEvent::Type::key_down;
        e.key = ui::Key::escape;
        t->stack.handle(e);
        for (int k = 0; k < seat_test::kScreenTicks; ++k) {
            t->stack.tick();
        }
    }
    REQUIRE(t->shown() == "galaxy-map");
    const Between seen = turn_seen(*t, seat_test::kTurn);
    CHECK(seen.ticks > 0);
    CHECK(seen.black > 0);
    CHECK(seen.keeps_picture == 0);
    fs::remove_all(given.folder);
}

// The box of a run of turns stays on the screen from the first turn to the last: every picture has it (#2449).
TEST_CASE("flashes: the box of running turns does not go on and off (needs MOO2_LBX_DIR)", "[app][flash][run][data]") {
    const std::string data = content::environment_variable("MOO2_LBX_DIR");
    const std::string saves = content::environment_variable("MOO2_SAVE_DIR");
    if (data.empty() || saves.empty()) {
        SKIP("MOO2_LBX_DIR or MOO2_SAVE_DIR is not set");
    }
    const fs::path root = test::unique_root("openmoo2-flash-run");
    fs::create_directories(root);
    app::Options o;
    o.data_dir = data;
    o.skip_intro = true;
    o.load = content::to_utf8(content::from_utf8(saves) / "SAVE_113.GAM");
    o.input_script = content::to_utf8(root / "run.txt");
    o.settings_file = content::to_utf8(root / "openmoo2.ini");
    {
        std::ofstream script(root / "run.txt", std::ios::binary);
        script << "at 10 click 530 459\nat 60 key shift+t\n";
        std::ofstream settings(root / "openmoo2.ini", std::ios::binary);
        settings << "[gameplay]\nrun_turns = true\nrun_limit = 8\n";
        for (const char* stop :
             {"arrivals", "fleets", "battles", "diplomacy", "leaders", "spies", "events", "summary"}) {
            settings << "stop_" << stop << " = false\n";
        }
    }
    std::vector<std::string> screens;
    (void)watch(o, root / "run", 0, 4 * kTicks, &screens);
    const auto first = std::ranges::find(screens, "run-turns");
    REQUIRE(first != screens.end());
    const auto last = std::find(screens.rbegin(), screens.rend(), "run-turns").base() - 1;
    CHECK(last - first >= 7);  // a picture for each turn
    CHECK(std::ranges::all_of(first, last, [](const std::string& name) { return name == "run-turns"; }));
    fs::remove_all(root);
}

namespace {

// A run of the program with these settings and keys, a picture for every tick from `from` on.
test::FlashCheck run_with(app::Options o, const fs::path& folder, bool wide, int speed, bool epilepsy,
                          const std::string& keys, int from, int count) {
    fs::create_directories(folder);
    std::ofstream(folder / "openmoo2.ini", std::ios::binary)
        << "[graphics]\nwidescreen = fill\nanimation_speed = " << speed
        << "\n[accessibility]\naccess_epilepsy = " << (epilepsy ? "true" : "false") << "\n";
    std::ofstream(folder / "keys.txt", std::ios::binary) << keys;
    o.settings_file = content::to_utf8(folder / "openmoo2.ini");
    o.input_script = content::to_utf8(folder / "keys.txt");
    o.skip_intro = true;
    if (wide) {
        o.canvas_from_window = true;
    }
    return watch(std::move(o), folder, from, count, nullptr, wide ? render::Size{1280, 540} : render::Size{640, 480});
}

}  // namespace

// "Epilepsy friendly" keeps what was over the guideline under it, in its view and in the smaller one of a large monitor
// close by (#2498), and no more than twice a second over a quarter of either (#2641). Without the switch each place is
// over the guideline: the test looks at the right moment.
TEST_CASE(
    "flashes: with \"Epilepsy friendly\" shields, webs and the game menu stay under the limit (needs MOO2_LBX_DIR)",
    "[app][flash][data]") {
    const std::string data = content::environment_variable("MOO2_LBX_DIR");
    const std::string save = content::environment_variable("OPENMOO2_SPEECH_SAVE");
    const std::string battles = content::environment_variable("OPENMOO2_TACTICAL_BATTLES");
    if (data.empty() || save.empty() || battles.empty()) {
        SKIP("MOO2_LBX_DIR, OPENMOO2_SPEECH_SAVE or OPENMOO2_TACTICAL_BATTLES is not set");
    }
    const auto told = [](const std::string& name, const test::FlashCheck& check) {
        std::cout << std::format("flashes: {}: {} a second, near {}, {:.3f} of a view, near {:.3f}\n", name,
                                 check.rate(), check.rate_near(), check.worst(), check.worst_near());
    };
    constexpr int kMost = 2;  // flashes a second with the switch
    // What flows with the switch goes by a clock that runs on from test to test, so each run sets it: to several places
    // of the 36 and 48 ticks after which a shield and a web begin anew (#2924).
    constexpr std::uint32_t kFirst = 14400;
    content::DataFiles files{content::from_utf8(data)};
    ui::Assets assets(files);
    const sim::TacticalState state = test::battle_before(content::from_utf8(battles) / "cap-colT.case");
    for (const int size : {3, 4}) {
        const test::ShieldFire fire(assets, state, size, 1, 3, 8);
        for (const auto& [speed, on, clock] : {std::tuple{100, false, 0U},
                                               {100, true, 0U},
                                               {100, true, 18U},
                                               {200, true, 0U},
                                               {200, true, 9U},
                                               {200, true, 18U},
                                               {200, true, 27U}}) {
            ui::set_access_clock(kFirst + clock);
            ui::set_access_look({.epilepsy = on});
            test::FlashCheck check(kTicks);
            render::Rgba32Image picture;
            for (int n = 0; n < 3 * kTicks; ++n) {
                ui::tick_access_clock();
                ui::Surface surface;
                fire.draw(surface, fire.at(n, speed));
                render::to_rgba32(surface.pixels(), surface.rgb_palette(), picture);
                check.add(picture.bytes.data(), picture.size.w, picture.size.h, 4);
            }
            ui::set_access_look({});
            const std::string name =
                std::format("shield of planet size {}, {} %, switch {}, clock {}", size, speed, on, clock);
            CAPTURE(name);
            told(name, check);
            CHECK((!on || std::max(check.rate(), check.rate_near()) <= kMost));
            const bool over = !on && size == 4;  // the largest planet
            CHECK((check.worst_near() > kMostOfView) == over);
            CHECK((check.worst() > kMostOfView) == over);
        }
    }
    const fs::path root = test::unique_root("openmoo2-flash-epilepsy");
    fs::create_directories(root);
    test::write_battle_with(content::from_utf8(battles) / "cap-mix3.case", root / "webs.case", 5, 0x23);
    app::Options web;
    web.data_dir = data;
    web.tactical = content::to_utf8(root / "webs.case");
    app::Options game;
    game.data_dir = data;
    game.load = save;
    for (const auto& [speed, on, wide, clock, seconds] : {std::tuple{100, false, true, 0U, 15},
                                                          {100, true, true, 0U, 15},
                                                          {200, true, true, 0U, 15},
                                                          {200, true, true, 12U, 8},
                                                          {200, true, true, 24U, 8},
                                                          {200, true, true, 36U, 8},
                                                          {100, true, false, 0U, 15}}) {
        const std::string name = std::format("webs, {} %, switch {}, wide {}, clock {}", speed, on, wide, clock);
        CAPTURE(name);
        ui::set_access_clock(kFirst + clock);
        const auto check = run_with(web, root / std::format("web-{}{}{}{}", speed, on, wide, clock), wide, speed, on,
                                    "at 5 key a\nat 60 key a\n", 600, seconds * kTicks);
        told(name, check);
        CHECK(check.moved() > 100);
        CHECK((!on || std::max(check.rate(), check.rate_near()) <= kMost));
        CHECK((check.worst() > kMostOfView) == !on);
        CHECK((check.worst_near() > kMostOfView) == !on);
    }
    for (const bool on : {false, true}) {  // it rolls in both, with a rest between with the switch
        const std::string name = std::format("the game menu closed and opened, switch {}", on);
        CAPTURE(name);
        const auto check = run_with(
            game, root / std::format("menu-{}", on), false, 100, on,
            "at 25 key enter\nat 180 key g\nat 230 key escape\nat 250 key g\nat 290 key escape\n", 100, 5 * kTicks);
        told(name, check);
        CHECK(check.moved() > 2 * ui::kGameMenuSlideSteps);
        CHECK((!on || std::max(check.rate(), check.rate_near()) <= kMost));
        CHECK((check.worst() > kMostOfView) == !on);
        CHECK((check.worst_near() > kMostOfView) == !on);
    }
    fs::remove_all(root);
}

// By hand, with MOO2_LBX_DIR: the films of the start are the original's own, so they are only measured.
TEST_CASE("the films of the start and their flashes", "[.][flash-films]") {
    const std::string data = content::environment_variable("MOO2_LBX_DIR");
    if (data.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const fs::path root = test::unique_root("openmoo2-flash-films");
    app::Options o;
    o.data_dir = data;
    for (int part = 0; part < 6; ++part) {
        constexpr int kPart = 15 * kTicks;
        const auto check = watch(o, root / std::to_string(part), part * kPart, kPart);
        std::cout << std::format("films, second {} to {}: {} pictures, {} new, {:.3f} of a view, blink {:.5f}\n",
                                 part * 15, (part + 1) * 15, check.pictures(), check.moved(), check.worst(),
                                 check.blink());
    }
    fs::remove_all(root);
}
