// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The remembered window (#535): its file, what wins at a start, old configuration files, and Classic's pure picture.
#include "openmoo2/app/display_store.hpp"

#include <catch2/catch_test_macros.hpp>
#include <format>
#include <fstream>
#include <iterator>
#include <string_view>
#include <vector>

#include "../../src/app/src/wide_stage.hpp"
#include "../held_file.hpp"
#include "../platform/made_up_monitors.hpp"
#include "../test_tmp.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/display_rows.hpp"
#include "openmoo2/app/settings_store.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/core/config_file.hpp"
#include "openmoo2/platform/platform.hpp"
#include "openmoo2/platform/window.hpp"

using namespace openmoo2;
using platform::DisplayMemory;
namespace fs = std::filesystem;

namespace {

const DisplayMemory kLeft{.fullscreen = false,
                          .maximized = true,
                          .monitor = {.name = "Made = up #2", .bounds = {-2560, -200, 2560, 1440}},
                          .window = {-10, 40, 1300, 900},
                          .resolution = {1920, 1080}};

// The options of a command line with the configuration file's text on top.
app::Options started(std::vector<std::string_view> args, std::string_view file = {}) {
    app::ParseResult r = app::parse_options(args);
    REQUIRE(r.error.empty());
    app::apply_program_settings(r.options, parse_config(file).config.program, false);
    return r.options;
}

std::string read(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

}  // namespace

TEST_CASE("remembered window: the file reads back, damage is no harm", "[app][display]") {
    for (const DisplayMemory& m : {kLeft, DisplayMemory{}}) {
        CHECK(app::parse_display_memory(app::format_display_memory(m)) == m);
    }
    CHECK_FALSE(app::parse_display_memory(""));
    CHECK_FALSE(app::parse_display_memory("state = upside down\n"));
    const auto partly = app::parse_display_memory(
        "state = window\r\nmonitor_place = 1 2 3\r\nwindow = 0 0 -5 99999999999\r\nresolution = big\r\nnonsense\r\n");
    REQUIRE(partly);
    CHECK_FALSE(partly->fullscreen);
    CHECK(partly->window.empty());
    CHECK(partly->monitor.bounds.empty());
    CHECK(partly->resolution == render::Size{});
}

TEST_CASE("remembered window: command line, then configuration file, then memory", "[app][display]") {
    const auto wish = [](const app::Options& o) { return app::start_display(o).fullscreen; };
    CHECK_FALSE(wish(started({})));  // as remembered
    CHECK(wish(started({"--fullscreen"}, "start_as = window")) == true);
    CHECK(wish(started({"--windowed"}, "start_as = fullscreen")) == false);
    CHECK(wish(started({"--window", "800x600"}, "start_as = fullscreen")) == false);
    CHECK(wish(started({"--window", "800x600", "--fullscreen"})) == true);
    CHECK(wish(started({}, "start_as = window")) == false);
    CHECK(wish(started({}, "start_as = fullscreen")) == true);
    const app::Options sized = started({}, "window_size = 800x600");
    CHECK_FALSE(wish(sized));
    CHECK(app::start_display(sized).size_given);
    // Runs by a machine never start in full screen by themselves and remember nothing.
    for (const app::Options& o : {started({"--headless"}, "start_as = auto"), started({"--frames", "3"}),
                                  started({"--headless", "--settings", "x/openmoo2.ini"})}) {
        CHECK(wish(o) == false);
        CHECK(app::start_display(o).file.empty());
    }
}

TEST_CASE("remembered window: a file with the old default does not lock the player in a window", "[app][display]") {
    // Every file written before start_as has this line, whatever the player wanted.
    const app::Options old = started({}, "[window]\nwindow_size = auto\nfullscreen = false\n");
    CHECK_FALSE(old.fullscreen_given);
    CHECK_FALSE(app::start_display(old).fullscreen);
    // `true` was never written by the program: a wish.
    CHECK(app::start_display(started({}, "fullscreen = true")).fullscreen == true);
    CHECK(app::start_display(started({}, "fullscreen = true\nstart_as = window")).fullscreen == false);
    // Saving adds the new setting with its explanation; the old line goes, for nobody has chosen it (#1060).
    const std::string before = "[graphics]\nfullscreen = false\n";
    const std::string after = update_config(before, parse_config(before).config);
    CHECK(after.find("fullscreen = false") == std::string::npos);
    CHECK(after.find("\n#start_as = auto\n") != std::string::npos);
    const std::string wish = "[graphics]\nfullscreen = true\n";
    CHECK(update_config(wish, parse_config(wish).config).find("\nfullscreen = true\n") != std::string::npos);
    CHECK(parse_config(before).warnings.empty());
    CHECK(format_config({}).find("\nfullscreen =") == std::string::npos);
}

TEST_CASE("remembered window: a wish for one run is not remembered", "[app][display]") {
    app::DisplayStart start{.fullscreen = false, .memory = kLeft, .file = {}, .size_given = true};
    start.memory->fullscreen = true;
    DisplayMemory at_start = kLeft;
    at_start.window = {0, 0, 800, 600};
    CHECK(app::worth_remembering(start, at_start, at_start) == *start.memory);
    // What the player does after that counts.
    DisplayMemory moved = at_start;
    moved.window = {5, 40, 800, 600};
    const DisplayMemory kept = app::worth_remembering(start, at_start, moved);
    CHECK(kept.window == moved.window);
    CHECK(kept.fullscreen);
    DisplayMemory switched = at_start;
    switched.fullscreen = true;
    start.memory->fullscreen = false;
    CHECK(app::worth_remembering(start, at_start, switched).fullscreen);
}

TEST_CASE("remembered window: written at the end and read by the next start", "[app][display]") {
    const fs::path root = test::unique_root("display-keeper");
    app::Options options;
    options.keep_dir = content::to_utf8(root);
    app::DisplayStart start = app::start_display(options);
    CHECK(start.file == root / "window.ini");
    CHECK_FALSE(start.memory);
    platform::Platform platform({.app_name = "openmoo2-test", .headless = true});
    REQUIRE(platform.info().video_driver == "dummy");
    {
        platform::Window window({.title = "test", .fullscreen = start.fullscreen, .memory = start.memory});
        CHECK(window.display().full_screen());  // the default
        const app::DisplayKeeper keeper(window, start);
        window.display().toggle();
        window.display().choose_window_size({640, 480});
    }
    start = app::start_display(options);
    REQUIRE(start.memory);
    CHECK_FALSE(start.memory->fullscreen);
    CHECK(start.memory->window.w == 640);
    platform::Window again({.title = "test", .fullscreen = start.fullscreen, .memory = start.memory});
    CHECK_FALSE(again.display().full_screen());
    CHECK(again.display().window_size() == render::Size{640, 480});
    CHECK(read(start.file).find("state = window") != std::string::npos);
}

TEST_CASE("remembered window: a damaged file of one pixel gives a window that can be seen (#555)", "[app][display]") {
    const fs::path root = test::unique_root("display-one-pixel");
    fs::create_directories(root);
    std::ofstream(root / "window.ini") << "state = window\nwindow = 0 0 1 1\n";
    app::Options options;
    options.keep_dir = content::to_utf8(root);
    const app::DisplayStart start = app::start_display(options);
    REQUIRE(start.memory);
    platform::Platform platform({.app_name = "openmoo2-test", .headless = true});
    REQUIRE(platform.info().video_driver == "dummy");
    {
        platform::Window window({.title = "test", .fullscreen = start.fullscreen, .memory = start.memory});
        CHECK(window.display().window_size() == platform::kSmallestWindow);
        const app::DisplayKeeper keeper(window, start);
    }
    CHECK(read(root / "window.ini").find(" 320 240\n") != std::string::npos);  // and the file is right again
}

TEST_CASE("a smaller resolution changes the Remake's picture, never Classic's", "[app][display]") {
    platform::Platform platform({.app_name = "openmoo2-test", .headless = true});
    REQUIRE(platform.info().video_driver == "dummy");
    platform::Window window({.title = "test", .fullscreen = true});
    window.display().choose_resolution({800, 600});  // the made-up monitor of the dummy driver has 1024x768
    app::Options remake;
    app::Options classic;
    classic.presentation = app::Presentation::classic;
    CHECK(app::picture_resolution(remake, window) == render::Size{800, 600});
    CHECK(app::picture_resolution(classic, window) == render::Size{});
    const render::ScalingSettings fixed{.mode = render::AspectMode::fixed};
    const render::Presentation p = window.layout(fixed, app::picture_resolution(classic, window));
    CHECK(p == window.layout(fixed));
    CHECK(p.logical == render::kClassicSize);
    CHECK(p.scale == 1);
}

TEST_CASE("monitor and resolution of the configuration file win over the remembered ones (#601)", "[app][display]") {
    const app::Options named = started({}, "monitor = Right\nresolution = 800x600\nstart_as = fullscreen\n");
    CHECK(named.fullscreen_from_config);
    CHECK_FALSE(started({"--fullscreen"}, "start_as = window").fullscreen_from_config);
    const app::DisplayStart start = app::start_display(named);
    CHECK(start.monitor == "Right");
    CHECK(start.resolution == render::Size{800, 600});
    const app::DisplayStart open = app::start_display(started({}, "monitor = auto\nresolution = auto\n"));
    CHECK(open.monitor.empty());
    CHECK(open.resolution == render::Size{});
    CHECK(app::start_display(started({"--headless"}, "monitor = Right\nresolution = 800x600\n")).monitor.empty());

    // The wish of the file is not remembered in window.ini, what the player does then is.
    app::DisplayStart told{.fullscreen = std::nullopt, .memory = kLeft, .monitor = "Right", .resolution = {800, 600}};
    DisplayMemory at_start = kLeft;
    at_start.monitor = {.name = "Right", .bounds = {0, 0, 1920, 1080}};
    at_start.window = {10, 10, 640, 480};
    at_start.resolution = {800, 600};
    CHECK(app::worth_remembering(told, at_start, at_start) == kLeft);
    DisplayMemory now = at_start;
    now.resolution = {};
    CHECK(app::worth_remembering(told, at_start, now).resolution == render::Size{});
}

TEST_CASE("what the player chooses in the settings counts at the next start, whatever the file says (#601)",
          "[app][display]") {
    const fs::path root = test::unique_root("display-choice");
    const fs::path file = root / "openmoo2.ini";
    platform::Platform platform({.app_name = "openmoo2-test", .headless = true});
    REQUIRE(platform.info().video_driver == "dummy");
    // One run with that file: a window, one choice, the end. Returns the start after it.
    const auto run = [&](std::string_view text, auto choose) {
        fs::remove_all(root);
        fs::create_directories(root);
        std::ofstream(file, std::ios::binary) << text;
        const auto options = [&] {
            app::Options o = started({}, read(file));
            o.keep_dir = content::to_utf8(root);
            return o;
        };
        {
            const app::Options o = options();
            const app::DisplayStart start = app::start_display(o);
            platform::Window window({.title = "test",
                                     .size = o.window_size,
                                     .fullscreen = start.fullscreen,
                                     .memory = start.memory,
                                     .on_monitor = start.monitor,
                                     .resolution = start.resolution});
            app::DisplayKeeper keeper(window, start);
            app::DisplayRows rows(window.display(), false, [&](app::DisplayChoice choice) {
                keeper.chosen(choice);
                CHECK(app::change_program_settings(file, app::display_change(window.display(), choice)).empty());
            });
            choose(window, rows.rows());
        }
        const app::Options o = options();
        const app::DisplayStart start = app::start_display(o);
        platform::Window window({.title = "test",
                                 .size = o.window_size,
                                 .fullscreen = start.fullscreen,
                                 .memory = start.memory,
                                 .on_monitor = start.monitor,
                                 .resolution = start.resolution});
        return window.display().memory();
    };
    ComfortSettings none;
    // Shown as: the line of the file changes, also the old one; an open line stays open.
    const auto to_window = [&](platform::Window&, const auto& rows) { rows[0].set(none, 1); };
    CHECK_FALSE(run("# mine\nstart_as = fullscreen\n", to_window).fullscreen);
    CHECK(read(file).find("\n# mine\nstart_as = window\n") != std::string::npos);
    CHECK_FALSE(run("fullscreen = true\n", to_window).fullscreen);
    CHECK(read(file).find("start_as = window\n") != std::string::npos);
    CHECK_FALSE(run("start_as = auto\n", to_window).fullscreen);
    CHECK(read(file) == "start_as = auto\n");
    // F11 is no choice in the settings: the file goes on deciding.
    CHECK(run("start_as = fullscreen\n", [](platform::Window& w, const auto&) { w.display().toggle(); }).fullscreen);
    CHECK(read(file) == "start_as = fullscreen\n");

    // Resolution: the made-up monitor of the dummy driver has 1024x768, so "automatic" is the only choice.
    const auto automatic = [&](platform::Window& w, const auto& rows) {
        CHECK(w.display().chosen_resolution() == render::Size{800, 600});
        rows[2].set(none, 0);
    };
    CHECK(run("resolution = 800x600\n", automatic).resolution == render::Size{});
    CHECK(read(file).find("\n#resolution = auto\n") != std::string::npos);
    CHECK(run("resolution = 800x600\n", [](auto&, const auto&) {}).resolution == render::Size{800, 600});

    // The size of the window.
    const auto smaller = [&](platform::Window& w, const auto& rows) {
        CHECK(w.display().window_size() == render::Size{700, 500});
        REQUIRE(rows[2].choices.size() > 1);
        rows[2].set(none, 1);
    };
    const DisplayMemory sized = run("start_as = window\nwindow_size = 700x500\n", smaller);
    CHECK_FALSE(sized.window.w == 700);
    CHECK(read(file).find(std::format("window_size = {}x{}\n", sized.window.w, sized.window.h)) != std::string::npos);
    const DisplayMemory by_itself =
        run("start_as = window\nwindow_size = 700x500\n", [&](auto&, const auto& rows) { rows[2].set(none, 0); });
    CHECK(read(file).find("window_size = auto\n") != std::string::npos);
    CHECK_FALSE(by_itself.window.w == 700);

    // The monitor: a line with a name gets the new name.
    std::ofstream(file, std::ios::binary) << "monitor = Left\n";
    test::MadeUpDevice device;
    platform::DisplayControl control(device, platform::plan_start(device.all, {}), {}, {640, 480});
    control.choose_monitor(2);
    CHECK(app::change_program_settings(file, app::display_change(control, app::DisplayChoice::monitor)).empty());
    CHECK(read(file).find("\nmonitor = Right\n") != std::string::npos);
    std::ofstream(file, std::ios::binary) << "monitor = auto\n";
    CHECK(app::change_program_settings(file, app::display_change(control, app::DisplayChoice::monitor)).empty());
    CHECK(read(file) == "monitor = auto\n");
    // Without a file there is nothing to keep.
    CHECK(app::change_program_settings({}, app::display_change(control, app::DisplayChoice::monitor)).empty());
    CHECK(app::change_program_settings(root / "none.ini", app::display_change(control, app::DisplayChoice::monitor))
              .empty());
    CHECK_FALSE(fs::exists(root / "none.ini"));
}

TEST_CASE(
    "remembered window: a file another program holds at the start stays, unless the player moves the window (#1113)",
    "[app][display]") {
    const fs::path root = test::unique_root("display-held");
    fs::create_directories(root);
    const fs::path file = root / app::kDisplayFileName;
    const std::string mine = app::format_display_memory(kLeft);
    std::ofstream(file, std::ios::binary) << mine;
    app::Options o = started({});
    o.keep_dir = content::to_utf8(root);
    platform::Platform platform({.app_name = "openmoo2-test", .headless = true});
    REQUIRE(platform.info().video_driver == "dummy");
    app::DisplayStart start;
    {
        const test::HeldFile held(file);
        if (!held.holds()) {
            SKIP("this user may read everything");
        }
        start = app::start_display(o);
        CHECK(start.unread);
        CHECK_FALSE(start.memory);
    }
    const auto run = [&](bool resize) {
        platform::Window window({.title = "test", .size = {640, 480}});
        app::DisplayKeeper keeper(window, start);
        if (resize) {
            window.display().choose_window_size({800, 600});
        }
    };
    run(false);
    CHECK(read(file) == mine);
    run(true);
    CHECK_FALSE(read(file) == mine);
    CHECK_FALSE(app::start_display(o).unread);
}

TEST_CASE("the start over again after an import keeps what the player changed in the settings (#1158)",
          "[app][display]") {
    app::Options start =
        started({"--language", "en"}, "start_as = window\nmonitor = main\nresolution = 800x600\nwindow_size = 700x500");
    start.monitor_look = MonitorPreset::strong;
    // Nothing changed: the same start again.
    const app::DisplayStart as_told{.fullscreen = false,
                                    .memory = {},
                                    .file = {},
                                    .size_given = true,
                                    .monitor = start.monitor,
                                    .resolution = start.resolution};
    const app::Options same = app::options_of_restart(start, start, as_told, Language::english);
    CHECK(same.vsync == start.vsync);
    CHECK(same.monitor_look == start.monitor_look);
    CHECK_FALSE(same.pointer);
    CHECK(same.fullscreen_given);
    CHECK(same.monitor == start.monitor);
    CHECK(same.resolution == start.resolution);
    CHECK(same.window_size == start.window_size);
    // The original's pointer, no waiting for the screen, full screen on another monitor, the other language.
    app::Options now = start;
    now.vsync = false;
    now.pointer = app::PointerStyle::original;
    now.monitor_look.reset();
    const app::DisplayStart chosen{.fullscreen = {}, .memory = {}, .file = {}, .size_given = false};
    const app::Options again = app::options_of_restart(start, now, chosen, Language::german);
    CHECK_FALSE(again.vsync);
    CHECK_FALSE(again.monitor_look);  // --monitor-look, until the player chose another look (#1555)
    CHECK(again.pointer == app::PointerStyle::original);
    CHECK(again.pointer_from_config);  // not the command line: the page does not say so
    CHECK(again.language == Language::german);
    CHECK_FALSE(again.fullscreen_given);
    CHECK(again.monitor.empty());
    CHECK(again.resolution == render::Size{});
    CHECK(again.window_size == render::Size{});
}

TEST_CASE("the restart after an import keeps the language the player has chosen for the texts (#1588)",
          "[app][language]") {
    const app::DisplayStart told{};
    ComfortSettings stored;
    app::Options line = started({}, "");  // nothing on the command line
    app::Options now = line;
    now.data_language = DataLanguage::automatic;  // what run() took from the file at the start
    stored.data_language = DataLanguage::french;  // chosen in the settings since
    CHECK(app::texts_of_next_start(line, now, stored) == DataLanguage::french);
    CHECK_FALSE(app::options_of_restart(line, now, told, Language::english).data_language);
    // --data-language goes before the file until the import page is told something else.
    line = started({"--data-language", "fr"}, "");
    now = line;
    stored.data_language = DataLanguage::spanish;
    CHECK(app::texts_of_next_start(line, now, stored) == DataLanguage::french);
    CHECK(app::options_of_restart(line, now, told, Language::english).data_language == DataLanguage::french);
    now.data_language = DataLanguage::german;
    CHECK(app::options_of_restart(line, now, told, Language::english).data_language == DataLanguage::german);
}

TEST_CASE("a shape is the largest part of the window or the resolution, never in Classic (#2934)",
          "[app][display][shape][classic]") {
    platform::Platform platform({.app_name = "openmoo2-test", .headless = true});
    REQUIRE(platform.info().video_driver == "dummy");
    platform::Window window(
        {.title = "test", .size = {1024, 768}, .fullscreen = false, .vsync = false, .unseen = true});
    app::Options remake;
    app::Options classic;
    classic.presentation = app::Presentation::classic;
    REQUIRE(window.output_size() == render::Size{1024, 768});
    CHECK(app::picture_resolution(remake, window, Widescreen::shape_16_9) == render::Size{1024, 576});
    CHECK(app::picture_resolution(remake, window, Widescreen::shape_21_9) == render::Size{1024, 432});
    CHECK(app::picture_resolution(remake, window, Widescreen::shape_32_9) == render::Size{1024, 288});
    for (const Widescreen w : {Widescreen::off, Widescreen::crisp, Widescreen::fill}) {
        CHECK(app::picture_resolution(remake, window, w) == render::Size{});
    }
    // In the middle, with equal bars, and filled as with "fill".
    const auto scaling = app::run_scaling(remake, Widescreen::shape_16_9);
    CHECK(scaling.fill);
    const render::Presentation p =
        window.layout(scaling, app::picture_resolution(remake, window, Widescreen::shape_16_9));
    // As in a window of that size, which can be a column wider than the window, moved to the middle.
    const render::Rect alone = render::compute_presentation({1024, 576}, scaling).dest;
    CHECK(p.dest == render::Rect{alone.x, alone.y + 96, alone.w, alone.h});
    CHECK(p.dest.y == 96);
    CHECK(p.dest.h == 576);
    CHECK(p.logical.h == 480);
    for (int n = 0; n < kWidescreenCount; ++n) {
        const auto w = static_cast<Widescreen>(n);
        CAPTURE(n);
        CHECK(app::picture_resolution(classic, window, w) == render::Size{});
        CHECK(app::window_base(classic, w) == render::kClassicSize);
        CHECK_FALSE(app::shape_is_over(classic, w, {1000, 1000}));
    }
    // In full screen it is a part of the resolution.
    platform::Window full({.title = "test", .fullscreen = true});
    full.display().choose_resolution({800, 600});
    CHECK(app::picture_resolution(remake, full, Widescreen::shape_16_9) == render::Size{800, 450});
    CHECK(app::picture_resolution(remake, full, Widescreen::off) == render::Size{800, 600});
}

TEST_CASE("another shape by hand ends the setting, the same one does not (#2934)", "[app][display][shape]") {
    const app::Options remake;
    using enum Widescreen;
    CHECK(app::shape_is_over(remake, off, {1920, 1080}));
    CHECK_FALSE(app::shape_is_over(remake, off, {1000, 750}));
    CHECK(app::shape_is_over(remake, shape_16_9, {1000, 750}));
    CHECK_FALSE(app::shape_is_over(remake, shape_16_9, {1600, 901}));
    CHECK_FALSE(app::shape_is_over(remake, shape_21_9, {3440, 1440}));
    CHECK(app::shape_is_over(remake, shape_32_9, {1920, 1008}));
    for (const Widescreen w : {crisp, fill}) {
        CHECK_FALSE(app::shape_is_over(remake, w, {1000, 750}));
    }
    for (const Widescreen w : {off, shape_16_9, shape_21_9, shape_32_9}) {
        CHECK_FALSE(app::shape_is_over(remake, w, {}));  // nobody has dragged it
        CHECK(platform::has_shape(app::base_size_of(w), app::shape_of(w)));
    }
}
