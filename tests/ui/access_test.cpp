// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Accessibility (#297): the switches, the signs, the colours that hold for colour-blind players, larger boxes and
// waiting messages. No game data.
#include "openmoo2/ui/access.hpp"

#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <memory>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "colour_sight.hpp"
#include "openmoo2/core/comfort_settings.hpp"
#include "openmoo2/ui/battle_access.hpp"
#include "openmoo2/ui/battle_dialogs.hpp"
#include "openmoo2/ui/bombing_report_screen.hpp"
#include "openmoo2/ui/box_zoom.hpp"
#include "openmoo2/ui/colony_panel.hpp"
#include "openmoo2/ui/comfort_layer.hpp"
#include "openmoo2/ui/fleets_screen.hpp"
#include "openmoo2/ui/game_menu.hpp"
#include "openmoo2/ui/garrison_box.hpp"
#include "openmoo2/ui/help_window.hpp"
#include "openmoo2/ui/key_help_screen.hpp"
#include "openmoo2/ui/leader_notice_screen.hpp"
#include "openmoo2/ui/list_map_box.hpp"
#include "openmoo2/ui/map_boxes.hpp"
#include "openmoo2/ui/map_marks.hpp"
#include "openmoo2/ui/map_values.hpp"
#include "openmoo2/ui/message_box.hpp"
#include "openmoo2/ui/score_screen.hpp"
#include "openmoo2/ui/screen_stack.hpp"
#include "openmoo2/ui/titled_box.hpp"

using namespace openmoo2;
using test::distance;
using test::Eye;

namespace {

// Switches set for one test case; all off again afterwards.
struct Switches {
    explicit Switches(const AccessSettings& on) { ui::set_access_look(on); }
    Switches(const Switches&) = delete;
    Switches& operator=(const Switches&) = delete;
    Switches(Switches&&) = delete;
    Switches& operator=(Switches&&) = delete;
    ~Switches() { ui::set_access_look({}); }
};

// A screen palette that holds exactly what is asked for: a cube of 6 x 6 x 6 colours from index 1.
formats::Vga6Palette cube() {
    formats::Vga6Palette p{};
    for (int i = 0; i < 216; ++i) {
        const auto v = [](int k) { return static_cast<std::uint8_t>(k * 63 / 5); };
        p[static_cast<std::size_t>(i) + 1] = {v(i / 36), v(i / 6 % 6), v(i % 6)};
    }
    return p;
}

// A small box of its own over another screen; it remembers where it was clicked.
struct Box final : ui::Screen {
    render::Point* clicked;
    explicit Box(render::Point* at) : clicked(at) {}
    [[nodiscard]] std::string_view name() const noexcept override { return "notice-box"; }
    [[nodiscard]] bool opaque() const noexcept override { return false; }
    ui::Transition handle(const ui::InputEvent& e) override {
        *clicked = e.pos;
        return ui::Transition::stay();
    }
    void draw(ui::Surface& s) override { s.pixels().fill_rect({270, 200, 100, 60}, 7); }
};
// A screen below the layer under test.
struct Ground final : ui::Screen {
    [[nodiscard]] std::string_view name() const noexcept override { return "galaxy-map"; }
    ui::Transition handle(const ui::InputEvent&) override { return ui::Transition::stay(); }
    void draw(ui::Surface& s) override { s.fill(3); }
};

}  // namespace

TEST_CASE("access: off by default, round-trips, and Classic has all switches off", "[ui][access]") {
    const ComfortSettings fresh = default_comfort_settings();
    CHECK(fresh.access == AccessSettings{});
    ComfortSettings s = fresh;
    for (const AccessFlag& f : kAccessFlags) {
        s.access.*(f.member) = true;
    }
    fit_colour_sight(s.access);
    const ComfortParse parsed = parse_comfort_settings(format_comfort_settings(s));
    CHECK(parsed.warnings.empty());
    CHECK(parsed.settings.access == s.access);
    CHECK(effective_comfort_settings(s, true).access == AccessSettings{});
    CHECK(effective_comfort_settings(s, true).fade_speed == 100);
    choose_colour_sight(s.access, ColourSight::red_green);
    CHECK(effective_comfort_settings(s, true).access == AccessSettings{});  // the choice is off there, too
    const ComfortSettings modern = effective_comfort_settings(s, false);
    CHECK(modern.access == s.access);
    CHECK(modern.fade_speed == 0);  // "No fades" wins over the fade speed
}

TEST_CASE("access: epilepsy friendly brings calm pictures and slow, slightly darker flashes (#2498)", "[ui][access]") {
    // Without the switch, with "Calm pictures" too, every picture is the original's at any time.
    for (const bool calm : {false, true}) {
        const Switches only({.calm = calm});
        for (int n = 0; n < 60; ++n) {
            ui::tick_access_clock();
            CHECK(ui::hit_picture(4 + (n % 3), true) == 4 + (n % 3));
            CHECK(ui::web_picture(n, 7) == n % 7);
            CHECK(ui::web_opening(n % 9, 9) == n % 9);
        }
        CHECK(ui::access_flash_percent() == (calm ? ui::kCalmFlashPercent : 100));
    }
    CHECK(ui::web_picture(7, 0) == 0);  // no pictures

    const Switches on({.epilepsy = true});
    CHECK(ui::access_look().calm);
    CHECK(ui::access_flash_percent() == ui::kEpilepsyFlashPercent);
    CHECK(ui::hit_picture(2, false) == 2);  // a shield comes and goes as ever
    CHECK(ui::hit_picture(8, false) == 8);
    CHECK(ui::web_opening(3, 9) == 8);
    CHECK(ui::web_opening(0, 0) == 0);
    // Ten seconds, however quickly the battle's own pictures go: under five changes a second are two flashes at most.
    int shield = 0;
    int web = 0;
    int shield_before = ui::hit_picture(4, true);
    int web_before = ui::web_picture(0, 7);
    for (int n = 1; n <= 600; ++n) {
        ui::tick_access_clock();
        const int now = ui::hit_picture(4 + (n % 3), true);
        CHECK((now >= 4 && now <= 6));
        shield += now != shield_before ? 1 : 0;
        shield_before = now;
        const int flame = ui::web_picture(5 * n, 7);
        CHECK((flame >= 0 && flame < 7));
        web += flame != web_before ? 1 : 0;
        web_before = flame;
    }
    CHECK(shield <= 47);
    CHECK(web <= 47);
    CHECK(shield >= 46);  // it still moves
    CHECK(web >= 46);
    // The language alone changes no switch; who has both switches keeps the weaker flashes of "Calm pictures".
    ui::set_access_language(Language::german);
    CHECK(ui::access_language() == Language::german);
    CHECK(ui::access_flash_percent() == ui::kEpilepsyFlashPercent);
    ui::set_access_look({.calm = true, .epilepsy = true});
    CHECK(ui::access_flash_percent() == ui::kCalmFlashPercent);
}

TEST_CASE("access: epilepsy friendly ends at 200 percent, and Classic never has it (#2498)", "[ui][access]") {
    ComfortSettings s;
    for (const int speed : {50, 100, 200, 400}) {
        s.animation_speed = speed;
        s.access.epilepsy = false;
        CHECK(effective_comfort_settings(s, false).animation_speed == speed);
        s.access.epilepsy = true;
        const ComfortSettings remake = effective_comfort_settings(s, false);
        CHECK(remake.animation_speed == std::min(speed, 200));
        CHECK(remake.access.epilepsy);
        CHECK_FALSE(remake.access.calm);  // the player's own switch stays as it was
        const ComfortSettings classic = effective_comfort_settings(s, true);
        CHECK(classic.animation_speed == 100);
        CHECK(classic.access == AccessSettings{});
    }
}

TEST_CASE("access: the thirteen signs differ in several pixels and draw only with the switch", "[ui][access]") {
    for (std::size_t a = 0; a < ui::kSignCount; ++a) {
        for (std::size_t b = a + 1; b < ui::kSignCount; ++b) {
            int differ = 0;
            for (std::int32_t y = 0; y < ui::kSignSize; ++y) {
                for (std::int32_t x = 0; x < ui::kSignSize; ++x) {
                    differ += ui::sign_pixel(a, x, y) != ui::sign_pixel(b, x, y) ? 1 : 0;
                }
            }
            INFO("signs " << a << " and " << b);
            CHECK(differ >= 8);
        }
    }
    ui::Surface surface;
    surface.set_palette(cube());
    const auto now = surface.pixels().pixels();
    const std::vector<std::uint8_t> before(now.begin(), now.end());
    ui::draw_empire_sign(surface, {100, 100}, 2);
    CHECK(std::ranges::equal(surface.pixels().pixels(), before));  // off: not a pixel
    const Switches on({.signs = true});
    ui::draw_empire_sign(surface, {100, 100}, 13);  // no empire, no sign
    CHECK(std::ranges::equal(surface.pixels().pixels(), before));
    ui::draw_empire_sign(surface, {100, 100}, 2);
    CHECK_FALSE(std::ranges::equal(surface.pixels().pixels(), before));
    ui::draw_empire_sign(surface, {0, 0}, 0);  // at the edge: clipped, not out of bounds
    ui::draw_empire_sign(surface, {639, 479}, 7);
}

TEST_CASE("access: numbers of monsters and nobody never get the signs of the empires 9 to 13", "[ui][access]") {
    ui::Surface surface;
    surface.set_palette(cube());
    surface.fill(3);
    const auto now = surface.pixels().pixels();
    const std::vector<std::uint8_t> before(now.begin(), now.end());
    const Switches on({.signs = true});
    for (std::size_t picture = ui::kSignColours; picture < 16; ++picture) {  // 8 plain, 10 black hole, 9 to 14 monsters
        ui::draw_empire_sign(surface, {100, 100}, picture);
        ui::draw_star_sign(surface, {100, 100}, picture);
    }
    CHECK(std::ranges::equal(surface.pixels().pixels(), before));
}

TEST_CASE("access: a star of a small map takes its owner's sign in the star's colour", "[ui][access]") {
    ui::Surface surface;
    surface.set_palette(cube());
    surface.fill(3);
    surface.pixels().put({50, 50}, 77);
    ui::draw_star_sign(surface, {50, 50}, 0);
    CHECK(surface.pixels().at({48, 48}) == 3);  // off: nothing
    const Switches on({.signs = true});
    ui::draw_star_sign(surface, {50, 50}, 0);
    CHECK(surface.pixels().at({47, 47}) == 77);  // the square, 7 x 7
    CHECK(surface.pixels().at({53, 53}) == 77);
    CHECK(surface.pixels().at({54, 54}) == 1);  // its black rim
    surface.set_clip({0, 0, 40, 40});
    ui::draw_star_sign(surface, {60, 60}, 0);  // outside the map's box
    surface.clear_clip();
    CHECK(surface.pixels().at({60, 60}) == 3);
}

TEST_CASE("access: the lost part of a ship's bar on the fleets screen is a thin line", "[ui][access]") {
    ui::Surface surface;
    surface.set_palette(cube());
    sim::FleetsShip ship;
    ship.hits = 50;
    ship.max_hits = 100;
    ui::draw_damage_bar(surface, ship, {100, 100}, 54);
    const std::uint8_t lost = surface.pixels().at({140, 101});
    CHECK(lost != 0);
    const Switches on({.signs = true});
    ui::draw_damage_bar(surface, ship, {100, 200}, 54);
    CHECK(surface.pixels().at({140, 201}) == 0);
    CHECK(surface.pixels().at({140, 202}) == lost);
    CHECK(surface.pixels().at({110, 201}) == surface.pixels().at({110, 101}));  // what is left stays a bar
}

TEST_CASE("access: blue and orange stay apart where green and red do not", "[ui][access]") {
    const formats::Vga6 green{0, 44, 0};
    const formats::Vga6 red{52, 8, 8};
    CHECK(distance(green, red, Eye::normal) > 80.0);
    CHECK(distance(green, red, Eye::deutan) < 30.0);
    ui::Surface surface;
    surface.set_palette(cube());
    const render::LinePattern original{1, 1, 1, 1, 1, 1, 1, 1};
    const Switches on({.line_colours = true});
    const render::LinePattern good = ui::access_line(surface, true, original);
    const render::LinePattern bad = ui::access_line(surface, false, original);
    for (std::size_t i = 0; i < good.size(); ++i) {
        for (const Eye eye : {Eye::normal, Eye::protan, Eye::deutan, Eye::tritan}) {
            INFO("pixel " << i << ", eye " << static_cast<int>(eye));
            CHECK(distance(surface.palette()[good[i]], surface.palette()[bad[i]], eye) > 40.0);
        }
    }
}

TEST_CASE("access: with signs the line of the others is dashed, else the original's pattern", "[ui][access]") {
    ui::Surface surface;
    surface.set_palette(cube());
    const render::LinePattern original{5, 5, 5, 5, 5, 5, 5, 5};
    CHECK(ui::access_line(surface, false, original) == original);
    CHECK(ui::access_mark(surface, false, 9) == 9);
    const Switches on({.signs = true});
    CHECK(ui::access_line(surface, true, original) == original);
    CHECK(ui::access_line(surface, false, original) != original);
}

TEST_CASE("access: calm pictures hold the pulses", "[ui][access]") {
    CHECK(ui::value_pulse(1) != ui::value_pulse(3));
    const Switches on({.calm = true});
    CHECK(ui::value_pulse(1) == ui::value_pulse(3));
}

TEST_CASE("access: a message waits for a key or a click", "[ui][access]") {
    const Switches on({.messages_stay = true});
    ui::ComfortLayer layer;
    layer.message("saved");
    for (int i = 0; i < 10 * ui::kMessageTicks; ++i) {
        layer.tick();
    }
    CHECK(layer.shown_message() == "saved");
    layer.dismiss();
    CHECK(layer.shown_message().empty());
}

TEST_CASE("access: a box is doubled only where there is room", "[ui][access]") {
    CHECK_FALSE(ui::zoom_for({100, 100, 344, 200}, {640, 480}).has_value());
    const auto wide = ui::zoom_for({255, 100, 344, 200}, {854, 480});
    REQUIRE(wide.has_value());
    CHECK(wide->factor == 2);
    CHECK(wide->dest.x >= 0);
    CHECK(wide->dest.x + wide->dest.w <= 854);
    const auto corner = ui::zoom_for({600, 440, 40, 40}, {640, 480});
    REQUIRE(corner.has_value());
    CHECK(corner->factor == 3);
    CHECK(corner->dest == render::Rect{520, 360, 120, 120});
}

TEST_CASE("access: the enlarged box takes clicks where it is seen", "[ui][access]") {
    render::Point clicked{};
    ui::ScreenStack stack;
    stack.push(std::make_unique<Ground>());
    stack.push(std::make_unique<Box>(&clicked));
    ui::InputEvent click;
    click.type = ui::InputEvent::Type::mouse_down;
    ui::Surface surface;
    stack.draw(surface);
    CHECK(surface.pixels().at({200, 150}) == 3);
    const Switches on({.large_boxes = true});
    stack.draw(surface);
    // 100 x 60 at three times its size, round the middle of the box (320, 230).
    CHECK(surface.pixels().at({170, 140}) == 7);
    CHECK(surface.pixels().at({469, 319}) == 7);
    CHECK(surface.pixels().at({169, 139}) == 3);
    click.pos = {170 + 3 * 10, 140 + 3 * 20};
    stack.handle(click);
    CHECK(clicked == render::Point{280, 220});
    click.pos = {5, 5};  // beside it: as it is
    stack.handle(click);
    CHECK(clicked == render::Point{5, 5});
}

// The screen below was told a place inside the small box, and a list there marked a row that is not under the pointer.
TEST_CASE("access: after a click has closed an enlarged box the pointer is where it is seen (#1329)", "[ui][access]") {
    struct Closing final : ui::Screen {
        [[nodiscard]] std::string_view name() const noexcept override { return "notice-box"; }
        [[nodiscard]] bool opaque() const noexcept override { return false; }
        [[nodiscard]] std::vector<ui::HeldButton> held_buttons() const override { return {ui::held_everywhere()}; }
        ui::Transition handle(const ui::InputEvent& e) override {
            return e.type == ui::InputEvent::Type::mouse_down ? ui::Transition::pop() : ui::Transition::stay();
        }
        void draw(ui::Surface& s) override { s.pixels().fill_rect({270, 200, 100, 60}, 7); }
    };
    struct Below final : ui::Screen {
        std::vector<render::Point>* moves;
        explicit Below(std::vector<render::Point>* to) : moves(to) {}
        [[nodiscard]] std::string_view name() const noexcept override { return "colonies-list"; }
        ui::Transition handle(const ui::InputEvent& e) override {
            if (e.type == ui::InputEvent::Type::mouse_move) {
                moves->push_back(e.pos);
            }
            return ui::Transition::stay();
        }
        void draw(ui::Surface& s) override { s.fill(3); }
    };
    for (const bool large : {false, true}) {
        const Switches on({.large_boxes = large});
        std::vector<render::Point> moves;
        ui::ScreenStack stack;
        stack.push(std::make_unique<Below>(&moves));
        stack.push(std::make_unique<Closing>());
        ui::Surface surface;
        stack.draw(surface);
        CHECK(surface.pixels().at({200, 150}) == (large ? 7 : 3));
        ui::InputEvent click;
        click.pos = {200, 150};
        for (const auto type : {ui::InputEvent::Type::mouse_down, ui::InputEvent::Type::mouse_up}) {
            click.type = type;
            stack.handle(click);
        }
        CHECK(stack.size() == 1);
        CHECK(moves == std::vector<render::Point>{{200, 150}});
    }
}

TEST_CASE("access: the see-through corners of an enlarged box stay as the screen below (#413)", "[ui][access]") {
    ComfortSettings chosen;  // Classic never has it: its pictures stay the original's
    chosen.access.large_boxes = true;
    CHECK(effective_comfort_settings(chosen, false).access.large_boxes);
    CHECK_FALSE(effective_comfort_settings(chosen, true).access.large_boxes);
    ui::Surface surface;
    for (std::int32_t y = 0; y < 480; ++y) {
        for (std::int32_t x = 0; x < 640; ++x) {
            surface.pixels().put({x, y}, static_cast<std::uint8_t>(20 + ((x + 3 * y) % 50)));
        }
    }
    const ui::Surface below = surface;
    // A box 100 x 60 at (270, 200) with corners cut off by 10 pixels and a hole in its middle.
    const auto zoom = ui::draw_zoomed_box(surface, [](ui::Surface& on) {
        for (std::int32_t y = 0; y < 60; ++y) {
            for (std::int32_t x = 0; x < 100; ++x) {
                const bool corner = (x < 10 || x >= 90) && (y < 10 || y >= 50);
                const bool hole = x >= 40 && x < 60 && y >= 20 && y < 40;
                if (!corner && !hole) {
                    on.pixels().put({270 + x, 200 + y}, 7);
                }
            }
        }
    });
    REQUIRE(zoom.has_value());
    REQUIRE(zoom->box == render::Rect{270, 200, 100, 60});
    REQUIRE(zoom->factor == 3);
    const render::Point corner{zoom->dest.x + 3, zoom->dest.y + 3};
    CHECK(surface.pixels().at(corner) == below.pixels().at(corner));  // not the enlarged background
    CHECK(surface.pixels().at({zoom->dest.x + 60, zoom->dest.y + 3}) == 7);
    // The hole is inside the outline: it goes along, enlarged.
    CHECK(surface.pixels().at({zoom->dest.x + 3 * 50, zoom->dest.y + 3 * 30}) == below.pixels().at({320, 230}));
}

TEST_CASE("access: the battle's lines in blue and orange stay apart, off they keep their colours", "[ui][access]") {
    ui::Surface surface;
    surface.set_palette(cube());
    render::TextStyle original;
    original.colours.fill(9);
    render::TextStyle style = original;
    ui::access_battle_text(surface, style, true, false);
    CHECK(style.colours == original.colours);
    const Switches on({.line_colours = true});
    render::TextStyle out = original;
    ui::access_battle_text(surface, out, false, false);
    for (const bool bright : {false, true}) {
        render::TextStyle good = original;
        ui::access_battle_text(surface, good, true, bright);
        for (const std::size_t slot : {std::size_t{0}, std::size_t{1}}) {
            for (const Eye eye : {Eye::normal, Eye::protan, Eye::deutan, Eye::tritan}) {
                INFO("bright " << bright << " slot " << slot << " eye " << static_cast<int>(eye));
                CHECK(distance(surface.palette()[good.colours[slot]], surface.palette()[out.colours[slot]], eye) >
                      40.0);
            }
        }
    }
}

TEST_CASE("access: the marks of the battle's lists and the radar differ by shape", "[ui][access]") {
    constexpr std::array kMarks{ui::BattleMark::none, ui::BattleMark::reaches, ui::BattleMark::used,
                                ui::BattleMark::out};
    for (std::size_t a = 0; a < kMarks.size(); ++a) {
        for (std::size_t b = a + 1; b < kMarks.size(); ++b) {
            int differ = 0;
            for (std::int32_t y = 0; y < ui::kBattleMarkSize; ++y) {
                for (std::int32_t x = 0; x < ui::kBattleMarkSize; ++x) {
                    differ += ui::battle_mark_pixel(kMarks[a], x, y) != ui::battle_mark_pixel(kMarks[b], x, y) ? 1 : 0;
                }
            }
            INFO("marks " << a << " and " << b);
            CHECK(differ >= 6);
        }
    }
    CHECK_FALSE(ui::radar_crossed(false));
    const Switches on({.signs = true});
    CHECK(ui::radar_crossed(false));
    CHECK_FALSE(ui::radar_crossed(true));
    for (std::int32_t size = 2; size <= 5; ++size) {  // a cross is no square: it leaves a side's middle out
        const std::int32_t cross = ui::radar_cross_size(size);
        CHECK(cross >= 3);
        CHECK(ui::radar_cross_pixel(cross, 0, 0));
        CHECK_FALSE(ui::radar_cross_pixel(cross, cross / 2, 0));
    }
}

TEST_CASE("access: off, the battle's additions change no pixel", "[ui][access]") {
    ui::Surface surface;
    surface.set_palette(cube());
    surface.fill(3);
    const auto now = surface.pixels().pixels();
    const std::vector<std::uint8_t> before(now.begin(), now.end());
    ui::draw_battle_sign(surface, {100, 100}, 2, 1);
    ui::draw_battle_mark(surface, {50, 50}, ui::BattleMark::out, 7);
    ui::draw_radar_current(surface, {200, 200}, 3);
    ui::draw_lost_bar(surface, {10, 10, 30, 14});
    const ui::CalmFlashes flashes(surface);
    surface.pixels().fill_rect({0, 0, 20, 20}, 216);
    flashes.soften(surface);
    CHECK(surface.pixels().at({5, 5}) == 216);
    surface.pixels().fill_rect({0, 0, 20, 20}, 3);
    CHECK(std::ranges::equal(surface.pixels().pixels(), before));
}

TEST_CASE("access: a calm flash keeps its colour when the palette has no entry at the usual share", "[ui][access]") {
    formats::Vga6Palette palette{};  // black, a bright and a darker yellow, and a purple near the usual mix
    palette[1] = {60, 60, 10};
    palette[2] = {42, 42, 7};
    palette[3] = {33, 22, 22};
    ui::Surface surface;
    surface.set_palette(palette);
    surface.fill(0);
    const Switches on({.calm = true});
    const ui::CalmFlashes flashes(surface);
    surface.pixels().put({5, 5}, 1);
    flashes.soften(surface);
    CHECK(surface.pixels().at({5, 5}) == 2);
}

namespace {

// A palette like a battle's: a ramp from black over red-brown and orange to a pale yellow, but no dim yellow, and
// purples and greys right where the usual mix of yellow and dark blue lands.
formats::Vga6Palette ramp_palette() {
    formats::Vga6Palette p{};
    const std::array<formats::Vga6, 16> colours{{{0, 0, 0},       // 0
                                                 {3, 5, 10},      // 1 space
                                                 {63, 60, 15},    // 2 yellow of the beam
                                                 {48, 35, 0},     // 3 darker yellow
                                                 {63, 31, 0},     // 4 orange
                                                 {44, 13, 0},     // 5 red-brown
                                                 {35, 33, 22},    // 6 greyish olive
                                                 {30, 24, 38},    // 7 purple
                                                 {25, 25, 27},    // 8 grey
                                                 {63, 40, 63},    // 9 pink pulse
                                                 {41, 27, 39},    // 10 dim pink
                                                 {27, 14, 62},    // 11 blue-violet
                                                 {40, 6, 4},      // 12 red beam
                                                 {26, 3, 0},      // 13 dim red
                                                 {63, 63, 63},    // 14 white
                                                 {40, 40, 40}}};  // 15 light grey
    std::ranges::copy(colours, p.begin());
    return p;
}

// The colour a pixel gets after the flash limiter.
std::uint8_t calmed(const formats::Vga6Palette& palette, std::uint8_t flash, std::uint8_t under,
                    const formats::Vga6Palette* shown = nullptr) {
    ui::Surface surface;
    surface.set_palette(palette);
    surface.fill(under);
    const ui::CalmFlashes flashes(surface);
    surface.pixels().put({5, 5}, flash);
    flashes.soften(surface, shown);
    return surface.pixels().at({5, 5});
}

}  // namespace

TEST_CASE("access: a calm flash never changes its hue", "[ui][access]") {
    const formats::Vga6Palette palette = ramp_palette();
    const Switches on({.calm = true});
    CHECK(calmed(palette, 2, 1) == 3);    // yellow stays yellow, weaker
    CHECK(calmed(palette, 9, 1) == 10);   // pink, not the nearer blue-violet
    CHECK(calmed(palette, 12, 1) == 13);  // red stays red
    CHECK(calmed(palette, 14, 1) == 15);  // white becomes grey
    CHECK(calmed(palette, 7, 1) == 7);    // nothing weaker of its hue: its own colour stays
    for (std::uint8_t flash = 2; flash < 16; ++flash) {
        const std::uint8_t out = calmed(palette, flash, 1);
        INFO("flash " << int{flash} << " -> " << int{out});
        CHECK(palette[out].r <= palette[flash].r);
    }
}

TEST_CASE("access: a calm flash is chosen from the colours the picture ends up with", "[ui][access]") {
    // Entry 2 is violet while the flash is drawn and yellow when the picture shows: the beam's colours of a volley.
    formats::Vga6Palette early = ramp_palette();
    early[2] = {28, 9, 61};
    const formats::Vga6Palette shown = ramp_palette();
    const Switches on({.calm = true});
    CHECK(calmed(early, 2, 1, &shown) == 3);
    CHECK(calmed(early, 2, 1) != 3);  // judged by the colours of the moment it would not be yellow
}

TEST_CASE("access: calm flashes are weaker and the lost part of a bar is a line", "[ui][access]") {
    ui::Surface surface;
    surface.set_palette(cube());
    const std::uint8_t black = 1, white = 216;
    surface.fill(black);
    const Switches on({.signs = true, .calm = true});
    const ui::CalmFlashes flashes(surface);
    surface.pixels().put({5, 5}, white);
    flashes.soften(surface);
    const std::uint8_t mixed = surface.pixels().at({5, 5});
    CHECK(mixed != white);
    CHECK(mixed != black);  // weaker, not gone
    CHECK(surface.pixels().at({6, 5}) == black);
    surface.pixels().fill_rect({10, 10, 8, 5}, white);
    ui::draw_lost_bar(surface, {10, 10, 17, 14});
    CHECK(surface.pixels().at({12, 12}) == white);
    CHECK(surface.pixels().at({12, 10}) == 0);
    CHECK(surface.pixels().at({12, 14}) == 0);
    CHECK(ui::is_zoomable_box("tactical-board"));
}

// ---- what a careful reading found (#1572: #1596 to #1603) ----

namespace {

// A one-colour picture.
std::shared_ptr<const render::Sprite> block(std::int32_t w, std::int32_t h, std::uint8_t colour) {
    auto s = std::make_shared<render::Sprite>();
    s->size = {w, h};
    s->coding = render::Sprite::Coding::raw;
    s->bytes.assign(static_cast<std::size_t>(w * h), colour);
    return s;
}

// The pixels that `draw` makes on an empty screen.
template <class Draw>
std::vector<std::uint8_t> drawn(const Draw& draw) {
    ui::Surface surface;
    surface.set_palette(cube());
    surface.fill(3);
    draw(surface);
    const auto now = surface.pixels().pixels();
    return {now.begin(), now.end()};
}

// Letters that are filled boxes of 4 x 8, a blank too.
render::FontSet box_fonts() {
    render::FontSet set;
    for (render::FontFace& face : set.faces) {
        face.height = 8;
        face.hspace = 1;
        face.vspace = 2;
        face.advance.fill(4);
        for (auto& glyph : face.glyphs) {
            for (std::uint8_t y = 0; y < 8; ++y) {
                for (std::uint8_t x = 0; x < 4; ++x) {
                    glyph.push_back({x, y, 1});
                }
            }
        }
    }
    return set;
}

}  // namespace

TEST_CASE("access: calm pictures hold the lights of the red warning box, whoever draws it", "[ui][access]") {
    ui::WarningBoxArt art;
    for (std::size_t f = 0; f < ui::kWarningBoxFrames; ++f) {
        art.frames.push_back(block(30, 20, static_cast<std::uint8_t>(20 + f)));
    }
    const render::FontSet fonts = box_fonts();
    const auto at = [&](std::size_t frame) {
        return drawn([&](ui::Surface& on) { ui::draw_warning_box(on, art, fonts, "", frame); });
    };
    CHECK(at(0) != at(3));
    const auto held = at(ui::kWarningBoxFrames - 1);
    const Switches on({.calm = true});
    for (std::size_t f = 0; f < ui::kWarningBoxFrames; ++f) {
        CHECK(at(f) == held);
    }
}

TEST_CASE("access: calm pictures hold the star of a small map and mark it with corners", "[ui][access]") {
    ui::ListMapArt art;
    for (auto& picture : art.stars) {
        for (std::size_t f = 0; f < picture.size(); ++f) {
            picture[f] = block(3, 3, static_cast<std::uint8_t>(20 + f));
        }
    }
    sim::ColoniesListView view;
    view.map_scale = 10;
    view.stars.resize(2);
    view.stars[1].x = view.stars[1].y = 200;
    view.stars[1].picture = 1;  // no other star has it, so its frames run
    const auto at = [&](std::int32_t scanned, std::uint32_t pass) {
        return drawn([&](ui::Surface& on) { ui::draw_list_map(on, art, view, scanned, pass); });
    };
    CHECK(at(1, 0) != at(1, 2));
    const auto nobody = at(-1, 0);
    const Switches on({.calm = true});
    CHECK(at(-1, 0) == nobody);
    for (std::uint32_t pass = 0; pass < ui::kListMapFrames; ++pass) {
        CHECK(at(1, pass) == at(1, 0));
    }
    const auto marked = at(1, 0);
    CHECK(std::ranges::count(marked, std::uint8_t{216}) == 12);  // four corners of three white pixels
}

TEST_CASE("access: calm pictures hold the icon of the shown fleet and mark it with corners", "[ui][access]") {
    ui::FleetsArt art;
    for (auto& picture : art.small_icons) {
        for (std::size_t f = 0; f < picture.size(); ++f) {
            picture[f] = block(10, 9, static_cast<std::uint8_t>(20 + f));
        }
    }
    sim::FleetsView view;
    view.map_scale = 15;
    view.stars.resize(1);
    view.stars[0].x = view.stars[0].y = 200;
    view.icons.resize(1);
    view.icons[0].star = 0;
    view.icons[0].spot = sim::FleetSpot::star_primary;
    const auto at = [&](std::int32_t shown) {
        return drawn(
            [&](ui::Surface& on) { ui::fleets_draw_small_icons(on, art, view, ui::kFleetsMapLayout, shown, 0); });
    };
    const auto plain = at(0);
    CHECK(plain == at(-1));
    const Switches on({.calm = true});
    CHECK(at(-1) == plain);
    CHECK(std::ranges::count(at(0), std::uint8_t{216}) == 12);

    ui::MapMarks marks;  // the galaxy map: the icon keeps its first picture
    for (int pass = 0; pass < 10; ++pass) {
        CHECK(marks.take_icon(0, true) == 0);
    }
}

TEST_CASE("access: calm pictures hold the row just entered in the hall of fame, brighter than the rest",
          "[ui][access]") {
    ui::HallGlow glow(2, 0);
    const Switches on({.calm = true});
    const int held = glow.phase_of(2);
    CHECK(held > 0);
    CHECK(glow.phase_of(1) == 0);
    for (int pass = 0; pass < 200; ++pass) {
        glow.pass();
        CHECK(glow.phase_of(2) == held);
    }
}

TEST_CASE("access: a colony in trouble has a sign in the list of the colonists' targets", "[ui][access]") {
    ui::ColonyPanelArt art;
    art.fonts = std::make_shared<render::FontSet>(box_fonts());
    constexpr std::int32_t kWidth = 130, kHeight = 28;
    const auto at = [&](const std::string& name, bool alarm) {
        auto pixels =
            drawn([&](ui::Surface& on) { ui::draw_colony_label(on, art, name, alarm, {100, 100}, kWidth, kHeight); });
        std::ranges::transform(pixels, pixels.begin(),
                               [](std::uint8_t p) { return static_cast<std::uint8_t>(p != 3 ? 1 : 0); });
        return pixels;
    };
    CHECK(at("SOL III", true) == at("SOL III", false));  // off: the colour alone, as in the original
    const Switches on({.signs = true});
    CHECK(at("SOL III", true) != at("SOL III", false));
    // The longest name stays inside its field.
    const auto longest = at("WWWWWWWWWWWWWWW VIII", true);
    for (std::size_t i = 0; i < longest.size(); ++i) {
        const auto x = static_cast<std::int32_t>(i % 640);
        const auto y = static_cast<std::int32_t>(i / 640);
        if (longest[i] != 0 && (x < 98 || x > 102 + kWidth || y < 98 || y > 102 + kHeight)) {
            FAIL_CHECK("a pixel at " << x << "," << y);
        }
    }
}

TEST_CASE("access: every message box and the choice of a campaign can be larger", "[ui][access]") {
    for (const char* name : {"titled-box", "summary-box", "scrap-report", "bombing-report", "run-turns", "garrison-box",
                             "leader-offer", "monster-demand", "choice-box"}) {
        INFO(name);
        CHECK(ui::is_zoomable_box(name));
    }
    // Windows with a list of their own, and what lies over a live map, stay.
    for (const char* name : {"star-system-popup", "fleet-panel", "notes", "find", "rules-change"}) {
        INFO(name);
        CHECK_FALSE(ui::is_zoomable_box(name));
    }
}

// The planets list, the ship design, the race sheets and the score screen draw their warning themselves.
TEST_CASE("access: a message inside a screen is enlarged over the whole picture", "[ui][access]") {
    struct Framed final : ui::Screen {
        bool open = true;
        [[nodiscard]] std::string_view name() const noexcept override { return "planets-list"; }
        [[nodiscard]] bool wide() const noexcept override { return true; }
        [[nodiscard]] render::Size largest_canvas() const noexcept override { return {4096, 4096}; }
        static void box(ui::Surface& s) { s.pixels().fill_rect({160, 150, 320, 180}, 7); }
        [[nodiscard]] std::function<void(ui::Surface&)> inner_box() const override {
            return open ? std::function<void(ui::Surface&)>{box} : std::function<void(ui::Surface&)>{};
        }
        ui::Transition handle(const ui::InputEvent&) override { return ui::Transition::stay(); }
        void draw(ui::Surface& s) override { s.fill(3); }
    };
    ui::ScreenStack stack;
    stack.push(std::make_unique<Framed>());
    stack.set_canvas({960, 540});
    ui::Surface surface;
    stack.draw(surface);
    REQUIRE(surface.pixels().size() == render::Size{960, 540});
    CHECK(surface.pixels().at({480, 270}) == 3);  // off: the screen alone draws it
    const Switches on({.large_boxes = true});
    stack.draw(surface);
    // 320 x 180 at three times its size fills the picture of 960 x 540.
    CHECK(surface.pixels().at({0, 0}) == 7);
    CHECK(surface.pixels().at({959, 539}) == 7);
    dynamic_cast<Framed&>(*stack.top()).open = false;
    stack.draw(surface);
    CHECK(surface.pixels().at({480, 270}) == 3);
}

// A click counts where and when it is let go, so it has two ends: neither may reach what a box has covered.
TEST_CASE("access: the click that closes a box clicks nothing below it, larger or not", "[ui][access]") {
    struct Below final : ui::Screen {
        int pressed = 0;
        [[nodiscard]] std::string_view name() const noexcept override { return "colonies-list"; }
        [[nodiscard]] std::vector<ui::HeldButton> held_buttons() const override { return {ui::held_everywhere()}; }
        ui::Transition handle(const ui::InputEvent& e) override {
            pressed += e.type == ui::InputEvent::Type::mouse_down ? 1 : 0;
            return ui::Transition::stay();
        }
        void draw(ui::Surface& s) override { s.fill(3); }
    };
    using Make = std::unique_ptr<ui::Screen> (*)();
    // Every box of a class of its own that any click closes. Without pictures: only the click counts here.
    const std::vector<std::pair<std::string, Make>> boxes{
        {"notice",
         [] { return std::unique_ptr<ui::Screen>{std::make_unique<ui::NoticeBoxScreen>(nullptr, nullptr, "")}; }},
        {"warning",
         [] { return std::unique_ptr<ui::Screen>{std::make_unique<ui::WarningBoxScreen>(nullptr, nullptr, "")}; }},
        {"titled",
         [] { return std::unique_ptr<ui::Screen>{std::make_unique<ui::TitledBoxScreen>(nullptr, nullptr, "", "")}; }},
        {"summary",
         [] { return std::unique_ptr<ui::Screen>{std::make_unique<ui::SummaryBoxScreen>(nullptr, nullptr, "", "")}; }},
        {"bombing",
         [] {
             return std::unique_ptr<ui::Screen>{
                 std::make_unique<ui::BombingReportScreen>(nullptr, nullptr, "", std::vector<std::string>{})};
         }},
        {"garrison",
         [] {
             return std::unique_ptr<ui::Screen>{std::make_unique<ui::GarrisonBox>(
                 nullptr, ui::GroundTexts{}, std::vector<ui::GroundLine>{}, sim::ground::Block{})};
         }},
        {"keys",
         [] {
             return std::unique_ptr<ui::Screen>{
                 std::make_unique<ui::KeyHelpScreen>(nullptr, nullptr, ComfortFeatures{}, Language::english)};
         }},
        {"combat",
         [] {
             return std::unique_ptr<ui::Screen>{
                 std::make_unique<ui::CombatReportScreen>(nullptr, nullptr, ui::CombatReport{})};
         }},
        {"attacked",
         [] { return std::unique_ptr<ui::Screen>{std::make_unique<ui::AttackNoticeScreen>(nullptr, nullptr, "")}; }},
        {"leader",
         [] {
             return std::unique_ptr<ui::Screen>{
                 std::make_unique<ui::LeaderNoticeScreen>(nullptr, sim::LeaderRow{}, "", "")};
         }},
        {"help", [] { return std::unique_ptr<ui::Screen>{std::make_unique<ui::HelpWindow>(nullptr, ui::HelpLook{})}; }},
    };
    for (const bool larger : {false, true}) {
        const Switches on({.large_boxes = larger, .messages_stay = larger});
        for (const auto& [name, make] : boxes) {
            INFO(name << ", larger " << larger);
            ui::ScreenStack stack;
            stack.push(std::make_unique<Below>());
            const auto& below = dynamic_cast<const Below&>(*stack.top());
            stack.push(make());
            ui::InputEvent click;
            click.pos = {320, 240};
            for (const auto type : {ui::InputEvent::Type::mouse_down, ui::InputEvent::Type::mouse_up}) {
                click.type = type;
                stack.handle(click);
            }
            CHECK(stack.size() == 1);
            CHECK(below.pressed == 0);
        }
    }
}

// Each run-through leaves the look switched on; the next one must not see it (tests/look_reset.cpp).
TEST_CASE("access: a test begins with the look of a fresh program, whatever the one before it left", "[ui][access]") {
    const int round = GENERATE(1, 2);
    CAPTURE(round);
    CHECK_FALSE(ui::access_look().calm);
    CHECK_FALSE(ui::access_look().epilepsy);
    CHECK(ui::access_flash_percent() == 100);
    CHECK(ui::access_language() == Language::english);
    ui::set_access_look({.calm = true, .epilepsy = true}, Language::german);
}
