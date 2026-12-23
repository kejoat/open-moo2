// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Usability fixes of issue #59: wrapped status line, help per view, headless play, snap after quit, name hints.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <fstream>

#include "openmoo2/viewer/model.hpp"
#include "openmoo2/viewer/png.hpp"
#include "openmoo2/viewer/run.hpp"
#include "openmoo2/viewer/wrap.hpp"
#include "viewer_fixture.hpp"

using namespace openmoo2;
using namespace openmoo2::viewer;

namespace {

// Key presses.
KeyPress key(Key k) {
    return {k, 0};
}
KeyPress ch(char c) {
    return {Key::character, c};
}

// The whole file, a search in lines and options for a run without a window.
std::vector<std::uint8_t> read_file(const std::filesystem::path& p) {
    std::ifstream in(p, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

bool mentions(const std::vector<std::string>& lines, std::string_view word) {
    return std::ranges::any_of(lines, [&](const std::string& l) { return l.find(word) != std::string::npos; });
}

ViewerOptions headless_options(const std::filesystem::path& dir) {
    ViewerOptions o;
    o.data_dir = dir;
    o.headless = true;
    o.window_size = {640, 480};
    o.vsync = false;
    o.open_archive = "PICS.LBX";
    return o;
}

}  // namespace

TEST_CASE("word wrapping cuts at spaces, cuts over-long words and measures with the caller's function",
          "[viewer][wrap]") {
    CHECK(wrap_chars("", 10).empty());
    CHECK(wrap_chars("abc def ghi", 7) == std::vector<std::string>{"abc def", "ghi"});
    CHECK(wrap_chars("  a   b  ", 10) == std::vector<std::string>{"a b"});
    CHECK(wrap_chars("abcdefghij", 4) == std::vector<std::string>{"abcd", "efgh", "ij"});
    // pixel widths: every character 3 wide, so 3 characters per 9 pixels
    const auto lines = wrap_words("ab cd ef", 9, [](std::string_view s) { return s.size() * 3; });
    CHECK(lines == std::vector<std::string>{"ab", "cd", "ef"});
}

TEST_CASE("a long status line wraps onto more lines instead of being cut off", "[viewer][status]") {
    struct Long final : EntryView {
        void draw(ViewCanvas& t) override {
            t.palette = ui_palette();
            t.canvas.fill(0);
        }
        [[nodiscard]] std::string status() const override {
            return "one two three four five six seven eight nine ten eleven twelve thirteen fourteen fifteen sixteen "
                   "seventeen eighteen nineteen twenty";
        }
    };
    const auto dir = test::make_viewer_data("viewer-status");
    Catalog catalog(dir);
    ViewerModel model(catalog);
    model.register_provider(
        {.name = "long",
         .accepts = [](const EntryContext& c) { return c.archive->name == "DATA.LBX"; },
         .create = [](const EntryContext&) -> std::unique_ptr<EntryView> { return std::make_unique<Long>(); }});
    REQUIRE(model.open("DATA.LBX", 0));
    const auto lines = model.status_lines();
    REQUIRE(lines.size() >= 2);
    CHECK(lines.size() <= kStatusMaxLines);
    for (const std::string& l : lines) {
        CHECK(l.size() <= kStatusLineChars);
    }
    CHECK(lines.front().starts_with("DATA.LBX:0 one two"));
    CHECK(model.status_height() == 2 + kStatusLineHeight * static_cast<std::int32_t>(lines.size()));
    // the bar grows upwards: the last pixel row of the canvas belongs to the bar, text is drawn on every line
    render::Framebuffer8 canvas(kCanvasSize);
    formats::Palette palette;
    model.draw(canvas, palette);
    for (std::size_t i = 0; i < lines.size(); ++i) {
        const std::int32_t top = kCanvasSize.h - model.status_height() + 2 + static_cast<std::int32_t>(i) * 10;
        bool lit = false;
        for (std::int32_t y = top; y < top + 10 && !lit; ++y) {
            for (std::int32_t x = 0; x < 640 && !lit; ++x) {
                lit = canvas.at({x, y}) != canvas.at({639, y});
            }
        }
        CHECK(lit);
    }
    // the real picture status with every flag stays within the limits too
    REQUIRE(model.open("PICS.LBX", 0));
    model.on_key(key(Key::space));
    model.on_key(ch('a'));
    for (const std::string& l : model.status_lines()) {
        CHECK(l.size() <= kStatusLineChars);
    }
}

TEST_CASE("F1 lists the keys of the current view, every line fits the overlay", "[viewer][help]") {
    const auto dir = test::make_viewer_data("viewer-help");
    Catalog catalog(dir);
    ViewerModel model(catalog);
    CHECK(mentions(model.help_lines(), "ARCHIVE LIST"));
    REQUIRE(model.open("PICS.LBX", 0));
    CHECK(mentions(model.help_lines(), "PICTURE"));
    CHECK(mentions(model.help_lines(), "plus"));
    CHECK(mentions(model.help_lines(), "minus"));
    CHECK(mentions(model.help_lines(), "Space"));
    for (const std::string& l : model.help_lines()) {
        CHECK(l.size() <= 74);
    }
    REQUIRE(model.open("FONTS.LBX", 1));
    CHECK(mentions(model.help_lines(), "PALETTE ENTRY"));
    CHECK(mentions(model.help_lines(), "cursor"));
    REQUIRE(model.open("FONTS.LBX", 0));
    CHECK(mentions(model.help_lines(), "FONT FILE"));
    CHECK(mentions(model.help_lines(), "Tab"));
    CHECK(mentions(model.help_lines(), "PgUp"));
    REQUIRE(model.open("DATA.LBX", 0));
    CHECK(mentions(model.help_lines(), "HEX DUMP"));
    REQUIRE(model.open("DATA.LBX"));
    CHECK(mentions(model.help_lines(), "ENTRY LIST"));
    for (const std::string& l : model.help_lines()) {
        CHECK(l.size() <= 74);
    }
    // F1 draws the overlay with the same lines and any key closes it
    render::Framebuffer8 canvas(kCanvasSize);
    formats::Palette palette;
    model.on_key(key(Key::f1));
    CHECK(model.help_shown());
    model.draw(canvas, palette);
    model.on_key(ch('x'));
    CHECK_FALSE(model.help_shown());
}

TEST_CASE("headless play advances one animation step per rendered frame", "[viewer][run]") {
    const auto dir = test::make_viewer_data("viewer-headless-play");
    const auto work = test::unique_root("viewer-headless-play-out");
    std::filesystem::create_directories(work);
    const auto snap = [&](bool play, std::int64_t frames, const char* name) {
        ViewerOptions o = headless_options(dir);
        o.keys = {key(Key::enter)};
        if (play) {
            o.keys.push_back(key(Key::space));
        }
        o.frames = frames;
        o.snap = work / name;
        REQUIRE(run_window(o) == 0);
        return read_file(o.snap);
    };
    const auto still1 = snap(false, 1, "still1.png");
    const auto still2 = snap(false, 2, "still2.png");
    const auto play1 = snap(true, 1, "play1.png");
    const auto play2 = snap(true, 2, "play2.png");
    CHECK(still1 == still2);  // nothing moves without Space
    CHECK(play1 != still1);   // the first rendered frame already shows frame 1
    CHECK(play2 != play1);    // and each further frame the next one
}

TEST_CASE("snap after the keys quit the program writes the last visible canvas", "[viewer][run]") {
    const auto dir = test::make_viewer_data("viewer-snap-quit");
    const auto work = test::unique_root("viewer-snap-quit-out");
    std::filesystem::create_directories(work);
    ViewerOptions o = headless_options(dir);
    o.keys = {key(Key::escape), key(Key::escape)};  // entries -> archives -> quit
    o.snap = work / "quit.png";
    REQUIRE(run_window(o) == 0);
    const auto img = decode_png(read_file(o.snap));
    REQUIRE(img.has_value());
    CHECK(std::ranges::any_of(img->rgb, [](std::uint8_t v) { return v != 0; }));  // the archive list, not black

    ViewerOptions q = headless_options(dir);
    q.keys = {key(Key::enter), key(Key::enter), ch('q')};
    q.snap = work / "q.png";
    REQUIRE(run_window(q) == 0);
    const auto img2 = decode_png(read_file(q.snap));
    REQUIRE(img2.has_value());
    CHECK(std::ranges::any_of(img2->rgb, [](std::uint8_t v) { return v != 0; }));
}

TEST_CASE("unknown archive names get the nearest names as a hint", "[viewer][catalog]") {
    const auto dir = test::make_viewer_data("viewer-hints");
    Catalog catalog(dir);
    CHECK(catalog.similar_names("PIC.LBX", 3) == std::vector<std::string>{"PICS.LBX"});
    CHECK(catalog.similar_names("pcis", 3) == std::vector<std::string>{"PICS.LBX"});   // two swapped letters
    CHECK(catalog.similar_names("FONT", 3) == std::vector<std::string>{"FONTS.LBX"});  // prefix
    CHECK(catalog.similar_names("QQQQQQQQ.LBX", 3).empty());
    CHECK(catalog.similar_names("", 3).empty());

    ViewerModel model(catalog);
    CHECK_FALSE(model.open("FONT.LBX"));
    CHECK(model.message().find("did you mean FONTS.LBX?") != std::string::npos);
    CHECK_FALSE(model.open("QQQQQQQQ.LBX"));
    CHECK(model.message().find("did you mean") == std::string::npos);
    auto a = catalog.open("PIC.LBX");
    REQUIRE_FALSE(a.has_value());
    CHECK(a.error().find("did you mean PICS.LBX?") != std::string::npos);
    CHECK(did_you_mean({"A", "B", "C"}) == "; did you mean A, B or C?");
    CHECK(did_you_mean({}).empty());
}

TEST_CASE("the font sample view draws with a style on a narrow wrap without failing", "[viewer][font]") {
    const auto dir = test::make_viewer_data("viewer-font-wrap");
    Catalog catalog(dir);
    ViewerModel model(catalog);
    REQUIRE(model.open("FONTS.LBX", 0));
    model.on_key(key(Key::tab));
    for (int style = 0; style < 6; ++style) {
        model.on_key(key(Key::down));
        render::Framebuffer8 canvas(kCanvasSize);
        formats::Palette palette;
        model.draw(canvas, palette);
    }
    CHECK(model.status_line().find("sample text") != std::string::npos);
}
