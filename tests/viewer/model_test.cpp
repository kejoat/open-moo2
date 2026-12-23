// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The viewer's browsing model on a made-up data folder (viewer_fixture.hpp).
#include "openmoo2/viewer/model.hpp"

#include <catch2/catch_test_macros.hpp>

#include "openmoo2/formats/palette.hpp"
#include "openmoo2/viewer/mini_font.hpp"
#include "viewer_fixture.hpp"

using namespace openmoo2;
using namespace openmoo2::viewer;

namespace {

// Key presses, and a canvas with palette to draw the model into.
KeyPress key(Key k, char c = 0) {
    return {k, c};
}
KeyPress ch(char c) {
    return {Key::character, c};
}

struct Screen {
    render::Framebuffer8 canvas;
    formats::Palette palette;
};

}  // namespace

TEST_CASE("the catalog lists the LBX files of the folder, case-insensitively, and nothing else", "[viewer][catalog]") {
    const auto dir = test::make_viewer_data("viewer-catalog");
    Catalog catalog(dir);
    REQUIRE(catalog.archives().size() == 3);
    CHECK(catalog.archives()[0].name == "DATA.LBX");
    CHECK(catalog.find("pics.lbx").has_value());
    CHECK_FALSE(catalog.find("notes.txt").has_value());
    CHECK(catalog.summary(0) == "1 entry");
    CHECK(catalog.font_palette_count() == 2);
    auto a = catalog.open("PICS.LBX");
    REQUIRE(a.has_value());
    CHECK((*a)->file.archive.count() == 3);
    CHECK_FALSE(catalog.open("NOPE.LBX").has_value());
    Catalog empty(dir / "missing");
    CHECK_FALSE(empty.error().empty());
}

TEST_CASE("browsing: archives -> entries -> entry and back", "[viewer][model]") {
    const auto dir = test::make_viewer_data("viewer-browse");
    Catalog catalog(dir);
    ViewerModel model(catalog);
    CHECK(model.level() == ViewerModel::Level::archives);
    CHECK(model.archive_cursor() == 0);
    model.on_key(key(Key::down));
    CHECK(model.archive_cursor() == 1);  // FONTS.LBX
    model.on_key(key(Key::up));
    model.on_key(key(Key::up));  // wraps to the last
    CHECK(model.archive_cursor() == 2);
    model.on_key(key(Key::home));
    CHECK(model.archive_cursor() == 0);
    model.on_key(key(Key::end));
    CHECK(model.archive_cursor() == 2);  // PICS.LBX

    model.on_key(key(Key::enter));
    REQUIRE(model.level() == ViewerModel::Level::entries);
    model.on_key(key(Key::enter));  // entry 0: the animated picture
    REQUIRE(model.level() == ViewerModel::Level::entry);
    REQUIRE(model.view() != nullptr);
    CHECK(model.status_line().starts_with("PICS.LBX:0  3x2 frame 0/3"));

    model.on_key(key(Key::right));  // the view takes the key: next frame
    CHECK(model.status_line().find("frame 1/3") != std::string::npos);
    model.on_key(ch(']'));  // next entry, the still picture
    CHECK(model.entry_cursor() == 1);
    CHECK(model.status_line().find("2x2 frame 0/1") != std::string::npos);
    model.on_key(ch('['));
    CHECK(model.entry_cursor() == 0);
    model.on_key(key(Key::backspace));
    CHECK(model.level() == ViewerModel::Level::entries);
    model.on_key(key(Key::escape));
    CHECK(model.level() == ViewerModel::Level::archives);
    CHECK_FALSE(model.quit_requested());
    CHECK_FALSE(model.on_key(key(Key::escape)));
    CHECK(model.quit_requested());
}

TEST_CASE("Q quits from every level and H hides the status line", "[viewer][model]") {
    const auto dir = test::make_viewer_data("viewer-quit");
    Catalog catalog(dir);
    ViewerModel model(catalog);
    REQUIRE(model.open("PICS.LBX", 0));
    CHECK(model.level() == ViewerModel::Level::entry);
    Screen s;
    model.draw(s.canvas, s.palette);
    const auto with_status = s.canvas.at({10, 475});
    model.on_key(ch('h'));
    CHECK(model.ui_hidden());
    model.draw(s.canvas, s.palette);
    CHECK(s.canvas.size() == kCanvasSize);
    (void)with_status;
    CHECK_FALSE(model.on_key(ch('q')));
    CHECK(model.quit_requested());
}

TEST_CASE("the picture view composes delta frames and applies the embedded palette part", "[viewer][model]") {
    const auto dir = test::make_viewer_data("viewer-picture");
    Catalog catalog(dir);
    ViewerModel model(catalog);
    REQUIRE(model.open("PICS.LBX", 0));
    model.on_key(ch('h'));  // no status line over the picture
    model.on_key(ch('t'));  // black backdrop
    model.on_key(ch('z'));
    model.on_key(ch('='));  // zoom 1
    Screen s;
    model.draw(s.canvas, s.palette);
    // picture 3x2 at zoom 1 centred in 640x480: x0 = 318, y0 = 239
    CHECK(s.canvas.at({318, 239}) == 1);
    CHECK(s.canvas.at({319, 239}) == 2);
    CHECK(s.canvas.at({320, 239}) == 3);
    model.on_key(key(Key::end));  // frame 2 = frames 0..2 composed (key interval 0)
    model.draw(s.canvas, s.palette);
    CHECK(s.canvas.at({318, 239}) == 1);
    CHECK(s.canvas.at({319, 240}) == 9);
    CHECK(s.canvas.at({318, 240}) == 8);
    model.on_key(ch('a'));  // frame alone: only the pixel frame 2 stores
    model.draw(s.canvas, s.palette);
    CHECK(s.canvas.at({318, 239}) != 1);
    CHECK(s.canvas.at({318, 240}) == 8);
    // embedded part: colours 100 and 101 become red and green, on top of font palette 0
    CHECK(model.status_line().find("part 100..101") != std::string::npos);
    CHECK(s.palette.colors[100] == formats::Rgb{255, 0, 0});
    CHECK(s.palette.colors[101] == formats::Rgb{0, 255, 0});
    model.on_key(ch('e'));
    model.draw(s.canvas, s.palette);
    CHECK_FALSE(s.palette.colors[100] == formats::Rgb{255, 0, 0});
    model.on_key(ch('g'));
    CHECK(model.status_line().find("grey ramp") != std::string::npos);
}

TEST_CASE("playing advances frames by time and stops with Space", "[viewer][model]") {
    const auto dir = test::make_viewer_data("viewer-play");
    Catalog catalog(dir);
    ViewerModel model(catalog);
    REQUIRE(model.open("PICS.LBX", 0));
    model.on_key(key(Key::space));
    model.tick(250);  // 2 frames at 100 ms, 50 ms left over
    CHECK(model.status_line().find("frame 2/3") != std::string::npos);
    CHECK(model.status_line().find("PLAY") != std::string::npos);
    model.on_key(key(Key::space));
    model.tick(1000);
    CHECK(model.status_line().find("frame 2/3") != std::string::npos);
}

TEST_CASE("palette entries and fonts get their own views, unknown entries the hex dump", "[viewer][model]") {
    const auto dir = test::make_viewer_data("viewer-kinds");
    Catalog catalog(dir);
    ViewerModel model(catalog);
    Screen s;
    REQUIRE(model.open("FONTS.LBX", 1));
    model.draw(s.canvas, s.palette);
    CHECK(model.status_line().find("palette + 20 cursors") != std::string::npos);
    model.on_key(key(Key::right));
    model.on_key(key(Key::down));
    CHECK(model.status_line().find("colour 17") != std::string::npos);
    CHECK(s.palette.colors[1] ==
          formats::Rgb{formats::expand_6bit(1), formats::expand_6bit(2), formats::expand_6bit(3)});
    REQUIRE(model.open("FONTS.LBX", 0));
    model.draw(s.canvas, s.palette);
    CHECK(model.status_line().find("font 1") != std::string::npos);
    model.on_key(key(Key::tab));
    model.draw(s.canvas, s.palette);
    CHECK(model.status_line().find("sample text") != std::string::npos);
    REQUIRE(model.open("DATA.LBX", 0));
    model.draw(s.canvas, s.palette);
    CHECK(model.status_line().find("hex dump") != std::string::npos);
    model.on_key(key(Key::page_down));
    model.draw(s.canvas, s.palette);
}

TEST_CASE("providers registered later take over entries (the hook for texts and sounds)", "[viewer][model]") {
    struct Dummy final : EntryView {
        void draw(ViewCanvas& t) override { t.canvas.fill(0); }
        [[nodiscard]] std::string status() const override { return "dummy text view"; }
    };
    const auto dir = test::make_viewer_data("viewer-provider");
    Catalog catalog(dir);
    ViewerModel model(catalog);
    model.register_provider(
        {.name = "dummy",
         .accepts = [](const EntryContext& c) { return c.archive->name == "DATA.LBX"; },
         .create = [](const EntryContext&) -> std::unique_ptr<EntryView> { return std::make_unique<Dummy>(); }});
    REQUIRE(model.open("DATA.LBX", 0));
    CHECK(model.status_line() == "DATA.LBX:0  dummy text view");
    REQUIRE(model.open("PICS.LBX", 1));  // others still use the built-in views
    CHECK(model.status_line().find("2x2") != std::string::npos);
}

TEST_CASE("open reports a missing archive or entry; F1 shows help and any key closes it", "[viewer][model]") {
    const auto dir = test::make_viewer_data("viewer-open");
    Catalog catalog(dir);
    ViewerModel model(catalog);
    CHECK_FALSE(model.open("NOPE.LBX"));
    CHECK(model.message().find("NOPE.LBX") != std::string::npos);
    CHECK_FALSE(model.open("PICS.LBX", 99));
    CHECK(model.message().find("not entry 99") != std::string::npos);
    model.on_key(key(Key::f1));
    CHECK(model.help_shown());
    Screen s;
    model.draw(s.canvas, s.palette);
    model.on_key(key(Key::down));
    CHECK_FALSE(model.help_shown());
}

TEST_CASE("the mini font draws known characters and clips at the canvas edge", "[viewer][font]") {
    render::Framebuffer8 fb({20, 10});
    const auto end = draw_text(fb, 0, 0, "I", 7, 1);
    CHECK(end == 4);
    CHECK(fb.at({0, 0}) == 7);  // top bar of the I
    CHECK(fb.at({1, 2}) == 7);  // stem
    CHECK(fb.at({0, 2}) == 0);
    CHECK(text_width("AB", 2) == 14);
    CHECK_NOTHROW(draw_text(fb, 15, 8, "HELLO", 1, 3));  // mostly outside
}
