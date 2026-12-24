// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The remembered window (#535): its file, what wins at a start, old configuration files, and Classic's pure picture.
#include "openmoo2/app/display_store.hpp"

#include <catch2/catch_test_macros.hpp>
#include <fstream>
#include <iterator>
#include <string_view>
#include <vector>

#include "../test_tmp.hpp"
#include "openmoo2/app/app.hpp"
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
    // Saving adds the new setting with its comment and leaves the old line alone.
    const std::string before = "[window]\nfullscreen = false\n";
    const std::string after = update_config(before, parse_config(before).config);
    CHECK(after.find("fullscreen = false\n") != std::string::npos);
    CHECK(after.find("start_as = auto\n") != std::string::npos);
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
