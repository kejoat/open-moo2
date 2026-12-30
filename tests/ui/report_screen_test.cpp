// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The race report without game data: leaving and the tab choice (docs/re/diplomacy-report.md). Data-gated comparison
// with captures: report_screen_data_test.cpp.
#include "openmoo2/ui/report_screen.hpp"

#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "held_walk.hpp"
#include "key_walk.hpp"
#include "speed_fixture.hpp"

using namespace openmoo2;

namespace {

// Input events for the screen under test.
ui::InputEvent click_at(std::int32_t x, std::int32_t y) {
    ui::InputEvent e;
    e.type = ui::InputEvent::Type::mouse_down;
    e.button = ui::MouseButton::left;
    e.pos = {x, y};
    return e;
}

}  // namespace

TEST_CASE("race report: RETURN and escape leave, a click on a tab chooses it", "[ui][report]") {
    auto art = std::make_shared<ui::ReportArt>();
    const render::Sprite tab{.size = {60, 16}};
    for (auto& t : art->tabs) {
        t[0] = std::make_shared<const render::Sprite>(tab);
    }
    ui::ReportScreen screen(sim::ReportView{}, art);
    openmoo2::test::walk_held(screen);
    CHECK(screen.state().tab == 0);
    CHECK(screen.handle(click_at(320, 430)).kind == ui::Transition::Kind::stay);
    CHECK(screen.state().tab == 1);
    CHECK(screen.handle(click_at(440, 430)).kind == ui::Transition::Kind::stay);
    CHECK(screen.state().tab == 3);
    CHECK(screen.handle(click_at(580, 450)).kind == ui::Transition::Kind::pop);  // RETURN
    ui::InputEvent escape;
    escape.type = ui::InputEvent::Type::key_down;
    escape.key = ui::Key::escape;
    CHECK(screen.handle(escape).kind == ui::Transition::Kind::pop);
}

TEST_CASE("race report: an icon for each spy, closer together when they do not fit side by side (#903)",
          "[ui][report]") {
    constexpr std::uint8_t kInk = 77;
    render::Sprite icon{.size = {28, 28}, .coding = render::Sprite::Coding::raw};
    icon.bytes.assign(std::size_t{28} * 28, 0);
    for (std::size_t y = 0; y < 28; ++y) {
        icon.bytes[y * 28] = kInk;  // a line at its left edge: one for each icon
    }
    auto art = std::make_shared<ui::ReportArt>();
    art->spy_icon = std::make_shared<const render::Sprite>(icon);
    // The columns the icons begin at, in their first and last row.
    const auto columns = [&art](std::uint8_t spies) {
        sim::ReportView view;
        view.active_spies = spies;
        ui::Surface surface;
        ui::draw_report(surface, *art, view, {});
        std::vector<std::int32_t> out;
        for (std::int32_t x = 0; x < 212; ++x) {
            CHECK(surface.pixels().at({x, 215}) != kInk);
            CHECK(surface.pixels().at({x, 244}) != kInk);
            CHECK((surface.pixels().at({x, 216}) == kInk) == (surface.pixels().at({x, 243}) == kInk));
            if (surface.pixels().at({x, 216}) == kInk) {
                out.push_back(x);
            }
        }
        return out;
    };
    CHECK(columns(0).empty());
    CHECK(columns(1) == std::vector<std::int32_t>{24});
    CHECK(columns(2) == std::vector<std::int32_t>{24, 52});
    CHECK(columns(5) == std::vector<std::int32_t>{24, 52, 80, 108, 136});
    CHECK(columns(6) == std::vector<std::int32_t>{24, 51, 78, 105, 132, 159});  // 136 pixels for five steps
    const std::vector<std::int32_t> all = columns(63);
    REQUIRE(all.size() == 63);
    CHECK(all[1] == 26);
    CHECK(all.back() == 148);
}

TEST_CASE("race report: groups are paged like the original's list", "[ui][report]") {
    // 16 pixels of heading, 13 per entry, a gap of 6, from y 64; a group that would end below y 409 opens the next
    // page.
    const ui::ReportPaging one = ui::page_report_groups({5, 1, 2, 1});
    REQUIRE(one.groups.size() == 4);
    CHECK(one.pages == 1);
    CHECK(one.groups[0].y == 64);
    CHECK(one.groups[1].y == 151);
    CHECK(one.groups[2].y == 186);
    CHECK(one.groups[3].y == 234);
    const ui::ReportPaging two =
        ui::page_report_groups({10, 10, 3});  // 152 + 152 high, the third would end at 64+304+61
    CHECK(two.pages == 2);
    CHECK(two.groups[1].page == 1);
    CHECK(two.groups[2].page == 2);
    CHECK(two.groups[2].y == 64);
    CHECK(ui::page_report_groups({}).pages == 1);
}

TEST_CASE("race report: the chosen entry follows the pointer and defaults to the first one", "[ui][report]") {
    auto art = std::make_shared<ui::ReportArt>();
    const render::Sprite tab{.size = {60, 16}};
    for (auto& t : art->tabs) {
        t[0] = std::make_shared<const render::Sprite>(tab);
    }
    ui::ReportListGroup a;
    a.entries.resize(2);
    ui::ReportListGroup b;
    b.entries.resize(1);
    art->lists[0] = {a, b};
    ui::ReportScreen screen(sim::ReportView{}, art);
    const auto first = ui::chosen_entry(*art, screen.state(), 0);
    REQUIRE(first);
    CHECK(first->first == 0);
    CHECK(first->second == 0);
    // group 0 at y 64: its entries at y 80 and 93; group 1 at y 64 + 16 + 26 + 6 = 112
    ui::InputEvent move;
    move.type = ui::InputEvent::Type::mouse_move;
    move.pos = {240, 85};
    CHECK(screen.handle(move).kind == ui::Transition::Kind::stay);
    CHECK(screen.state().chosen[0] == 0);
    move.pos = {240, 100};
    screen.handle(move);
    CHECK(screen.state().chosen[0] == 1);
    move.pos = {240, 300};  // no entry there: the choice stays
    screen.handle(move);
    CHECK(screen.state().chosen[0] == 1);
    CHECK(ui::entry_at(*art, screen.state(), {240, 130}) == 2);
    // The fields of the original's table (#2138): the first entry has the heading's rows too, the next begins at 91.
    CHECK(ui::entry_at(*art, screen.state(), {223, 64}) == 0);
    CHECK(ui::entry_at(*art, screen.state(), {400, 90}) == 0);
    CHECK(ui::entry_at(*art, screen.state(), {300, 91}) == 1);
    CHECK(ui::entry_at(*art, screen.state(), {300, 103}) == 1);
    CHECK(ui::entry_at(*art, screen.state(), {300, 104}) == -1);
    CHECK(ui::entry_at(*art, screen.state(), {300, 112}) == 2);
    CHECK(ui::entry_at(*art, screen.state(), {401, 91}) == -1);
}

TEST_CASE("race report: a too long heading of the list stays in its column (#2194)", "[ui][report]") {
    // Letters that are bars: in font 3 forty of them are too wide with the closest spacing, in font 2 they fit.
    auto fonts = std::make_shared<render::FontSet>();
    for (std::size_t f = 0; f < fonts->faces.size(); ++f) {
        render::FontFace& face = fonts->faces[f];
        const std::uint8_t wide = f < 3 ? std::uint8_t{3} : std::uint8_t{8};
        face.height = 8;
        face.hspace = 2;
        face.advance.fill(wide);
        for (std::uint8_t x = 0; x < wide; ++x) {
            face.glyphs['m'].push_back({x, 3, 1});
        }
    }
    // The list with this heading over its only entry.
    const auto drawn = [&fonts](const std::string& heading) {
        ui::ReportArt art;
        art.fonts = fonts;
        ui::ReportListGroup group;
        group.heading = heading;
        group.entries.resize(1);
        art.lists[0] = {group};
        ui::Surface surface;
        ui::draw_report(surface, art, sim::ReportView{}, {});
        const auto now = surface.pixels().pixels();
        return std::vector<std::uint8_t>{now.begin(), now.end()};
    };
    const auto without = drawn("");
    const auto with = drawn(std::string(40, 'm'));
    std::size_t left = 640;
    std::size_t right = 0;
    for (std::size_t k = 0; k < with.size(); ++k) {
        if (with[k] != without[k]) {
            left = std::min(left, k % 640);
            right = std::max(right, k % 640);
        }
    }
    CHECK(left == 223);
    CHECK(right > 370);
    CHECK(right < 223 + 187);
}

TEST_CASE("race report: the last tab is remembered between openings", "[ui][report]") {
    auto art = std::make_shared<ui::ReportArt>();
    const render::Sprite tab{.size = {40, 16}};
    for (auto& t : art->tabs) {
        t[0] = std::make_shared<const render::Sprite>(tab);
    }
    const auto remembered = std::make_shared<std::size_t>(0);
    ui::ReportScreen first(sim::ReportView{}, art, remembered);
    CHECK(first.state().tab == 0);
    ui::InputEvent click;
    click.type = ui::InputEvent::Type::mouse_down;
    click.button = ui::MouseButton::left;
    click.pos = {380, 430};  // the third tab (x 373)
    first.handle(click);
    CHECK(first.state().tab == 2);
    ui::ReportScreen second(sim::ReportView{}, art, remembered);
    CHECK(second.state().tab == 2);
}

TEST_CASE("lists' colour pulse: eight steps a round, the values measured on the information screen (#277)",
          "[ui][report]") {
    const int expected[8] = {39, 31, 23, 15, 9, 17, 25, 33};
    for (int step = 0; step < 16; ++step) {
        CHECK(ui::list_pulse_red(step) == expected[step % 8]);
    }
    // A step takes two timer ticks: a round of 16 ticks is 0.88 s, 53 ticks of the 60 a second screen clock.
    ui::PassClock clock{ui::PassClock::kHalfTimerPasses};
    int steps = 0;
    for (int t = 0; t < 53; ++t) {
        steps += clock.tick() ? 1 : 0;
    }
    CHECK(steps == 8);
}

TEST_CASE("lists' colour pulse: green and blue follow red as in the captures", "[ui][report]") {
    // Captured colours of the original's 6-bit palette: red 39, 31, 23, 9, 25 and 33.
    const std::pair<int, std::array<int, 3>> captured[] = {{0, {39, 62, 7}}, {1, {31, 54, 5}}, {2, {23, 46, 3}},
                                                           {4, {9, 32, 0}},  {6, {25, 48, 4}}, {7, {33, 56, 6}}};
    for (const auto& [step, rgb] : captured) {
        ui::Surface surface;
        ui::apply_list_pulse(surface, step);
        const formats::Vga6 c = surface.palette()[191];
        CHECK(int{c.r} == rgb[0]);
        CHECK(int{c.g} == rgb[1]);
        CHECK(int{c.b} == rgb[2]);
    }
}

TEST_CASE("race report: a held tab shows the chosen one released, on the picture's background", "[ui][report]") {
    const auto raw = [](render::Size size, std::uint8_t colour, bool holes) {
        render::Sprite s{.size = size, .coding = render::Sprite::Coding::raw};
        s.bytes.assign(static_cast<std::size_t>(size.w) * static_cast<std::size_t>(size.h), colour);
        if (holes) {
            s.bytes[0] = 0;
        }
        return std::make_shared<const render::Sprite>(std::move(s));
    };
    ui::ReportArt art;
    art.tabs[0] = {raw({4, 2}, 7, true), raw({4, 2}, 9, false)};
    ui::set_released_tabs(art, *raw({640, 480}, 5, false));
    REQUIRE(art.tabs_released[0]);
    CHECK(art.tabs_released[0]->bytes == std::vector<std::uint8_t>{5, 7, 7, 7, 7, 7, 7, 7});

    // Holes of the background show the rows of the panel, and those cover the chosen tab too.
    ui::set_released_tabs(art, *raw({640, 480}, 0, false));
    ui::Surface surface;
    surface.draw(*art.tabs[0][1], {10, 10});
    surface.draw(*art.tabs_released[0], {10, 10});
    const int row = surface.pixels().at({10, 10});
    CHECK((row == 178 || row == 179));
    CHECK(int{surface.pixels().at({11, 10})} == 7);
}

TEST_CASE("race report: a draw never moves anything, the picture follows the screen clock (#277)",
          "[ui][report][speed]") {
    speed_test::check_screen_speed(
        [] { return std::make_unique<ui::ReportScreen>(sim::ReportView{}, std::make_shared<ui::ReportArt>()); });
}

TEST_CASE("race report with keys: the list, the tabs, RETURN; nothing in Classic (#1970)", "[ui][report][mark]") {
    using ui::Key;
    for (const bool classic : {true, false}) {
        CAPTURE(classic);
        auto art = std::make_shared<ui::ReportArt>();
        const render::Sprite tab{.size = {60, 16}};
        for (auto& t : art->tabs) {
            t[0] = std::make_shared<const render::Sprite>(tab);
        }
        ui::ReportListGroup group;
        group.entries.resize(3);
        art->lists[0] = {group};
        auto made = std::make_unique<ui::ReportScreen>(sim::ReportView{}, art);
        const auto& s = *made;
        CHECK(openmoo2::test::arrows_reach_areas(s.mark_fields()));
        openmoo2::test::KeyWalk walk(std::move(made), classic);
        walk.press({Key::tab, Key::down});
        CHECK(s.state().chosen[0] == (classic ? -1 : 1));
        CHECK(walk.stack.marked_place().has_value() == !classic);
        if (classic) {
            continue;
        }
        walk.press({Key::tab});  // it begins on RETURN
        walk.press({Key::left, Key::enter});
        CHECK(s.state().tab == 3);
        walk.press({Key::right, Key::enter});
        CHECK(walk.stack.finished());
    }
}

TEST_CASE("race report: the Remake's own words are set smaller until their box holds them (#2576)", "[ui][report]") {
    // The two sizes of letters have the measures of the game's fonts; every letter is a bar as high as its line.
    auto fonts = std::make_shared<render::FontSet>();
    for (std::size_t f = 0; f < fonts->faces.size(); ++f) {
        render::FontFace& face = fonts->faces[f];
        const bool small = f < 2;
        face.height = small ? 9 : 12;
        face.hspace = small ? 1 : 2;
        face.vspace = small ? 2 : 1;
        face.advance.fill(small ? std::uint8_t{3} : std::uint8_t{4});
        for (std::int16_t y = 0; y < face.height; ++y) {
            face.glyphs['m'].push_back({0, y, 1});
        }
    }
    // The last row with a letter under the picture.
    const auto last_row = [&](std::size_t words, bool own, std::int32_t down) {
        ui::ReportArt art;
        art.fonts = fonts;
        ui::ReportEntry entry;
        for (std::size_t k = 0; k < words; ++k) {
            entry.help += "mmmmm ";
        }
        entry.own_help = own;
        ui::ReportListGroup group;
        group.entries = {entry};
        art.lists[0] = {group};
        ui::ReportState state;
        state.places.down = down;
        ui::Surface surface;
        surface.set_size({640, 480 + down});
        ui::draw_technology_lists(surface, art, state);
        std::int32_t last = -1;
        for (std::int32_t y = 268; y < 480 + down; ++y) {
            for (std::int32_t x = 436; x < 612; ++x) {
                last = surface.pixels().at({x, y}) != 0 ? y : last;
            }
        }
        return last;
    };
    CHECK(last_row(65, false, 0) >= 413);  // the data's words stand as the original sets them
    CHECK(last_row(65, true, 0) < 413);
    CHECK(last_row(65, true, 0) > 340);
    CHECK(last_row(65, true, 60) == last_row(65, false, 60));  // with more rows the larger letters have room
    CHECK(last_row(20, true, 0) == last_row(20, false, 0));
}
