// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The viewer's command line and its window loop, run headless on a made-up data folder.
#include "openmoo2/viewer/run.hpp"

#include <catch2/catch_test_macros.hpp>
#include <fstream>

#include "openmoo2/viewer/png.hpp"
#include "viewer_fixture.hpp"

using namespace openmoo2;
using namespace openmoo2::viewer;

namespace {
// Parses the viewer's command line.
ViewerParse parse(std::vector<std::string_view> args) {
    return parse_viewer_options(args);
}
}  // namespace

TEST_CASE("command line: options, scripted keys and errors that name the argument", "[viewer][run]") {
    const auto ok = parse({"--data", "d", "--open", "PICS.LBX:2", "--headless", "--keys", "enter,right,p", "--frames",
                           "5", "--window", "800x600", "--snap", "x.png"});
    REQUIRE(ok.error.empty());
    CHECK(ok.options.open_archive == "PICS.LBX");
    CHECK(ok.options.open_entry == 2);
    CHECK(ok.options.headless);
    CHECK(ok.options.keys.size() == 3);
    CHECK(ok.options.frames == 5);
    CHECK(ok.options.window_size == render::Size{800, 600});

    CHECK(parse({"--keys", "enter,sideways"}).error.find("sideways") != std::string::npos);
    CHECK(parse({"--open"}).error.find("needs a value") != std::string::npos);
    CHECK(parse({"--open", "A:x"}).error.find("A:x") != std::string::npos);
    CHECK(parse({"--frames", "0"}).error.find("positive") != std::string::npos);
    CHECK(parse({"--bogus"}).error.find("--bogus") != std::string::npos);
    CHECK(parse({"--compose", "s.txt"}).error.find("--out") != std::string::npos);
    CHECK(parse({"--out", "a.png"}).error.find("--compose") != std::string::npos);
    CHECK(parse({"--compose", "s.txt", "--out", "a.png", "--diff", "d.png"}).error.find("--compare") !=
          std::string::npos);
    CHECK(parse({"--help"}).options.show_help);
}

TEST_CASE("is_inside tells whether a path lies within a folder", "[viewer][run]") {
    const auto base = test::unique_root("viewer-inside");
    CHECK(is_inside(base / "a" / "b.png", base));
    CHECK(is_inside(base, base));
    CHECK_FALSE(is_inside(base.parent_path() / "other.png", base));
    CHECK_FALSE(is_inside(base.string() + "-sibling/x.png", base));
}

TEST_CASE("the window loop runs headless, follows scripted keys and writes the canvas as PNG", "[viewer][run]") {
    const auto dir = test::make_viewer_data("viewer-window");
    const auto work = test::unique_root("viewer-window-out");
    std::filesystem::create_directories(work);
    ViewerOptions o;
    o.data_dir = dir;
    o.headless = true;
    o.window_size = {640, 480};
    o.vsync = false;
    o.open_archive = "PICS.LBX";
    o.keys = {{Key::enter, 0}, {Key::right, 0}};
    o.snap = work / "snap.png";
    REQUIRE(run_window(o) == 0);
    std::ifstream in(o.snap, std::ios::binary);
    const std::vector<std::uint8_t> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    const auto img = decode_png(bytes);
    REQUIRE(img.has_value());
    CHECK(img->width == 640);
    CHECK(img->height == 480);

    ViewerOptions inside = o;
    inside.snap = dir / "snap.png";  // never into the data folder
    CHECK(run_window(inside) == 2);
    ViewerOptions missing = o;
    missing.open_archive = "NOPE.LBX";
    CHECK(run_window(missing) == 1);
    ViewerOptions empty = o;
    empty.data_dir = work / "nothing-here";
    CHECK(run_window(empty) == 1);
}
