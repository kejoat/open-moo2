// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The ship design screen without game data (docs/re/ship-design-screen.md, #246): the clicks and keys that change the
// design, the boxes, BUILD and CANCEL. Data-gated comparison with captures: ship_design_data_test.cpp.
#include "openmoo2/ui/ship_design_screen.hpp"

#include <array>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "click_parts.hpp"
#include "field_stack.hpp"
#include "key_walk.hpp"
#include "lost_press.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/formats/text.hpp"
#include "openmoo2/ui/screen_stack.hpp"
#include "speed_fixture.hpp"
#include "width_change.hpp"

using namespace openmoo2;

namespace {

// The program's rule tables, loaded once.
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

// The screen on a made-up editor, for one design slot.
ui::ShipDesignScreen make(int slot = 0, bool all = true) {
    return ui::ShipDesignScreen(
        editor(slot, all), std::make_shared<ui::ShipDesignArt>(),
        [](int k) -> std::optional<sim::DesignEditor> { return editor(k); },
        [](const sim::DesignEditor&) { return ui::Transition::pop(); });
}

// Input: a typed character, a named key, a click at a canvas position.
ui::InputEvent key(char c) {
    ui::InputEvent e;
    e.type = ui::InputEvent::Type::key_down;
    e.key = ui::Key::character;
    e.character = c;
    return e;
}
// Input events for the screen under test.
ui::InputEvent key(ui::Key k) {
    ui::InputEvent e;
    e.type = ui::InputEvent::Type::key_down;
    e.key = k;
    return e;
}
// Input events for the screen under test.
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

namespace {

// The screen, and how often it was asked to fill.
struct Filling {
    int asked = 0;
    ui::ShipDesignScreen screen;
    Filling()
        : screen(
              editor(2), std::make_shared<ui::ShipDesignArt>(),
              [](int k) -> std::optional<sim::DesignEditor> { return editor(k); },
              [](const sim::DesignEditor&) { return ui::Transition::pop(); }) {
        screen.set_fill([this](sim::DesignEditor& ship) {
            ++asked;
            ship.set_name("Qfilled");
        });
    }
};

}  // namespace

TEST_CASE("ship design screen: the key fills the shown ship, not while a name is typed or a window is open (#1053)",
          "[ui][ship_design][design_fill]") {
    Filling f;
    ui::ShipDesignScreen& s = f.screen;
    CHECK(s.shows_slot());
    CHECK(s.press_fill());
    CHECK(f.asked == 1);
    CHECK(s.design().spec().name == "Qfilled");
    CHECK(s.design().slot() == 2);
    // A name being typed and an open box keep the key.
    click(s, 60, 25);
    REQUIRE(s.typing());
    CHECK_FALSE(s.shows_slot());
    CHECK_FALSE(s.press_fill());
    s.handle(key(ui::Key::escape));
    CHECK(s.shows_slot());
    click(s, 300, 175);  // the first weapon
    REQUIRE(s.weapon_box() != nullptr);
    CHECK_FALSE(s.shows_slot());
    CHECK_FALSE(s.press_fill());
    CHECK(f.asked == 1);
    // Without the offer, and where the game designs the ships, there is nothing.
    s.set_fill({});
    s.handle(key(ui::Key::escape));
    CHECK_FALSE(s.press_fill());
    ui::ShipDesignScreen shown(editor(2), std::make_shared<ui::ShipDesignArt>());
    shown.set_fill([](sim::DesignEditor&) {});
    CHECK_FALSE(shown.builds());
    CHECK_FALSE(shown.fills());
}

TEST_CASE("ship design screen: CLEAR reads DEFAULT on a cleared ship and fills it (#2991)",
          "[ui][ship_design][design_fill]") {
    for (const render::Size canvas : {render::Size{640, 480}, {704, 528}, {960, 720}, {1280, 540}}) {
        INFO(canvas.w << " x " << canvas.h);
        Filling f;
        ui::ShipDesignScreen& s = f.screen;
        s.set_canvas(canvas);
        const ui::DesignPlaces& p = s.places();
        const render::Point button{ui::kDesignClearAt.x + p.clear_x() + 30, ui::kDesignClearAt.y + p.down() + 10};
        // The ship has a weapon: CLEAR, by the mouse and by its key.
        CHECK_FALSE(s.presets());
        CHECK_FALSE(s.on_default_button(button));
        click(s, button.x, button.y);
        CHECK(f.asked == 0);
        CHECK(s.design().weapon_at(0) == 0);
        // Cleared: DEFAULT, which fills.
        CHECK(s.design().cleared());
        CHECK(s.presets());
        CHECK(s.on_default_button(button));
        CHECK(s.click_sound(button) == ui::ClickSound::button);
        click(s, button.x, button.y);
        CHECK(f.asked == 1);
        s.handle(key('l'));
        CHECK(f.asked == 2);
        // The switch is off: it always reads CLEAR and does no harm.
        s.set_fill({});
        CHECK_FALSE(s.presets());
        click(s, button.x, button.y);
        s.handle(key('l'));
        CHECK(f.asked == 2);
        CHECK(s.design().cleared());
    }
}

TEST_CASE("ship design screen: one part is enough to read CLEAR again (#2991)", "[ui][ship_design][design_fill]") {
    Filling f;
    ui::ShipDesignScreen& s = f.screen;
    s.handle(key('l'));
    REQUIRE(s.presets());
    // A special system alone, put in and taken out by hand.
    click(s, 300, 325);
    REQUIRE(s.special_box() != nullptr);
    const auto line = [&](int special) {
        const auto& box = *s.special_box();
        std::optional<render::Point> found;
        for (const ui::DesignBoxField& field : box.fields()) {
            if (!found && field.hit.kind == ui::DesignBoxHit::Kind::row &&
                box.options[static_cast<std::size_t>(field.hit.index)].special == special) {
                found = render::Point{field.rect.x + 4, field.rect.y + 4};
            }
        }
        INFO("system " << special << " has to be in sight");
        REQUIRE(found);
        return *found;
    };
    render::Point at = line(1);
    click(s, at.x, at.y);
    REQUIRE(s.design().special_at(0) == 1);
    CHECK_FALSE(s.presets());
    click(s, 300, 325);
    at = line(0);
    click(s, at.x, at.y);
    CHECK(s.presets());
    // Another computer than the best one.
    click(s, 480, 100);
    REQUIRE(s.part_box() != nullptr);
    const render::Rect worst = s.part_box()->fields()[1].rect;
    click(s, worst.x + 4, worst.y + 4);
    CHECK_FALSE(s.presets());
    // An empty hull as the game keeps it is cleared, whatever its size.
    s.handle(key('l'));
    click(s, 170, 92);
    CHECK(s.design().spec().hull == 2);
    CHECK(s.presets());
}

TEST_CASE("ship design screen: a right click on DEFAULT explains DEFAULT, on CLEAR the original's text (#2991)",
          "[ui][ship_design][design_fill][help]") {
    Filling f;
    int explained = 0;
    f.screen.set_default_help([&explained] {
        ++explained;
        return ui::Transition::stay();
    });
    const render::Point button{ui::kDesignClearAt.x + 30, ui::kDesignClearAt.y + 10};
    ui::InputEvent e;
    e.type = ui::InputEvent::Type::mouse_down;
    e.button = ui::MouseButton::right;
    e.pos = button;
    CHECK(f.screen.help().record_at(button));
    f.screen.handle(e);
    CHECK(explained == 0);
    f.screen.handle(key('l'));
    CHECK_FALSE(f.screen.help().record_at(button));
    f.screen.handle(e);
    CHECK(explained == 1);
}

TEST_CASE("ship design screen: the first line of both windows fills the ship (#1053, S142)",
          "[ui][ship_design][design_fill]") {
    Filling f;
    ui::ShipDesignScreen& s = f.screen;
    // The first line of an open box, wherever the box stands.
    const auto first_line = [](const auto& box) {
        for (std::int32_t y = 0; y < 480; ++y) {
            if (box.hit({300, y}) == ui::DesignBoxHit{.kind = ui::DesignBoxHit::Kind::row, .index = 0}) {
                return render::Point{300, y + 2};
            }
        }
        return render::Point{};
    };
    click(s, 300, 188);  // an empty row
    REQUIRE(s.weapon_box() != nullptr);
    CHECK(s.weapon_box()->fill_line());
    CHECK(s.weapon_box()->scroll.first() == 0);  // "no weapon", the chosen one, does not push it out of sight
    CHECK(s.weapon_box()->rows[1].weapon == 0);
    render::Point line = first_line(*s.weapon_box());
    click(s, line.x, line.y);
    CHECK(s.weapon_box() == nullptr);
    CHECK(f.asked == 1);
    click(s, 300, 325);  // a row for a special system
    REQUIRE(s.special_box() != nullptr);
    CHECK(s.special_box()->fill_line());
    CHECK(s.special_box()->options[1].special == 0);
    line = first_line(*s.special_box());
    click(s, line.x, line.y);
    CHECK(s.special_box() == nullptr);
    CHECK(f.asked == 2);
    // Classic and with the switch off: the original's lists.
    s.set_fill({});
    click(s, 300, 188);
    REQUIRE(s.weapon_box() != nullptr);
    CHECK_FALSE(s.weapon_box()->fill_line());
    CHECK(s.weapon_box()->rows[0].weapon == 0);
    s.handle(key(ui::Key::escape));
    click(s, 300, 325);
    REQUIRE(s.special_box() != nullptr);
    CHECK_FALSE(s.special_box()->fill_line());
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

TEST_CASE("ship design screen: the field under the pointer counts when the button is let go", "[ui][ship_design]") {
    auto s = make();
    const auto send = [&s](ui::InputEvent::Type type, std::int32_t x, std::int32_t y) {
        ui::InputEvent e;
        e.pos = {x, y};
        e.button = ui::MouseButton::left;
        e.type = type;
        return s.handle(e).kind;
    };
    using Type = ui::InputEvent::Type;
    const int hull = s.design().spec().hull;
    // a size counts when the button is let go, the last one it was held on also beside them all
    send(Type::mouse_down, 170, 140);
    CHECK(s.design().spec().hull == hull);
    send(Type::mouse_move, 170, 92);
    send(Type::mouse_move, 330, 3);
    CHECK(s.design().spec().hull == hull);
    const std::string name = s.design().name();
    send(Type::mouse_up, 330, 3);
    CHECK(s.design().spec().hull == 2);
    CHECK(s.design().name() == name);  // only a click on the size gives the default name
    // the other buttons only under the pointer, wherever the button went down
    const int picture = s.design().spec().picture;
    send(Type::mouse_down, 100, 88);
    send(Type::mouse_up, 330, 3);
    CHECK(s.design().spec().picture == picture);
    send(Type::mouse_down, 480, 454);
    CHECK(send(Type::mouse_up, 100, 88) == Kind::stay);
    CHECK(s.design().spec().picture != picture);
}

// Seen in the original (2026-12-24): plus counts at the press; slid on, the button under the pointer lights and counts.
TEST_CASE("ship design screen: a press on a count button let go on another one clicks that one (#235)",
          "[ui][ship_design]") {
    auto s = make();
    const auto send = [&s](ui::InputEvent::Type type, std::int32_t x, std::int32_t y) {
        ui::InputEvent e;
        e.pos = {x, y};
        e.button = ui::MouseButton::left;
        e.type = type;
        return s.handle(e).kind;
    };
    using Type = ui::InputEvent::Type;
    const int picture = s.design().spec().picture;
    const int count = s.design().spec().weapons[0].count;
    send(Type::mouse_down, 24, 173);
    CHECK(s.design().spec().weapons[0].count == count + 1);
    send(Type::mouse_move, 25, 174);  // still on it: nothing new
    send(Type::mouse_move, 100, 88);
    CHECK(s.design().spec().picture == picture);
    send(Type::mouse_up, 100, 88);
    CHECK(s.design().spec().picture != picture);
    CHECK(s.design().spec().weapons[0].count == count + 1);
    send(Type::mouse_down, 24, 173);
    send(Type::mouse_up, 24, 173);
    CHECK(s.design().spec().weapons[0].count == count + 2);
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

TEST_CASE("ship design screen: no help while a refusal is open (#1326)", "[ui][ship_design][help]") {
    auto art = std::make_shared<ui::ShipDesignArt>();
    formats::StringTable strings;
    strings.strings.assign(100, "no");
    art->texts.h = std::make_shared<const formats::StringTable>(std::move(strings));
    ui::ShipDesignScreen s(editor(0, false), art);
    CHECK_FALSE(s.help().areas.empty());
    click(s, 520, 75);
    REQUIRE(s.warning() == "no");
    CHECK(s.help().areas.empty());
    s.handle(key(ui::Key::escape));
    CHECK(s.warning().empty());
    CHECK_FALSE(s.help().areas.empty());
}

TEST_CASE("ship design screen: the word for a damage of its own is small in English data only (#2141)",
          "[ui][ship_design]") {
    // Letters that are bars, as high as the number of their font says.
    auto fonts = std::make_shared<render::FontSet>();
    for (std::size_t f = 0; f < fonts->faces.size(); ++f) {
        render::FontFace& face = fonts->faces[f];
        face.height = 8;
        face.advance.fill(4);
        for (std::uint8_t y = 0; y < f + 2; ++y) {
            face.glyphs['m'].push_back({1, y, 1});
        }
    }
    sim::ShipDesignView view;
    view.weapons.push_back({.weapon = 1, .count = 1, .damage_text = true});
    // The screen with this word in the column of the damage (string 101), or with none.
    const auto drawn = [&](const std::string& word, bool english) {
        formats::StringTable strings;
        strings.strings.assign(200, "");
        strings.strings[101] = word;
        ui::ShipDesignArt art;
        art.fonts = fonts;
        art.texts.h = std::make_shared<formats::StringTable>(std::move(strings));
        art.texts.small_word = english;
        ui::Surface surface;
        ui::draw_ship_design(surface, art, view);
        const auto now = surface.pixels().pixels();
        return std::vector<std::uint8_t>{now.begin(), now.end()};
    };
    // How many rows the word takes, its outline too.
    const auto rows = [&](bool english) {
        const auto without = drawn("", english);
        const auto with = drawn("m", english);
        std::set<std::size_t> found;
        for (std::size_t k = 0; k < with.size(); ++k) {
            if (with[k] != without[k]) {
                found.insert(k / 640);
            }
        }
        return found.size();
    };
    REQUIRE(rows(true) >= 3);
    CHECK(rows(false) == rows(true) + 1);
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

// ---- a canvas wider than 640 columns (issue #164, docs/design/widescreen.md) ----

TEST_CASE("wide ship design: every part finds its place", "[ui][ship_design][wide]") {
    const auto original = ui::DesignPlaces::for_width(640);
    CHECK(original == ui::DesignPlaces{});
    CHECK(ui::DesignPlaces::for_width(855).width == 854);
    for (std::int32_t w = 640; w <= 1280; w += 2) {
        CAPTURE(w);
        const auto p = ui::DesignPlaces::for_width(w);
        // The columns of the weapon table, left to right: the centre of each has room to the next one.
        std::vector<std::int32_t> centres{267 + p.figure_x(0), 329 + p.figure_x(1), 377 + p.figure_x(2),
                                          436 + p.figure_x(3)};
        if (p.totals) {
            centres.push_back(p.total_x(0));
            centres.push_back(p.total_x(1));
        }
        centres.push_back(529 + p.mods_x());
        for (std::size_t k = 1; k < centres.size(); ++k) {
            REQUIRE(centres[k] - centres[k - 1] >= 48);
        }
        REQUIRE(centres.back() + 97 + p.mods / 2 <= 627 + p.extra());
        REQUIRE(p.figures >= 0);
        // the bottom row
        REQUIRE(p.free_x() >= p.plate());
        REQUIRE(p.clear_x() >= p.free_x() + p.plate());
        REQUIRE(p.cancel_x() >= p.clear_x());
        REQUIRE(p.build_x() >= p.cancel_x());
    }
    CHECK_FALSE(ui::DesignPlaces::for_width(704).totals);
    CHECK(ui::DesignPlaces::for_width(854).totals);
}

TEST_CASE("wide ship design: clicks, boxes and help follow the layout", "[ui][ship_design][wide]") {
    for (const std::int32_t w : {704, 854, 1066, 1280}) {
        CAPTURE(w);
        auto s = make();
        REQUIRE(s.wide());
        s.set_canvas_width(w);
        const auto& p = s.places();
        const std::int32_t e = w - 640;
        click(s, 100, 88);  // the arrows, the sizes and the count buttons keep their place
        CHECK(s.design().spec().picture == 9);
        click(s, 170, 140);
        CHECK(s.design().spec().hull == 5);
        click(s, 24, 173);
        CHECK(s.design().spec().weapons[0].count == 2);

        click(s, 556 + e, 176);  // the row of the weapon reaches to the end of the table
        REQUIRE(s.weapon_box() != nullptr);
        click(s, e / 2 - 5 + 4, 240);  // beside the box, which stands in the middle
        CHECK(s.weapon_box() == nullptr);
        click(s, 600 + e, 330);
        REQUIRE(s.special_box() != nullptr);
        s.handle(key(ui::Key::escape));
        for (const std::int32_t x : {437 + e / 2, 627 + e}) {
            click(s, x, 60);
            REQUIRE(s.part_box() != nullptr);
            CHECK_FALSE(s.part_box()->computer);
            s.handle(key(ui::Key::escape));
            click(s, x, 100);
            REQUIRE(s.part_box() != nullptr);
            CHECK(s.part_box()->computer);
            s.handle(key(ui::Key::escape));
        }
        click(s, 436 + e / 2, 60);
        CHECK(s.part_box() == nullptr);

        CHECK(s.click_sound({461 + p.cancel_x(), 443}) == ui::ClickSound::button);
        CHECK(s.click_sound({460 + p.cancel_x(), 443}) == ui::ClickSound::none);
        CHECK(click(s, 374 + p.clear_x(), 450) == Kind::stay);
        CHECK(s.design().spec().weapons[0].weapon == 0);

        auto narrow = make();
        auto wide = make();
        wide.set_canvas_width(w);
        const auto same = [&](render::Point wide_at, render::Point at) {
            CAPTURE(at.x, at.y);
            CHECK(wide.help().record_at(wide_at) == narrow.help().record_at(at));
            CHECK(narrow.help().record_at(at).has_value());
        };
        same({20, 20}, {20, 20});
        same({427 + e / 2, 60}, {427, 60});
        same({432 + e / 2, 60}, {432, 60});
        same({623 + e, 60}, {623, 60});
        same({622 + e, 250}, {622, 250});
        same({371 + p.clear_x(), 450}, {371, 450});
        same({531 + p.cancel_x(), 450}, {531, 450});
        same({545 + p.build_x(), 450}, {545, 450});
        same({140 + p.plate(), 450}, {140, 450});
        same({157 + p.free_x(), 450}, {157, 450});
        same({357 + p.free_x() + p.plate(), 450}, {357, 450});
        for (auto* screen : {&narrow, &wide}) {
            click(*screen, 100, 176);
            REQUIRE(screen->weapon_box() != nullptr);
        }
        same({152 + e / 2, 273}, {152, 273});  // a filter of the box
        same({0, 470}, {0, 470});
        same({w - 1, 5}, {639, 5});
    }
}

TEST_CASE("wide ship design: the background is continued without holes, its ends stay", "[ui][ship_design][wide]") {
    render::Sprite picture;
    picture.size = {640, 480};
    picture.coding = render::Sprite::Coding::raw;
    for (std::int32_t y = 0; y < 480; ++y) {
        for (std::int32_t x = 0; x < 640; ++x) {
            picture.bytes.push_back(static_cast<std::uint8_t>(x < 4 ? 0 : 1 + (x * 3 + y) % 200));
        }
    }
    const auto pixel = [&](std::int32_t x, std::int32_t y) {
        return picture.bytes[static_cast<std::size_t>(y * 640 + x)];
    };
    for (const std::int32_t w : {704, 854, 1066, 1280}) {
        CAPTURE(w);
        const auto p = ui::DesignPlaces::for_width(w);
        const render::Sprite wide = ui::make_wide_design_background(picture, p);
        REQUIRE(wide.size == render::Size{w, 480});
        render::Framebuffer8 out(wide.size, 0);
        render::draw_sprite(out, wide, {0, 0}, nullptr);
        bool same = true;
        bool filled = true;
        for (std::int32_t y = 0; y < 480; ++y) {
            for (std::int32_t x = 0; x < w; ++x) {
                filled = filled && (out.at({x, y}) != 0) == (x >= 4);
            }
            for (std::int32_t x = 0; x < 20; ++x) {
                same = same && out.at({x, y}) == pixel(x, y) && out.at({w - 1 - x, y}) == pixel(639 - x, y);
            }
        }
        CHECK(filled);
        CHECK(same);
        // the title's lettering in the middle of its plate, the buttons at their places
        CHECK(out.at({400 + p.extra() / 2, 30}) == pixel(400, 30));
        CHECK(out.at({400 + p.clear_x(), 450}) == pixel(400, 450));
        CHECK(out.at({500 + p.cancel_x(), 450}) == pixel(500, 450));
        CHECK(out.at({580 + p.build_x(), 450}) == pixel(580, 450));
        CHECK(out.at({430 + p.shield_x(), 100}) == pixel(430, 100));
    }
}

TEST_CASE("wide ship design: no edge of a plate goes on in the metal beside it (#2992)", "[ui][ship_design][wide]") {
    // Metal everywhere (5), the two plates and the three buttons with their edges (9) at the places of the original.
    constexpr std::array<render::Rect, 5> kPlates{
        {{18, 440, 125, 29}, {157, 440, 204, 29}, {371, 438, 75, 31}, {458, 438, 75, 31}, {545, 438, 75, 31}}};
    render::Sprite picture;
    picture.size = {640, 480};
    picture.coding = render::Sprite::Coding::raw;
    picture.bytes.assign(std::size_t{640} * 480, 5);
    for (const render::Rect& r : kPlates) {
        for (std::int32_t y = r.y; y < r.y + r.h; ++y) {
            for (std::int32_t x = r.x; x < r.x + r.w; ++x) {
                picture.bytes[static_cast<std::size_t>(y * 640 + x)] = 9;
            }
        }
    }
    for (const render::Size canvas : {render::Size{640, 480}, {854, 480}, {960, 540}, {1280, 540}, {1280, 720}}) {
        INFO(canvas.w << " x " << canvas.h);
        const ui::DesignPlaces p = ui::DesignPlaces::for_canvas(canvas);
        ui::Surface surface;
        surface.set_size(canvas);
        surface.draw(ui::make_wide_design_background(picture, p), {0, 0});
        const std::array<std::array<std::int32_t, 2>, 5> moved{{{0, p.plate()},
                                                                {p.free_x(), p.free_x() + p.plate()},
                                                                {p.clear_x(), p.clear_x()},
                                                                {p.cancel_x(), p.cancel_x()},
                                                                {p.build_x(), p.build_x()}}};
        for (std::size_t k = 0; k + 1 < kPlates.size(); ++k) {
            std::size_t edges = 0;
            for (std::int32_t x = kPlates[k].x + kPlates[k].w + moved[k][1]; x < kPlates[k + 1].x + moved[k + 1][0];
                 ++x) {
                for (std::int32_t y = 436; y < 471; ++y) {
                    edges += surface.pixels().at({x, y + p.down()}) == 9 ? std::size_t{1} : std::size_t{0};
                }
            }
            CAPTURE(k);
            CHECK(edges == 0);
        }
    }
}

TEST_CASE("width change: the ship design screen", "[ui][wide]") {
    auto painted = std::make_shared<ui::ShipDesignArt>();
    painted->background = test::patterned_painting();
    test::check_width_change([&] { return std::make_unique<ui::ShipDesignScreen>(editor(), painted); });
}

// ---- more than 480 rows (#505, docs/design/tall-screens.md) ----

TEST_CASE("tall ship design: clicks, boxes and help follow the layout", "[ui][ship_design][tall]") {
    for (const std::int32_t h : {480, 525, 526, 533, 540, 600, 720}) {
        CAPTURE(h);
        const std::int32_t down = h - 480;
        CHECK(ui::DesignPlaces::for_canvas({960, 480}) == ui::DesignPlaces::for_width(960));
        auto s = make();
        s.set_canvas({960, h});
        const auto& p = s.places();
        const std::int32_t e = 320;
        click(s, 24, 173);  // the count button keeps its place
        CHECK(s.design().spec().weapons[0].count == 2);
        // Under the last row of the weapons nothing answers, the systems begin half of the new rows lower.
        click(s, 300, 318 + down / 2);
        CHECK(s.special_box() == nullptr);
        CHECK(s.weapon_box() == nullptr);
        click(s, 300, 325 + down / 2);
        REQUIRE(s.special_box() != nullptr);
        s.handle(key(ui::Key::escape));

        auto today = make();
        today.set_canvas({960, 480});
        const auto same = [&](render::Point at, std::int32_t lower) {
            CAPTURE(at.x, at.y);
            CHECK(today.help().record_at(at).has_value());
            CHECK(s.help().record_at({at.x, at.y + lower}) == today.help().record_at(at));
        };
        same({20, 20}, 0);
        same({500, 200}, 0);
        same({500, 280}, down / 2);
        same({500, 380}, down / 2);
        same({500, 428}, down);
        for (const std::int32_t x : {30, 240, 371 + p.clear_x(), 470 + p.cancel_x(), 560 + p.build_x()}) {
            same({x, 450}, down);
        }
        for (auto* screen : {&today, &s}) {
            click(*screen, 100, 176);
            REQUIRE(screen->weapon_box() != nullptr);
        }
        same({152 + e / 2, 273}, down / 2);
        same({0, 470}, down);
        same({959, 5}, 0);
        click(s, e / 2 + 152, 273 + down / 2);  // a filter of the box in the middle
        REQUIRE(s.weapon_box() != nullptr);
        click(s, e / 2 - 1, 240 + down / 2);
        CHECK(s.weapon_box() == nullptr);
        CHECK(s.click_sound({461 + p.cancel_x(), 443 + down}) == ui::ClickSound::button);
        CHECK(s.click_sound({461 + p.cancel_x(), 442 + down}) == ui::ClickSound::none);
        CHECK(click(s, 374 + p.clear_x(), 450 + down) == Kind::stay);
        CHECK(s.design().spec().weapons[0].weapon == 0);
    }
}

TEST_CASE("tall ship design: the background is continued, its ends stay", "[ui][ship_design][tall]") {
    const auto original = test::patterned_painting();
    for (const std::int32_t w : {640, 854, 960, 1280}) {
        const render::Sprite wide = ui::make_wide_design_background(*original, ui::DesignPlaces::for_canvas({w, 480}));
        for (const std::int32_t h : {480, 525, 526, 533, 540, 600, 720}) {
            CAPTURE(w, h);
            const render::Sprite tall =
                ui::make_wide_design_background(*original, ui::DesignPlaces::for_canvas({w, h}));
            CHECK(tall.size == render::Size{w, h});
            CHECK(test::tall_faults(wide, tall, 220, 60) == 0);
        }
    }
}

TEST_CASE("height change: the ship design screen", "[ui][tall]") {
    auto painted = std::make_shared<ui::ShipDesignArt>();
    painted->background = test::patterned_painting();
    test::check_height_change([&] { return std::make_unique<ui::ShipDesignScreen>(editor(), painted); },
                              ui::kDesignLargest);
}

TEST_CASE("ship design screen: the name is a text field in the Remake, in Classic as before (#1459)",
          "[ui][ship_design][text-edit]") {
    for (const bool classic : {false, true}) {
        CAPTURE(classic);
        auto art = std::make_shared<ui::ShipDesignArt>();
        auto fonts = std::make_shared<render::FontSet>();
        fonts->faces[4].advance.fill(6);  // and 2 between the letters
        art->fonts = fonts;
        test::FieldStack f(classic);
        auto& s = f.open<ui::ShipDesignScreen>(editor(), art);
        f.click({60, 25});
        REQUIRE(s.typing());
        f.type("bcl");
        f.key(ui::Key::left);
        f.key(ui::Key::left);
        f.type("1");  // the number of a design slot, L clears the parts: letters here
        CHECK(*s.typing() == (classic ? "Abcl1" : "Ab1cl"));
        f.clipboard = std::string(100, 'w');
        f.ctrl('v');
        CHECK(s.typing()->size() <= 14);
        CHECK((s.typing()->find('w') != std::string::npos) == !classic);
        f.key(ui::Key::backspace);  // it is full
        f.click({28 + 8, 25});
        f.type("z");
        CHECK((s.typing()->substr(0, 2) == "Az") == !classic);
        f.key(ui::Key::escape);
        CHECK_FALSE(s.typing());
        CHECK(s.design().name() == "A");
    }
}

TEST_CASE("ship design screen: marking letters of the name ends when another window opens",
          "[ui][ship_design][text-edit]") {
    auto art = std::make_shared<ui::ShipDesignArt>();
    auto fonts = std::make_shared<render::FontSet>();
    fonts->faces[4].advance.fill(6);
    art->fonts = fonts;
    test::FieldStack f(false);
    auto& s = f.open<ui::ShipDesignScreen>(editor(), art);
    f.click({60, 25});
    f.type("bc");
    f.lose_release({28, 25}, {28 + 24, 25});
    f.type("x");
    CHECK(*s.typing() == "xAbc");
}

TEST_CASE("ship design screen: the mouse reaches the end of the longest name in the Remake (#2570)",
          "[ui][ship_design][text-edit]") {
    for (const bool classic : {false, true}) {
        CAPTURE(classic);
        auto art = std::make_shared<ui::ShipDesignArt>();
        auto fonts = std::make_shared<render::FontSet>();
        fonts->faces[4].advance.fill(10);  // and two pixels between the letters
        art->fonts = fonts;
        test::FieldStack f(classic);
        auto& s = f.open<ui::ShipDesignScreen>(editor(), art);
        f.click({60, 25});
        REQUIRE(s.typing());
        f.type("bcdefghijk");
        REQUIRE(*s.typing() == "Abcdefghijk");  // 132 pixels
        f.click({28 + 11 * 12 - 2, 25});        // on the last letter, behind the original's field
        CHECK(s.typing().has_value() == !classic);
        if (!classic) {
            f.key(ui::Key::home);
            f.click({28 + 11 * 12 - 2, 25});
            f.key(ui::Key::backspace);
            REQUIRE(s.typing());
            CHECK(*s.typing() == "Abcdefghij");
        }
    }
}

TEST_CASE("lost press: ship design (#1507)", "[ui][lost-press]") {
    lost_press::check<ui::ShipDesignScreen>(
        [] { return std::make_unique<ui::ShipDesignScreen>(editor(), std::make_shared<ui::ShipDesignArt>()); },
        {.points = {{24, 174}, {60, 174}, {150, 60}, {100, 180}}});
    // A count button held does not go on counting.
    ui::ShipDesignScreen counts = make();
    ui::ShipDesignScreen once = make();
    for (ui::ShipDesignScreen* s : {&counts, &once}) {
        (void)s->handle(lost_press::mouse(ui::InputEvent::Type::mouse_down, {24, 174}, ui::MouseButton::left));
    }
    (void)once.handle(lost_press::mouse(ui::InputEvent::Type::mouse_up, {24, 174}, ui::MouseButton::left));
    counts.press_lost();
    for (int t = 0; t < 200; ++t) {
        (void)counts.tick();
        (void)once.tick();
    }
    CHECK(lost_press::picture(counts) == lost_press::picture(once));
}

// The keys of the original's fields (read from the running game 2026-12-27, #1560).
TEST_CASE("ship design screen: Classic's keys", "[ui][ship_design][classic]") {
    using ui::Key;
    for (const bool classic : {true, false}) {
        CAPTURE(classic);
        auto made = std::make_unique<ui::ShipDesignScreen>(editor(), std::make_shared<ui::ShipDesignArt>());
        const auto& s = *made;
        openmoo2::test::KeyWalk walk(std::move(made), classic);
        const auto press = [&walk](render::Point at) {
            walk.point(at);
            for (const auto type : {ui::InputEvent::Type::mouse_down, ui::InputEvent::Type::mouse_up}) {
                ui::InputEvent e;
                e.type = type;
                e.pos = at;
                walk.stack.handle(e);
            }
        };
        press({300, 175});
        REQUIRE(s.weapon_box() != nullptr);
        const auto all = s.weapon_box()->rows.size();
        walk.letter('m');  // a filter
        CHECK(s.weapon_box()->rows.size() != all);
        walk.letter('m');
        for (int n = 0; n < 40; ++n) {
            walk.letter('-');  // to the first line
        }
        CHECK(s.weapon_box()->scroll.first() == 0);
        walk.press({Key::down});  // in the Remake it shows the mark
        CHECK(s.weapon_box()->scroll.first() == 0);
        CHECK(walk.stack.marked_place().has_value() == !classic);
        walk.letter('+');
        CHECK(s.weapon_box()->scroll.first() == 1);
        walk.letter('a');  // ACCEPT
        CHECK(s.weapon_box() == nullptr);
        walk.letter('l');  // CLEAR
        CHECK(s.design().spec().weapons[0].weapon == 0);
        walk.press({Key::escape});
        CHECK(walk.stack.finished());
    }
}

namespace {

// The screen in a stack, what it stores is counted.
struct DesignWalk {
    int stored = 0;
    const ui::ShipDesignScreen* screen = nullptr;
    openmoo2::test::KeyWalk keys;
    explicit DesignWalk(bool classic = false) : keys(make_screen(), classic) {}

private:
    std::unique_ptr<ui::Screen> make_screen() {
        auto made = std::make_unique<ui::ShipDesignScreen>(
            editor(), std::make_shared<ui::ShipDesignArt>(),
            [](int k) -> std::optional<sim::DesignEditor> { return editor(k); },
            [this](const sim::DesignEditor&) {
                ++stored;
                return ui::Transition::pop();
            });
        made->set_fill([](sim::DesignEditor& ship) { ship.set_name("Filled"); });
        screen = made.get();
        return made;
    }
};
// The areas of the main screen.
constexpr std::size_t kHull = 0, kPanels = 1, kWeapons = 2, kSpecials = 3, kButtons = 4;

}  // namespace

TEST_CASE("ship design with keys: a ship from its size to BUILD (#1970)", "[ui][ship_design][mark]") {
    using ui::Key;
    DesignWalk w;
    const auto& s = *w.screen;
    w.keys.press({Key::down});  // shows the mark on the first weapon
    CHECK(w.keys.area() == kWeapons);
    CHECK(s.weapon_box() == nullptr);
    // The size.
    w.keys.to_area(kHull);
    w.keys.press({Key::down, Key::enter});
    CHECK(s.design().spec().hull == 2);
    // The shield.
    w.keys.to_area(kPanels);
    w.keys.press({Key::enter});
    REQUIRE(s.part_box() != nullptr);
    CHECK_FALSE(s.part_box()->computer);
    const int shield = s.design().spec().shield;
    w.keys.press({Key::down, Key::enter});
    CHECK(s.part_box() == nullptr);
    CHECK(s.design().spec().shield != shield);
    CHECK(w.keys.area() == kPanels);  // where the box was opened
    // One more of the weapon, as fast as somebody types; then the first empty row and a weapon of its list.
    w.keys.to_area(kWeapons);
    w.keys.press({Key::left, Key::left, Key::enter});
    w.keys.press_quickly(Key::enter);
    CHECK(s.design().spec().weapons[0].count == 3);
    w.keys.press({Key::right, Key::right, Key::down, Key::enter});
    REQUIRE(s.weapon_box() != nullptr);
    CHECK(s.weapon_box()->choice.weapon == 0);  // the mark begins on it
    do {                                        // the first beam with modifications
        w.keys.press({Key::down, Key::enter});
        REQUIRE(s.weapon_box() != nullptr);
    } while (s.weapon_box()->kind != 0 || s.weapon_box()->allowed_mods == 0);
    const int weapon = s.weapon_box()->choice.weapon;
    CHECK(weapon > 0);
    w.keys.press({Key::tab, Key::tab, Key::down, Key::enter});  // filters, arcs
    CHECK(s.weapon_box()->choice.arc == 2);
    w.keys.press({Key::tab, Key::enter});  // modifications
    CHECK(s.weapon_box()->choice.mods != 0);
    w.keys.press({Key::tab, Key::enter});  // ACCEPT
    CHECK(s.weapon_box() == nullptr);
    CHECK(s.design().spec().weapons[1].weapon == weapon);
    CHECK(s.design().spec().weapons[1].arc == 2);
    CHECK(w.keys.area() == kWeapons);
    // A special system.
    w.keys.to_area(kSpecials);
    w.keys.press({Key::enter});
    REQUIRE(s.special_box() != nullptr);
    w.keys.press({Key::down, Key::enter});
    CHECK(s.special_box() == nullptr);
    CHECK(s.design().special_at(0) > 0);
    // The name.
    w.keys.to_area(kHull);
    w.keys.press({Key::left});
    while (!s.typing()) {
        w.keys.press({Key::up, Key::enter});
    }
    w.keys.letter('Q');
    w.keys.press({Key::enter});
    CHECK_FALSE(s.typing());
    CHECK(s.design().name() == "AQ");  // typed behind the old name, as without the tools of a text field
    // The buttons begin on the one that leaves the old design as it is.
    w.keys.to_area(kButtons);
    CHECK(w.keys.stack.marked_place()->x == ui::kDesignCancelAt.x);
    CHECK(w.stored == 0);
    w.keys.press({Key::right, Key::enter});
    CHECK(w.stored == 1);
    CHECK(w.keys.stack.finished());
}

TEST_CASE("ship design with keys: every place can be reached and does what is lit (#1970)", "[ui][ship_design][mark]") {
    using ui::Key;
    for (const render::Size canvas : {render::Size{640, 480}, render::Size{854, 480}, render::Size{960, 540}}) {
        CAPTURE(canvas.w);
        DesignWalk w;
        w.keys.stack.set_canvas(canvas);
        w.keys.wait(1);
        const auto& s = *w.screen;
        CHECK(openmoo2::test::arrows_reach_areas(s.mark_fields()));
        w.keys.to_area(kPanels);
        w.keys.press({Key::right, Key::down, Key::enter});
        REQUIRE(s.part_box() != nullptr);
        CHECK(s.part_box()->computer);
        CHECK(openmoo2::test::arrows_reach_areas(s.mark_fields()));
        w.keys.press({Key::escape});
        CHECK(s.part_box() == nullptr);
        // Every line of the long lists, with the arrow alone; at the end it goes round.
        for (const std::size_t area : {kWeapons, kSpecials}) {
            w.keys.to_area(area);
            w.keys.press({Key::enter});
            REQUIRE((s.weapon_box() != nullptr || s.special_box() != nullptr));
            CHECK(openmoo2::test::arrows_reach_areas(s.mark_fields()));
            const std::size_t rows =
                s.weapon_box() != nullptr ? s.weapon_box()->rows.size() : s.special_box()->options.size();
            REQUIRE(rows > 10);
            std::vector<std::int64_t> seen;
            w.keys.press({Key::tab});
            w.keys.press({Key::tab});
            w.keys.to_area(0);
            for (std::size_t n = 0; n < rows; ++n) {
                seen.push_back(s.marked_name().value_or(-1));
                w.keys.press({Key::down});
            }
            CHECK(s.marked_name() == seen.front());
            std::ranges::sort(seen);
            CHECK(std::ranges::unique(seen).empty());
            w.keys.press({Key::escape});
            CHECK(w.keys.area() == area);
        }
        CHECK(w.keys.stack.size() == 1);
    }
}

TEST_CASE("ship design with keys: the light stays on a count button that has come to its end (#1970)",
          "[ui][ship_design][mark]") {
    using ui::Key;
    DesignWalk w;
    const auto& s = *w.screen;
    w.keys.to_area(kWeapons);
    w.keys.press({Key::left, Key::left, Key::enter, Key::right, Key::enter});
    CHECK(s.design().spec().weapons[0].count == 1);
    const auto lit = w.keys.stack.marked_place();
    w.keys.press({Key::enter, Key::enter});  // nothing to take away any more
    CHECK(s.design().spec().weapons[0].count == 1);
    CHECK(w.keys.stack.marked_place() == lit);
    CHECK(s.weapon_box() == nullptr);
}

TEST_CASE("ship design with keys: a second quick Enter does nothing in the box it has opened (#1970)",
          "[ui][ship_design][mark]") {
    using ui::Key;
    DesignWalk w;
    const auto& s = *w.screen;
    w.keys.to_area(kWeapons);
    w.keys.press({Key::enter});
    REQUIRE(s.weapon_box() != nullptr);
    w.keys.press_quickly(Key::enter);
    CHECK(s.weapon_box() != nullptr);
    CHECK(s.weapon_box()->choice.weapon == 3);
}

TEST_CASE("ship design with keys: Classic knows none of it (#1970)", "[ui][ship_design][mark][classic]") {
    using ui::Key;
    DesignWalk w(true);
    const auto before = w.screen->design().spec();
    w.keys.press({Key::tab, Key::down, Key::right, Key::tab, Key::space, Key::page_down, Key::home, Key::enter});
    CHECK_FALSE(w.keys.stack.marked_place());
    CHECK(w.screen->design().spec() == before);
    CHECK(w.screen->weapon_box() == nullptr);
    CHECK(w.screen->special_box() == nullptr);
    CHECK(w.stored == 0);
    CHECK(w.keys.stack.size() == 1);
}

// The box closes by the key: in the Remake the release of the line held there presses nothing of the editor.
TEST_CASE("ship design screen: Escape with a component line held leaves the editor alone", "[ui][ship_design]") {
    const bool original = GENERATE(false, true);
    CAPTURE(original);
    struct Below final : ui::Screen {
        [[nodiscard]] std::string_view name() const noexcept override { return "below"; }
        ui::Transition handle(const ui::InputEvent&) override { return ui::Transition::stay(); }
        void draw(ui::Surface&) override {}
    };
    auto owned = std::make_unique<ui::ShipDesignScreen>(
        editor(), std::make_shared<ui::ShipDesignArt>(),
        [](int k) -> std::optional<sim::DesignEditor> { return editor(k); },
        [](const sim::DesignEditor&) { return ui::Transition::pop(); });
    ui::ShipDesignScreen& s = *owned;
    ui::ScreenStack stack;
    stack.set_original_keys([original] { return original; });
    stack.push(std::make_unique<Below>());
    stack.push(std::move(owned));
    const auto mouse = [&stack](ui::InputEvent::Type type, std::int32_t x, std::int32_t y) {
        ui::InputEvent e;
        e.type = type;
        e.button = ui::MouseButton::left;
        e.pos = {x, y};
        stack.handle(e);
    };
    mouse(ui::InputEvent::Type::mouse_down, 520, 75);
    mouse(ui::InputEvent::Type::mouse_up, 520, 75);
    REQUIRE(s.part_box() != nullptr);
    mouse(ui::InputEvent::Type::mouse_down, 100, 109 + 73 + 14 + 5);
    ui::InputEvent escape;
    escape.type = ui::InputEvent::Type::key_down;
    escape.key = ui::Key::escape;
    stack.handle(escape);
    REQUIRE((s.part_box() != nullptr) == original);   // Classic: the key waits for the release (#2473)
    mouse(ui::InputEvent::Type::mouse_up, 495, 455);  // CANCEL; in Classic the click closes the box, the key the editor
    stack.tick();
    CHECK(stack.size() == (original ? 1U : 2U));
}

// Seen in the original on 2026-12-29 (#2437): the red box opens when the button is let go and stays; the next click
// closes it, when that one is let go.
TEST_CASE("ship design screen: the click that brings a refusal leaves it open", "[ui][ship_design][classic][clicks]") {
    using openmoo2::test::mouse_part;
    using Type = ui::InputEvent::Type;
    auto art = std::make_shared<ui::ShipDesignArt>();
    formats::StringTable strings;
    strings.strings.assign(100, "no");
    art->texts.h = std::make_shared<const formats::StringTable>(std::move(strings));
    for (const bool classic : {true, false}) {
        for (const render::Point from : {render::Point{520, 75}, render::Point{5, 5}}) {
            CAPTURE(classic, from.x);
            ui::ScreenStack stack;
            stack.set_original_keys([classic] { return classic; });
            auto made = std::make_unique<ui::ShipDesignScreen>(editor(0, false), art);
            const ui::ShipDesignScreen& s = *made;
            stack.push(std::move(made));
            mouse_part(stack, Type::mouse_down, from);
            mouse_part(stack, Type::mouse_move, {520, 75});
            CHECK(s.warning().empty());
            mouse_part(stack, Type::mouse_up, {520, 75});
            REQUIRE(s.warning() == "no");
            mouse_part(stack, Type::mouse_down, {300, 300});
            CHECK(s.warning() == "no");
            mouse_part(stack, Type::mouse_up, {300, 300});
            CHECK(s.warning().empty());
        }
    }
}
