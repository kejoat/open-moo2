// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Scripted input (--input-script, --snap-at): the parser and a data-free headless run of the test picture.
#include "openmoo2/app/input_script.hpp"

#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <string_view>
#include <tuple>

#include "../test_tmp.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/platform/window.hpp"

using namespace openmoo2;

namespace {
// Writes a script file; the parser's error for a text.
void write_text(const std::filesystem::path& p, const std::string& text) {
    std::ofstream(p, std::ios::binary) << text;
}
std::string error_of(std::string_view text) {
    const auto r = app::parse_input_script(text, "s.txt");
    REQUIRE_FALSE(r);
    return r.error();
}
// The rule tables of these sources: a program in a build folder elsewhere would find those of another checkout.
std::string own_rules() {
    return (std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules").string();
}

}  // namespace

TEST_CASE("input script: press and release are the two halves of a click", "[app][input-script]") {
    const auto s = app::parse_input_script("at 1 press 5 6\nat 3 release 7 8 right\n", "s.txt");
    REQUIRE(s);
    using Type = ui::InputEvent::Type;
    REQUIRE(s->events.size() == 4);
    CHECK(s->events[0].event.type == Type::mouse_move);
    CHECK(s->events[1].event.type == Type::mouse_down);
    CHECK(s->events[2].event.type == Type::mouse_move);
    CHECK(s->events[3].event.type == Type::mouse_up);
    CHECK(s->events[3].event.button == ui::MouseButton::right);
    CHECK(s->events[3].tick == 3);
}

TEST_CASE("input script: keys, clicks and moves are parsed in tick order", "[app][input-script]") {
    const auto r = app::parse_input_script(
        "# comment\n\nat 5 key escape\nat 2 click 10 20 right  # trailing\nat 2 key shift+a\nat 3 move 639 479\nat 4 "
        "key f12\n",
        "s.txt");
    REQUIRE(r);
    const auto& e = r->events;
    REQUIRE(e.size() == 7);
    CHECK(e[0].tick == 2);
    CHECK(e[0].event.type == ui::InputEvent::Type::mouse_move);
    CHECK(e[0].event.pos == render::Point{10, 20});
    CHECK(e[1].event.type == ui::InputEvent::Type::mouse_down);
    CHECK(e[1].event.button == ui::MouseButton::right);
    CHECK(e[2].event.type == ui::InputEvent::Type::mouse_up);
    CHECK(e[3].event.key == ui::Key::character);  // file order inside tick 2: the click first, then the key
    CHECK(e[3].event.character == 'a');
    CHECK(e[3].event.shift);
    CHECK(e[4].event.type == ui::InputEvent::Type::mouse_move);
    CHECK(e[5].event.key == ui::Key::function);
    CHECK(e[5].event.number == 12);
    CHECK(e[6].tick == 5);
    CHECK(e[6].event.key == ui::Key::escape);
}

TEST_CASE("input script: the keys of the number pad and Num Lock (#810)", "[app][input-script]") {
    namespace k = platform::keys;
    const auto r = app::parse_input_script(
        "at 1 key pad_7\nat 2 numlock off\nat 3 key pad_7\nat 4 key pad_0\nat 5 numlock on\nat 6 key shift+pad_point\n"
        "at 7 key alt+pad_enter\nat 8 key ctrl+pad_plus\nat 9 key pad_divide\n",
        "s.txt");
    REQUIRE(r);
    struct Want {
        std::uint32_t key;
        std::uint8_t mods;
        bool num_lock;
    };
    const Want want[] = {{k::keypad_1 + 6, 0, true},
                         {k::keypad_1 + 6, 0, false},
                         {k::keypad_0, 0, false},
                         {k::keypad_point, platform::kModShift, true},
                         {k::keypad_enter, platform::kModAlt, true},
                         {k::keypad_plus, platform::kModCtrl, true},
                         {k::keypad_divide, 0, true}};
    REQUIRE(r->events.size() == std::size(want));
    for (std::size_t i = 0; i < std::size(want); ++i) {
        CAPTURE(i);
        CHECK(r->events[i].pad_key == want[i].key);
        CHECK(r->events[i].pad_modifiers == want[i].mods);
        CHECK(r->events[i].num_lock == want[i].num_lock);
    }
    // A key above the letters is no pad key; wrong names and words are errors.
    CHECK(app::parse_input_script("at 1 key 7\n", "s.txt")->events[0].pad_key == 0);
    for (const char* bad : {"at 1 key pad_10\n", "at 1 key pad_\n", "at 1 numlock\n", "at 1 numlock yes\n",
                            "at 1 shift\n", "at 1 shift down\n"}) {
        CAPTURE(bad);
        CHECK_FALSE(app::parse_input_script(bad, "s.txt"));
    }
}

TEST_CASE("input script: typed characters (#874)", "[app][input-script]") {
    const auto r = app::parse_input_script("at 3 text *(\xC3\x84\nat 4 text U+0023\nat 5 text U\n", "s.txt");
    REQUIRE(r);
    std::vector<std::uint32_t> got;
    for (const auto& e : r->events) {
        got.push_back(e.character);
        CHECK(e.unseen());
        CHECK(e.pad_key == 0);
    }
    CHECK(got == std::vector<std::uint32_t>{'*', '(', 0xC4, 0x23, 'U'});
    CHECK(r->events[2].tick == 3);
    CHECK_FALSE(app::parse_input_script("at 3 key a\n", "s.txt")->events[0].unseen());
    for (const char* bad :
         {"at 1 text\n", "at 1 text a b\n", "at 1 text U+\n", "at 1 text U+19\n", "at 1 text \xC3\n"}) {
        CAPTURE(bad);
        CHECK_FALSE(app::parse_input_script(bad, "s.txt"));
    }
}

TEST_CASE("input script: a click at a pixel of the window (#454)", "[app][input-script]") {
    const auto r = app::parse_input_script("at 7 window_click 2559 1439\n", "s.txt");
    REQUIRE(r);
    REQUIRE(r->events.size() == 1);
    CHECK(r->events[0].tick == 7);
    CHECK(r->events[0].in_window == render::Point{2559, 1439});
    CHECK(r->events[0].unseen());
    CHECK(error_of("at 1 window_click 5\n") == "s.txt:1: 'window_click' takes x y");
    CHECK(error_of("at 1 window_click -1 5\n").starts_with("s.txt:1: x must be a whole number"));
}

TEST_CASE("input script: the signs that are keys of the original (#1387)", "[app][input-script]") {
    for (const char c : std::string_view{"<>,./+-"}) {
        const auto r = app::parse_input_script(std::string{"at 1 key "} + c + "\n", "s.txt");
        INFO(c);
        REQUIRE(r);
        REQUIRE(r->events.size() == 1);
        CHECK(r->events[0].event.key == ui::Key::character);
        CHECK(r->events[0].event.character == c);
    }
}

TEST_CASE("input script: errors name file, line and value", "[app][input-script]") {
    CHECK(error_of("at 1 key escape\nat x key escape\n") == "s.txt:2: tick must be a whole number >= 0, got 'x'");
    CHECK(error_of("at 1 key f13\n").starts_with("s.txt:1: unknown key 'f13'"));
    CHECK(error_of("at 1 click 640 0\n") == "s.txt:1: x must be a whole number 0..639, got '640'");
    CHECK(error_of("at 1 click 0 480\n") == "s.txt:1: y must be a whole number 0..479, got '480'");
    CHECK(error_of("at 1 click 0 0 up\n") == "s.txt:1: button must be left, right or middle, got 'up'");
    CHECK(error_of("at 1 jump\n").starts_with("s.txt:1: unknown command 'jump'"));
    CHECK(error_of("hello\n").starts_with("s.txt:1: expected 'at <tick>"));
    CHECK(error_of("at 1\n").starts_with("s.txt:1: expected 'at <tick>"));
    CHECK(error_of("at 1 key\n") == "s.txt:1: 'key' takes one key name");
    CHECK(error_of("at 1 key a b\n") == "s.txt:1: 'key' takes one key name");
}

TEST_CASE("input script: close is a command of its own (#576)", "[app][input-script]") {
    const auto s = app::parse_input_script("at 9 close\nat 2 key escape\n", "s.txt");
    REQUIRE(s);
    REQUIRE(s->events.size() == 2);
    CHECK_FALSE(s->events[0].close_window);
    CHECK(s->events[1].close_window);
    CHECK(s->events[1].tick == 9);
    CHECK(s->closes_window());
    CHECK_FALSE(app::parse_input_script("at 2 key escape\n", "s.txt")->closes_window());
    CHECK(error_of("at 1 close now\n") == "s.txt:1: 'close' takes nothing more");
}

TEST_CASE("input script: window gives the window another size (#625)", "[app][input-script]") {
    const auto s = app::parse_input_script("at 2 key escape\nat 9 window 1920 1200\n", "s.txt");
    REQUIRE(s);
    REQUIRE(s->events.size() == 2);
    CHECK(s->events[0].window == render::Size{});
    CHECK(s->events[1].window == render::Size{1920, 1200});
    CHECK(s->resizes_window());
    CHECK_FALSE(app::parse_input_script("at 2 key escape\n", "s.txt")->resizes_window());
    CHECK(error_of("at 1 window 1920\n") == "s.txt:1: 'window' takes its width and height");
    for (const char* bad : {"319 240", "320 239", "x 480", "640 99999"}) {
        CAPTURE(bad);
        CHECK(error_of(std::string{"at 1 window "} + bad + "\n").starts_with("s.txt:1: the window's size must be"));
    }
}

TEST_CASE("input script: minimise hides the window and brings it back (#1852)", "[app][input-script]") {
    const auto s = app::parse_input_script("at 2 minimise on\nat 9 minimise off\n", "s.txt");
    REQUIRE(s);
    REQUIRE(s->events.size() == 2);
    CHECK(s->events[0].minimise == std::optional{true});
    CHECK(s->events[1].minimise == std::optional{false});
    CHECK(s->resizes_window());  // only in runs without a visible window
    CHECK(error_of("at 1 minimise\n") == "s.txt:1: 'minimise' takes on or off");
}

TEST_CASE("input script: a missing file is an error naming it", "[app][input-script]") {
    const auto r = app::load_input_script("no-such-script.txt");
    REQUIRE_FALSE(r);
    CHECK(r.error().find("no-such-script.txt") != std::string::npos);
}

TEST_CASE("headless run of the test picture: scripted Escape ends it, screenshots at ticks", "[app][input-script]") {
    const auto dir = test::unique_root("openmoo2-input-script");
    std::filesystem::create_directories(dir);
    write_text(dir / "script.txt", "at 3 key escape\n");
    app::Options o;
    o.rules_dir = own_rules();
    o.headless = true;
    o.mute = true;
    o.skip_intro = true;
    o.window_size = {1280, 960};
    o.input_script = (dir / "script.txt").string();
    o.snap_at = {{1, (dir / "t1.png").string()}, {50, (dir / "t50.png").string()}};
    o.frames = 100;
    CHECK(app::run(o) == 0);
    CHECK(std::filesystem::exists(dir / "t1.png"));
    CHECK(std::filesystem::file_size(dir / "t1.png") > 100);
    CHECK_FALSE(std::filesystem::exists(dir / "t50.png"));  // the program had quit at tick 3
}

// The data have archives, but not the one of the main menu.
TEST_CASE("headless run with a game that has no main menu says so instead of the test picture (#1442)",
          "[app][input-script]") {
    const auto dir = test::unique_root("openmoo2-no-menu");
    std::filesystem::create_directories(dir / "data");
    write_text(dir / "script.txt", "at 9 key escape\n");
    const auto picture = [&dir](const std::string& name, bool with_data) {
        app::Options o;
        o.rules_dir = own_rules();
        o.headless = true;
        o.mute = true;
        o.skip_intro = true;
        o.window_size = {640, 480};
        o.data_dir = (dir / "data").string();
        if (with_data) {
            write_text(dir / "data" / "FONTS.LBX", std::string("\0\0\xAD\xFE\0\0\0\0\x0C\0\0\0", 12));
        }
        o.input_script = (dir / "script.txt").string();
        o.snap_at = {{5, (dir / name).string()}, {50, (dir / "late.png").string()}};
        o.frames = 100;
        CHECK(app::run(o) == 0);
        std::ifstream in(dir / name, std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    };
    const std::string test_picture = picture("none.png", false);
    const std::string told = picture("menu.png", true);
    CHECK(test_picture.size() > 100);
    CHECK(told.size() > 100);
    CHECK(told != test_picture);
    CHECK_FALSE(std::filesystem::exists(dir / "late.png"));  // Escape ends it
}

TEST_CASE("headless run without --frames ends after the last scripted tick", "[app][input-script]") {
    const auto dir = test::unique_root("openmoo2-input-script2");
    std::filesystem::create_directories(dir);
    write_text(dir / "script.txt", "at 2 move 5 5\n");
    app::Options o;
    o.rules_dir = own_rules();
    o.headless = true;
    o.mute = true;
    o.skip_intro = true;
    o.window_size = {640, 480};
    o.input_script = (dir / "script.txt").string();
    o.snap_at = {{4, (dir / "t4.png").string()}};
    CHECK(app::run(o) == 0);
    CHECK(std::filesystem::exists(dir / "t4.png"));
}

TEST_CASE("options: --input-script and --snap-at need --headless", "[app][input-script]") {
    const std::vector<std::string_view> ok{"--headless", "--input-script", "s.txt", "--snap-at", "3",
                                           "a.png",      "--snap-at",      "9",     "b.png"};
    const auto r = app::parse_options(ok);
    REQUIRE(r.error.empty());
    CHECK(r.options.input_script == "s.txt");
    REQUIRE(r.options.snap_at.size() == 2);
    CHECK(r.options.snap_at[1] == std::pair<std::int64_t, std::string>{9, "b.png"});
    const std::vector<std::string_view> no_headless{"--snap-at", "3", "a.png"};
    CHECK(app::parse_options(no_headless).error.find("--headless") != std::string::npos);
    const std::vector<std::string_view> bad{"--headless", "--snap-at", "x", "a.png"};
    CHECK(app::parse_options(bad).error == "--snap-at needs a tick >= 0 and a file, got tick 'x'");
    const std::vector<std::string_view> missing{"--headless", "--snap-at", "3"};
    CHECK_FALSE(app::parse_options(missing).error.empty());
}

TEST_CASE("options: --snap-pointer needs a snapshot option", "[app][input-script]") {
    const std::vector<std::string_view> ok{"--headless", "--snap-pointer", "--snap-at", "3", "a.png"};
    const auto r = app::parse_options(ok);
    REQUIRE(r.error.empty());
    CHECK(r.options.snap_pointer);
    const std::vector<std::string_view> alone{"--headless", "--snap-pointer"};
    CHECK(app::parse_options(alone).error.find("--snap") != std::string::npos);
    CHECK_FALSE(
        app::parse_options(std::vector<std::string_view>{"--headless", "--snap", "a.png"}).options.snap_pointer);
}

TEST_CASE("headless run with --snap-pointer still writes the test picture (no pointer images there)",
          "[app][input-script]") {
    const auto dir = test::unique_root("openmoo2-snap-pointer");
    std::filesystem::create_directories(dir);
    write_text(dir / "script.txt", "at 1 move 100 100\n");
    app::Options o;
    o.rules_dir = own_rules();
    o.headless = true;
    o.mute = true;
    o.skip_intro = true;
    o.window_size = {640, 480};
    o.input_script = (dir / "script.txt").string();
    o.snap_pointer = true;
    o.snap_at = {{3, (dir / "p.png").string()}};
    CHECK(app::run(o) == 0);
    CHECK(std::filesystem::file_size(dir / "p.png") > 100);
}

TEST_CASE("input script: wheel takes a position and rows", "[app][input_script]") {
    auto ok = app::parse_input_script("at 3 wheel 100 200 -2\nat 5 wheel 10 20 1\n", "t.txt");
    REQUIRE(ok);
    REQUIRE(ok->events.size() == 2);
    CHECK(ok->events[0].event.type == ui::InputEvent::Type::mouse_wheel);
    CHECK(ok->events[0].event.pos.x == 100);
    CHECK(ok->events[0].event.pos.y == 200);
    CHECK(ok->events[0].event.wheel == -2);
    CHECK(ok->events[0].event.button == ui::MouseButton::middle);  // screens that look for left button events skip it
    CHECK(ok->events[1].event.wheel == 1);
    CHECK_FALSE(app::parse_input_script("at 3 wheel 100 200 0\n", "t.txt"));
    CHECK_FALSE(app::parse_input_script("at 3 wheel 100 200\n", "t.txt"));
    CHECK_FALSE(app::parse_input_script("at 3 wheel 100 200 x\n", "t.txt"));
}

TEST_CASE("input script: positions up to the size of a wide canvas", "[app][input_script][wide]") {
    CHECK_FALSE(app::parse_input_script("at 1 click 900 100\n", "t.txt"));
    const auto ok = app::parse_input_script("at 1 click 900 100\n", "t.txt", {960, 480});
    REQUIRE(ok);
    CHECK(ok->events.back().event.pos == render::Point{900, 100});
    const auto bad = app::parse_input_script("at 1 click 960 100\n", "t.txt", {960, 480});
    REQUIRE_FALSE(bad);
    CHECK(bad.error().find("0..959") != std::string::npos);
}

TEST_CASE("input script: the German keys come as the platform reports them", "[app][input-script]") {
    const auto script = app::parse_input_script("at 1 key shift+\xC3\xA4\nat 2 key \xC3\x9F\n", "s.txt", {640, 480});
    REQUIRE(script.has_value());
    REQUIRE(script->events.size() == 2);
    CHECK(script->events[0].event.key == ui::Key::other);
    CHECK(static_cast<unsigned char>(script->events[0].event.character) == 0xE4);
    CHECK(script->events[0].event.shift);
    CHECK(static_cast<unsigned char>(script->events[1].event.character) == 0xDF);
}

TEST_CASE("input script: Shift held down and let go (#1053)", "[app][input-script]") {
    const auto r = app::parse_input_script("at 1 shift on\nat 2 click 5 6\nat 3 shift off\n", "s.txt");
    REQUIRE(r);
    REQUIRE(r->events.size() == 5);
    CHECK(r->events[0].shift == true);
    CHECK_FALSE(r->events[1].shift.has_value());
    CHECK(r->events[4].shift == false);
}

TEST_CASE("input script: Ctrl held down and let go (#1601)", "[app][input-script]") {
    const auto r = app::parse_input_script("at 1 ctrl on\nat 2 window_click 5 6\nat 3 ctrl off\n", "s.txt");
    REQUIRE(r);
    REQUIRE(r->events.size() == 3);
    CHECK(r->events[0].ctrl == true);
    CHECK_FALSE(r->events[0].shift.has_value());
    CHECK(r->events[2].ctrl == false);
    CHECK_FALSE(app::parse_input_script("at 1 ctrl down\n", "s.txt"));
}

TEST_CASE("input script: a key held down is its press and, later, its end (#2052)", "[app][script]") {
    const auto script = app::parse_input_script("at 5 hold right 40\nat 6 key down\n", "t");
    REQUIRE(script.has_value());
    REQUIRE(script->events.size() == 3);
    const auto& [press, other, end] = std::tie(script->events[0], script->events[1], script->events[2]);
    CHECK(press.tick == 5);
    CHECK(press.held);
    CHECK(press.event.key == ui::Key::right);
    CHECK_FALSE(other.held);
    CHECK(end.tick == 45);
    CHECK(end.let_go);
    for (const char* bad : {"at 1 hold right\n", "at 1 hold right 0\n", "at 1 hold right x\n", "at 1 hold nokey 5\n"}) {
        CHECK_FALSE(app::parse_input_script(bad, "t").has_value());
    }
}
