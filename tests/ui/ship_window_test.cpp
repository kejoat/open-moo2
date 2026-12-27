// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The window with all data of a ship without game data (issue #268, docs/re/ship-window.md): opening it, typing a new
// name, closing it, and the shield round a ship of a battle. Comparison with captures: ship_window_data_test.cpp.
#include "openmoo2/ui/ship_window.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <optional>
#include <string>

#include "field_stack.hpp"
#include "held_walk.hpp"
#include "key_walk.hpp"
#include "lost_press.hpp"
#include "openmoo2/ui/access.hpp"
#include "openmoo2/ui/fleet_panel.hpp"
#include "openmoo2/ui/fleets_screen.hpp"
#include "openmoo2/ui/screen_stack.hpp"
#include "speed_fixture.hpp"

using namespace openmoo2;

namespace {

// Every glyph is `width` columns wide.
std::shared_ptr<const ui::ShipWindowArt> art_with(std::uint8_t width) {
    auto fonts = std::make_shared<render::FontSet>();
    for (auto& face : fonts->faces) {
        face.advance.fill(width);
    }
    auto art = std::make_shared<ui::ShipWindowArt>();
    art->fonts = fonts;
    return art;
}

// A view of a ship with that name.
sim::ShipWindowView ship(std::string_view name) {
    sim::ShipWindowView v;
    for (std::size_t k = 0; k < name.size(); ++k) {
        v.record.w8(0, static_cast<int>(k), static_cast<unsigned char>(name[k]));
    }
    return v;
}

// Input events for the screen under test.
ui::InputEvent click(std::int32_t x, std::int32_t y, ui::MouseButton button = ui::MouseButton::left) {
    ui::InputEvent e;
    e.type = ui::InputEvent::Type::mouse_down;
    e.pos = {x, y};
    e.button = button;
    return e;
}

// Input events for the screen under test.
ui::InputEvent key(ui::Key k, char c = 0) {
    ui::InputEvent e;
    e.type = ui::InputEvent::Type::key_down;
    e.key = k;
    e.character = c;
    return e;
}

// A point on the name field.
constexpr render::Point kOnName{ui::kShipNameField.x + 3, ui::kShipNameField.y + 3};

// The window and the new name it reported.
struct Window {
    std::optional<std::string> renamed{};
    ui::ShipWindowScreen screen;

    explicit Window(std::string_view name, std::uint8_t width = 5)
        : screen(ship(name), art_with(width), [this](const std::string& n) { renamed = n; }) {}

    void type(std::string_view text) {
        for (const char c : text) {
            screen.handle(c == ' ' ? key(ui::Key::space) : key(ui::Key::character, c));
        }
    }
    bool closes(const ui::InputEvent& e) { return screen.handle(e).kind == ui::Transition::Kind::pop; }
};

}  // namespace

TEST_CASE("ship window: a left click closes it, the right button and the rest of the name's window do not",
          "[ui][ship-window]") {
    Window w("Old");
    CHECK(!w.closes(click(300, 300, ui::MouseButton::right)));
    CHECK(!w.closes(click(kOnName.x + ui::kShipNameField.w + 4, kOnName.y)));
    CHECK(!w.closes(key(ui::Key::character, 'a')));
    CHECK(w.closes(click(300, 300)));
    CHECK(!w.renamed);
    CHECK(Window("Old").closes(key(ui::Key::escape)));
}

TEST_CASE("ship window: a click on the name starts typing, closing gives the ship the name", "[ui][ship-window]") {
    Window w("Old");
    w.type("x");
    CHECK(!w.screen.typing());  // nothing without the click
    CHECK(!w.closes(click(kOnName.x, kOnName.y)));
    REQUIRE(w.screen.typing());
    CHECK(*w.screen.typing() == "Old");
    w.screen.handle(key(ui::Key::backspace));  // the first one empties the field
    CHECK(w.screen.typing()->empty());
    w.type(" New 1");
    w.screen.handle(key(ui::Key::backspace));
    CHECK(*w.screen.typing() == " New ");
    CHECK(w.closes(click(300, 300)));
    CHECK(w.renamed == "New");
}

TEST_CASE("ship window: Enter keeps a typed name, Escape and an empty field bring the old one back",
          "[ui][ship-window]") {
    Window w("Old");
    w.closes(click(kOnName.x, kOnName.y));
    w.type("er");
    CHECK(!w.closes(key(ui::Key::escape)));
    CHECK(!w.screen.typing());
    w.closes(click(kOnName.x, kOnName.y));
    w.screen.handle(key(ui::Key::backspace));
    CHECK(!w.closes(key(ui::Key::enter)));
    CHECK(w.closes(click(300, 300)));
    CHECK(!w.renamed);

    Window kept("Old");
    kept.closes(click(kOnName.x, kOnName.y));
    kept.type("er");
    CHECK(!kept.closes(key(ui::Key::enter)));
    CHECK(kept.closes(click(300, 300)));
    CHECK(kept.renamed == "Older");
}

TEST_CASE("ship window: a name has at most 14 letters and the width of the field", "[ui][ship-window]") {
    Window narrow("", 1);
    narrow.closes(click(kOnName.x, kOnName.y));
    narrow.type("abcdefghijklmnopqrst");
    CHECK(narrow.screen.typing()->size() == 14);
    Window wide("", 20);
    wide.closes(click(kOnName.x, kOnName.y));
    wide.type("abcdefghijkl");
    CHECK(wide.screen.typing()->size() == 6);  // five fill 100 of 103 columns, one more may stand out
}

TEST_CASE("ship window: in a battle the name stays", "[ui][ship-window]") {
    sim::ShipWindowView v = ship("Old");
    v.battle = true;
    ui::ShipWindowScreen screen(std::move(v), art_with(5));
    CHECK(screen.handle(click(kOnName.x, kOnName.y)).kind == ui::Transition::Kind::pop);
}

TEST_CASE("ship window: a right click on an own ship of the fleet panel opens it", "[ui][fleet-panel][ship-window]") {
    for (const bool own : {true, false}) {
        sim::FleetPanelView v;
        v.viewer = 0;
        v.owner = own ? 0 : 1;
        v.star = 1;
        v.ships.resize(3);
        v.ships[1].slot = 11;
        const auto cell = ui::fleet_panel_layout(v, {100, 100}).cell(1);
        std::optional<int> opened;
        ui::FleetPanelHooks hooks;
        hooks.ship_window = [&opened](ui::FleetPanel&, std::uint16_t slot) {
            opened = slot;
            return ui::Transition::stay();
        };
        ui::FleetPanel panel(v, std::make_shared<ui::FleetPanelArt>(), {100, 100}, std::move(hooks));
        openmoo2::test::walk_held(panel);
        panel.handle(click(cell.x + 10, cell.y + 10, ui::MouseButton::right));
        CHECK(opened == (own ? std::optional<int>{11} : std::nullopt));
    }
}

TEST_CASE("battle portrait: a side of the shield loses its outer outlines with its points", "[ui][ship-window]") {
    // A ship of one pixel, masks that leave everything open except one side: the left half of the canvas.
    const auto mask = [](auto inside) {
        auto s = std::make_shared<render::Sprite>();
        s->size = {ui::kPortraitSize, ui::kPortraitSize};
        s->coding = render::Sprite::Coding::raw;
        for (std::int32_t at = 0; at < s->size.w * s->size.h; ++at) {
            s->bytes.push_back(inside(at % s->size.w) ? 1 : 0);
        }
        return s;
    };
    constexpr std::int32_t kShipX = 16 + 20, kShipY = 11 + 20;
    ui::BattlePortraitArt art;
    art.fonts = std::make_shared<render::FontSet>();
    art.gaps.fill(mask([](std::int32_t) { return false; }));
    for (auto& turn : art.sides) {
        turn.fill(mask([](std::int32_t x) { return x > kShipX; }));
        turn[0] = mask([](std::int32_t x) { return x < kShipX; });
    }
    render::Sprite picture;
    picture.size = {41, 41};
    picture.coding = render::Sprite::Coding::raw;
    picture.bytes.assign(41 * 41, 0);
    picture.bytes[20 * 41 + 20] = 200;
    namespace sf = sim::sf;
    sim::RecordTable r(313, 1);
    r.w8(0, 0x23, 0);
    r.w8(0, sf::shield_type, 1);
    r.w16(0, sf::shield_max, 5);
    r.w16(0, sf::shield_hp, 30);
    r.w16(0, sf::speed, 10);
    const std::array<int, 4> points{10, 20, 20, 20};
    for (int side = 0; side < 4; ++side) {
        r.w16(0, sf::shield_facing + 2 * side, points[static_cast<std::size_t>(side)]);
    }
    ui::Surface surface;
    ui::draw_battle_portrait(surface, art, picture, r, 0, nullptr, {0, 0});
    const auto at = [&surface](std::int32_t x) { return surface.pixels().at({kShipX + x, kShipY}); };
    CHECK(at(0) == 200);
    CHECK(at(1) == 0);  // the gap: four outlines that are taken away
    CHECK(at(4) == 0);
    CHECK(at(5) == 0x51);
    CHECK(at(6) == 0x52);
    CHECK(at(7) == 0);
    CHECK(at(-5) == 0x51);
    CHECK(at(-6) == 0);  // this side holds less than 11 points

    r.w16(0, sf::shield_hp, 0);
    surface.pixels().fill(0);
    ui::draw_battle_portrait(surface, art, picture, r, 0, nullptr, {0, 0});
    CHECK(at(5) == 0);
}

TEST_CASE("ship window: a draw never moves anything, the picture follows the screen clock (#277)",
          "[ui][ship-window][speed]") {
    speed_test::check_screen_speed([] { return std::make_unique<ui::ShipWindowScreen>(ship("Old"), art_with(5)); });
}

TEST_CASE("ship window: the name is a text field in the Remake, in Classic as before (#1459)",
          "[ui][ship-window][text-edit]") {
    for (const bool classic : {false, true}) {
        CAPTURE(classic);
        std::string renamed;
        test::FieldStack f(classic);
        auto& window =
            f.open<ui::ShipWindowScreen>(ship("Olde"), art_with(5), [&](const std::string& n) { renamed = n; });
        f.click(kOnName);
        REQUIRE(window.typing());
        f.key(ui::Key::left);
        f.type("r");
        CHECK(*window.typing() == (classic ? "Older" : "Oldre"));
        f.clipboard = "Old Ship";
        f.ctrl('a');
        f.ctrl('v');
        CHECK((*window.typing() == "Old Ship") == !classic);
        if (!classic) {
            // The first letter stands at x 272 (docs/re/ship-window.md); 5 pixels a letter.
            f.drag({272 + 3 * 5, kOnName.y}, {500, 300});
            REQUIRE(f.stack.size() == 1);  // the click outside closes it, the end of a marking does not
            f.type("s");
            CHECK(*window.typing() == "Olds");
        }
        f.key(ui::Key::enter);
        CHECK_FALSE(window.typing());
        f.click({500, 300});
        CHECK(f.stack.finished());
        CHECK((renamed == "Olds") == !classic);
    }
}

TEST_CASE("ship window: marking letters of the name ends when another window opens", "[ui][ship-window][text-edit]") {
    test::FieldStack f(false);
    auto& window = f.open<ui::ShipWindowScreen>(ship("Olde"), art_with(5), [](const std::string&) {});
    f.click(kOnName);
    REQUIRE(window.typing());
    f.lose_release({272, kOnName.y}, {272 + 15, kOnName.y});
    f.type("x");
    CHECK(*window.typing() == "xOlde");
}

TEST_CASE("lost press: ship window (#1507)", "[ui][lost-press]") {
    lost_press::check<ui::ShipWindowScreen>(
        [] { return std::make_unique<ui::ShipWindowScreen>(ship("Old"), art_with(5)); });
}

// The original's window has no key at all (docs/re/ship-window.md); its name field has.
TEST_CASE("ship window: in Classic Escape does not close it (#1560)", "[ui][ship-window][classic]") {
    using ui::Key;
    for (const bool classic : {true, false}) {
        CAPTURE(classic);
        openmoo2::test::KeyWalk walk(
            std::make_unique<ui::ShipWindowScreen>(ship("Old"), art_with(5), [](const std::string&) {}), classic);
        walk.point(kOnName);
        for (const auto type : {ui::InputEvent::Type::mouse_down, ui::InputEvent::Type::mouse_up}) {
            ui::InputEvent e;
            e.type = type;
            e.pos = kOnName;
            walk.stack.handle(e);
        }
        REQUIRE(walk.stack.top()->takes_text());
        walk.press({Key::escape});  // ends the typing
        REQUIRE_FALSE(walk.stack.finished());
        CHECK_FALSE(walk.stack.top()->takes_text());
        walk.press({Key::escape});
        CHECK(walk.stack.finished() == !classic);
    }
}

// Red and green squares alone told it (#1599).
TEST_CASE("ship window: with the signs a torpedo tube that still loads is an empty frame",
          "[ui][ship-window][access]") {
    sim::ShipWindowView v = ship("A");
    v.record.w16(0, sim::sf::weapon(0, sim::sf::w_id), 1);
    v.record.w8(0, sim::sf::weapon(0, sim::sf::w_count), 1);
    v.record.w16(0, sim::sf::weapon(0, sim::sf::w_ammo), 1);  // one round to wait
    v.weapon_kind[0] = 2;
    v.weapon_reload[0] = 3;
    const auto art = art_with(4);
    // Colours of the squares, wherever the table stands: the insides of a waiting and of a loaded one.
    const auto count = [&](std::uint8_t colour) {
        ui::Surface surface;
        surface.fill(3);
        ui::draw_ship_window(surface, *art, v, std::nullopt, false);
        return std::ranges::count(surface.pixels().pixels(), colour);
    };
    constexpr std::uint8_t kWaits = 0x4B, kLoaded = 0x54;
    CHECK(count(kWaits) == 25);
    CHECK(count(kLoaded) == 50);
    ui::set_access_look({.signs = true});
    CHECK(count(kWaits) == 0);
    CHECK(count(kLoaded) == 50);
    CHECK(count(0x49) == 24);  // its frame stays
    ui::set_access_look({});
}
