// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The ship design screen without game data (docs/re/ship-design-screen.md, #246): the clicks and keys that change the
// design, the boxes, BUILD and CANCEL. Data-gated comparison with captures: ship_design_data_test.cpp.
#include "openmoo2/ui/ship_design_screen.hpp"

#include <catch2/catch_test_macros.hpp>
#include <filesystem>

#include "openmoo2/content/rule_set.hpp"
#include "speed_fixture.hpp"

using namespace openmoo2;

namespace {

const content::GameRules& rules() {
    static const content::GameRules r = [] {
        auto loaded = content::load_game_rules(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
        REQUIRE(loaded.has_value());
        return *loaded;
    }();
    return r;
}

constexpr int kTechState = 0x117;  // player record: 3 = known

// An empire whose five slots hold a hull of class 1 with one stack of weapon 3; `all` technologies known or none.
sim::DesignEditor editor(int slot = 0, bool all = true) {
    sim::DesignState state;
    state.players = sim::RecordTable(sim::kDesignPlayerRecord, 8);
    state.ships = sim::RecordTable(sim::kDesignShipRecord, 1);
    for (int t = 1; all && t < 210; ++t) {
        state.players.w8(0, kTechState + t, 3);
    }
    for (int k = 0; k < 5; ++k) {
        const int at = 0x326 + 99 * k;
        state.players.w8(0, at, 'A' + k);
        state.players.w8(0, at + 0x10, 1);
        state.players.w8(0, at + 0x1C, 3);
        state.players.w8(0, at + 0x1E, 1);
        state.players.w8(0, at + 0x1F, 1);
        state.players.w8(0, at + 0x20, 1);
        state.players.w8(0, at + 0x5C, 8);
    }
    return {rules().design, rules().combat, std::move(state), 0, slot};
}

ui::ShipDesignScreen make(int slot = 0, bool all = true) {
    return ui::ShipDesignScreen(
        editor(slot, all), std::make_shared<ui::ShipDesignArt>(),
        [](int k) -> std::optional<sim::DesignEditor> { return editor(k); },
        [](const sim::DesignEditor&) { return ui::Transition::pop(); });
}

ui::InputEvent key(char c) {
    ui::InputEvent e;
    e.type = ui::InputEvent::Type::key_down;
    e.key = ui::Key::character;
    e.character = c;
    return e;
}
ui::InputEvent key(ui::Key k) {
    ui::InputEvent e;
    e.type = ui::InputEvent::Type::key_down;
    e.key = k;
    return e;
}
ui::Transition::Kind click(ui::ShipDesignScreen& s, std::int32_t x, std::int32_t y) {
    ui::InputEvent e;
    e.pos = {x, y};
    e.button = ui::MouseButton::left;
    e.type = ui::InputEvent::Type::mouse_down;
    const auto down = s.handle(e).kind;
    e.type = ui::InputEvent::Type::mouse_up;
    const auto up = s.handle(e).kind;
    return down != ui::Transition::Kind::stay ? down : up;
}
using Kind = ui::Transition::Kind;

}  // namespace

TEST_CASE("ship design screen: the number keys show another slot only while the design is unchanged",
          "[ui][ship_design]") {
    auto s = make();
    s.handle(key('4'));
    CHECK(s.design().slot() == 3);
    s.handle(key('6'));
    CHECK(s.design().slot() == 3);
    click(s, 170, 92);  // the third size
    CHECK(s.design().spec().hull == 2);
    s.handle(key('1'));
    CHECK(s.design().slot() == 3);
}

TEST_CASE("ship design screen: sizes, picture arrows and count buttons change the design", "[ui][ship_design]") {
    auto s = make();
    click(s, 100, 88);
    CHECK(s.design().spec().picture == 9);
    click(s, 25, 88);
    click(s, 25, 88);
    CHECK(s.design().spec().picture == 15);
    click(s, 170, 140);
    CHECK(s.design().spec().hull == 5);
    CHECK(s.design().spec().picture == 43);
    click(s, 24, 173);
    CHECK(s.design().spec().weapons[0].count == 2);
    click(s, 60, 173);
    CHECK(s.design().spec().weapons[0].count == 1);
    click(s, 60, 173);  // the last one stays
    CHECK(s.design().spec().weapons[0].count == 1);
}

TEST_CASE("ship design screen: a held plus button repeats", "[ui][ship_design]") {
    auto s = make();
    click(s, 170, 140);
    ui::InputEvent e;
    e.pos = {24, 173};
    e.button = ui::MouseButton::left;
    e.type = ui::InputEvent::Type::mouse_down;
    s.handle(e);
    for (int k = 0; k < 120; ++k) {
        s.tick();
    }
    const int held = s.design().spec().weapons[0].count;
    CHECK(held > 5);
    e.type = ui::InputEvent::Type::mouse_up;
    s.handle(e);
    for (int k = 0; k < 120; ++k) {
        s.tick();
    }
    CHECK(s.design().spec().weapons[0].count == held);
}

// Measured in the original (#277): the loop makes a pass every two timer ticks; a held plus button acts in the 5th
// pass after the press, the minus button in the 6th, then in every pass. A pass falls on every 6.6th screen tick.
TEST_CASE("ship design screen: a held count button repeats after 5 (plus) or 6 (minus) passes, then every pass",
          "[ui][ship_design]") {
    const auto count_after = [](int px, int ticks) {
        auto s = make();
        click(s, 170, 140);
        for (int k = 0; k < 5; ++k) {
            click(s, 24, 173);  // a few weapons, so that minus has something to take
        }
        ui::InputEvent e;
        e.pos = {px, 173};
        e.button = ui::MouseButton::left;
        e.type = ui::InputEvent::Type::mouse_down;
        s.handle(e);
        const int at_press = s.design().spec().weapons[0].count;
        for (int k = 0; k < ticks; ++k) {
            s.tick();
        }
        return s.design().spec().weapons[0].count - at_press;
    };
    CHECK(count_after(24, 32) == 0);   // 4 passes
    CHECK(count_after(24, 33) == 1);   // the 5th
    CHECK(count_after(24, 40) == 2);   // and one more in every pass
    CHECK(count_after(60, 39) == 0);   // 5 passes
    CHECK(count_after(60, 40) == -1);  // the 6th
    CHECK(count_after(60, 47) == -2);
}

TEST_CASE("ship design screen: the name field takes the keys only while it is active", "[ui][ship_design]") {
    auto s = make();
    click(s, 60, 25);
    REQUIRE(s.typing());
    s.handle(key('b'));
    s.handle(key('l'));
    s.handle(key(ui::Key::enter));
    CHECK_FALSE(s.typing());
    CHECK(s.design().name() == "Abl");
    click(s, 60, 25);
    s.handle(key('x'));
    s.handle(key(ui::Key::escape));
    CHECK(s.design().name() == "Abl");
    click(s, 60, 25);
    for (int k = 0; k < 5; ++k) {
        s.handle(key(ui::Key::backspace));
    }
    click(s, 300, 10);  // an empty name gives the stored one back
    CHECK(s.design().name() == "A");
}

TEST_CASE("ship design screen: BUILD stores, CANCEL and escape leave, CLEAR empties", "[ui][ship_design]") {
    auto s = make();
    CHECK(click(s, 580, 455) == Kind::pop);
    CHECK(s.handle(key('b')).kind == Kind::pop);
    CHECK(click(s, 495, 455) == Kind::pop);
    CHECK(s.handle(key(ui::Key::escape)).kind == Kind::pop);
    CHECK(click(s, 408, 455) == Kind::stay);
    CHECK(s.design().spec().weapons[0].weapon == 0);

    // Without a way to store there is no BUILD.
    ui::ShipDesignScreen shown(editor(), std::make_shared<ui::ShipDesignArt>());
    CHECK(click(shown, 580, 455) == Kind::stay);
    CHECK(shown.handle(key('b')).kind == Kind::stay);
}

TEST_CASE("ship design screen: the boxes open on a click and close on their CANCEL or beside them",
          "[ui][ship_design]") {
    auto s = make();
    click(s, 520, 75);
    REQUIRE(s.part_box() != nullptr);
    CHECK_FALSE(s.part_box()->computer);
    CHECK(s.part_box()->options.size() > 1);
    click(s, 100, 109 + 73 + 14 + 5);  // the first shield
    CHECK(s.part_box() == nullptr);
    CHECK(s.design().spec().shield == 1);
    click(s, 520, 105);
    REQUIRE(s.part_box() != nullptr);
    CHECK(s.part_box()->computer);
    s.handle(key(ui::Key::escape));
    CHECK(s.part_box() == nullptr);
    click(s, 300, 340);
    REQUIRE(s.special_box() != nullptr);
    click(s, 300, 470);
    CHECK(s.special_box() == nullptr);
    click(s, 300, 175);
    REQUIRE(s.weapon_box() != nullptr);
    CHECK(s.weapon_box()->choice.weapon == 3);
    CHECK(s.weapon_box()->rows.front().weapon == 0);
    click(s, 575, 345);
    CHECK(s.weapon_box() == nullptr);
    CHECK(s.design().spec().weapons[0].weapon == 3);
}

TEST_CASE("ship design screen: the weapon box filters, scrolls with the wheel and stores the choice",
          "[ui][ship_design]") {
    auto s = make();
    click(s, 300, 175);
    const auto all = s.weapon_box()->rows.size();
    click(s, 150, 274);  // no beams
    CHECK(s.weapon_box()->rows.size() < all);
    CHECK(s.weapon_box()->choice.weapon == 0);
    const int first = s.weapon_box()->scroll.first();
    ui::InputEvent wheel;
    wheel.type = ui::InputEvent::Type::mouse_wheel;
    wheel.wheel = 2;  // up: the filter left the list at its end
    s.handle(wheel);
    CHECK(s.weapon_box()->scroll.first() == first - 2);
    click(s, 575, 395);  // ACCEPT with nothing chosen removes the weapon
    CHECK(s.weapon_box() == nullptr);
    CHECK(s.design().spec().weapons[0].weapon == 0);
}

TEST_CASE("ship design screen: a weapon with a fixed arc says so anywhere in the arc panel", "[ui][ship_design]") {
    auto art = std::make_shared<ui::ShipDesignArt>();
    art->texts.no_arc = "fixed";
    ui::ShipDesignScreen s(editor(0), art, {}, {});
    click(s, 300, 175);
    const auto& rows = s.weapon_box()->rows;
    const auto choose = [&](int kind) {
        for (int at = 0; at < static_cast<int>(rows.size()); ++at) {
            // The list shows ten rows; the arrows bring the row into view.
            while (at < s.weapon_box()->scroll.first()) {
                click(s, 610, 98);
            }
            while (at >= s.weapon_box()->scroll.first() + 10) {
                click(s, 610, 245);
            }
            const int weapon = rows[static_cast<std::size_t>(at)].weapon;
            if (weapon > 0 && weapon != s.weapon_box()->choice.weapon && s.design().weapon_kind(weapon) == kind) {
                click(s, 300, 92 + 24 + 14 * (at - s.weapon_box()->scroll.first()) + 5);
                return s.weapon_box() != nullptr && s.weapon_box()->choice.weapon == weapon;
            }
        }
        return false;
    };
    REQUIRE(choose(3));
    click(s, 60, 380);  // the compass
    CHECK(s.notice() == "fixed");
    click(s, 60, 380);
    CHECK(s.notice().empty());
    click(s, 160, 340);  // an arc
    CHECK(s.notice() == "fixed");
    click(s, 60, 380);
    click(s, 400, 340);  // the modification panel
    CHECK(s.notice().empty());
    REQUIRE(choose(2));  // a torpedo
    click(s, 160, 340);
    CHECK(s.notice().empty());
    REQUIRE(choose(0));  // a beam
    click(s, 60, 380);
    CHECK(s.notice().empty());
    click(s, 160, 355);
    CHECK(s.weapon_box()->choice.arc == 2);
}

TEST_CASE("ship design screen: without technologies the boxes do not open", "[ui][ship_design]") {
    auto s = make(0, false);
    click(s, 520, 75);
    CHECK(s.part_box() == nullptr);
    click(s, 520, 105);
    CHECK(s.part_box() == nullptr);
    click(s, 300, 340);
    CHECK(s.special_box() == nullptr);
}

TEST_CASE("design list scrolling: short lists stay, long ones end at their last row", "[ui][ship_design]") {
    ui::DesignListScroll shortish(10, 120);
    shortish.down();
    CHECK(shortish.first() == 0);
    ui::DesignListScroll longer(24, 120);
    for (int k = 0; k < 40; ++k) {
        longer.down();
    }
    CHECK(longer.first() == 14);
    CHECK(longer.bar_top() >= 0);
    CHECK(longer.bar_top() + longer.bar_height() <= 121);
    for (int k = 0; k < 40; ++k) {
        longer.up();
    }
    CHECK(longer.first() == 0);
    longer.show(23);
    CHECK(longer.first() == 14);
    longer.drag_to(120);
    CHECK(longer.first() == 0);
    const int top = longer.bar_top();
    longer.drag_to(80);  // the bar is 50 high: the list follows after half of that
    CHECK(longer.first() == 0);
    CHECK(longer.bar_top() > top);
    longer.drag_to(60);
    CHECK(longer.first() == 7);
}

TEST_CASE("ship design screen: a missing name table or string gives an empty text, not a crash", "[ui][ship_design]") {
    const ui::ShipDesignTexts none;
    CHECK(none.h_string(5).empty());
    CHECK(none.name(500).empty());
    CHECK(none.description(3).empty());
}

TEST_CASE("ship design screen: a refit keeps its hull size and says so in a box with CLOSE", "[ui][ship_design]") {
    sim::DesignState state;
    state.num_players = 1;
    state.num_ships = 1;
    state.players = sim::RecordTable(sim::kDesignPlayerRecord, 8);
    state.ships = sim::RecordTable(sim::kDesignShipRecord, 1);
    state.ships.w8(0, 0, 'S');
    state.ships.w8(0, 0x10, 1);
    auto art = std::make_shared<ui::ShipDesignArt>();
    art->texts.refit_size = "no";
    ui::ShipDesignScreen s(sim::DesignEditor::refit(rules().design, rules().combat, std::move(state), 0, 0), art, {},
                           [](const sim::DesignEditor&) { return ui::Transition::pop(); });
    REQUIRE(s.design().is_refit());
    CHECK(click(s, 170, 93) == Kind::stay);
    CHECK(s.notice() == "no");
    CHECK(s.design().view().hull == 1);
    CHECK(click(s, 580, 454) == Kind::stay);  // the click closes the notice only
    CHECK(s.notice().empty());
    CHECK(click(s, 580, 454) == Kind::pop);
}

TEST_CASE("ship design screen: a draw never moves anything, the picture follows the screen clock (#277)",
          "[ui][ship-design][speed]") {
    speed_test::check_screen_speed(
        [] { return std::make_unique<ui::ShipDesignScreen>(editor(), std::make_shared<ui::ShipDesignArt>()); });
}
