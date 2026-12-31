// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The window with all data of a ship without game data (issue #268, docs/re/ship-window.md): opening it, typing a new
// name, closing it, and the shield round a ship of a battle. Comparison with captures: ship_window_data_test.cpp.
#include "openmoo2/ui/ship_window.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <optional>
#include <string>
#include <vector>

#include "field_stack.hpp"
#include "held_walk.hpp"
#include "key_walk.hpp"
#include "lost_press.hpp"
#include "openmoo2/ui/access.hpp"
#include "openmoo2/ui/battle_access.hpp"
#include "openmoo2/ui/fleet_panel.hpp"
#include "openmoo2/ui/fleets_screen.hpp"
#include "openmoo2/ui/screen_stack.hpp"
#include "openmoo2/ui/ship_design_screen.hpp"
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

// The same with letters that are seen: 5 columns and 6 rows of each.
static std::shared_ptr<ui::ShipWindowArt> lettered_art(std::uint8_t advance) {
    auto art = std::make_shared<ui::ShipWindowArt>(*art_with(advance));
    auto fonts = std::make_shared<render::FontSet>(*art->fonts);
    for (auto& face : fonts->faces) {
        face.height = 6;
        for (std::size_t c = '0'; c <= 'z'; ++c) {
            for (std::int16_t x = 0; x < 5; ++x) {
                face.glyphs[c].push_back({x, 0, 1});
            }
        }
    }
    art->fonts = fonts;
    return art;
}

TEST_CASE("ship window: wide names stay in their columns only in the Remake", "[ui][ship-window][classic]") {
    namespace sf = sim::sf;
    struct Background final : ui::Screen {
        [[nodiscard]] std::string_view name() const noexcept override { return "background"; }
        [[nodiscard]] bool wide() const noexcept override { return true; }
        [[nodiscard]] render::Size largest_canvas() const noexcept override { return {2240, 960}; }
        [[nodiscard]] bool shows_more(render::Size, render::Size) const override { return true; }
        ui::Transition handle(const ui::InputEvent&) override { return ui::Transition::stay(); }
        void draw(ui::Surface& surface) override { surface.fill(0); }
    };
    auto view = ship("A");
    view.record.w8(0, sf::specials, 6);  // systems 1 and 2
    view.record.w8(0, sf::damaged_specials, 6);
    view.record.w8(0, sf::armour_type, 1);
    view.record.w8(0, sf::shield_type, 1);
    view.record.w16(0, sf::shield_hp, 32767);
    view.record.w16(0, sf::shield_hp_max, 32767);
    view.record.w16(0, sf::weapon(0, sf::w_id), 1);
    view.record.w8(0, sf::weapon(0, sf::w_count), 1);
    view.record.w16(0, sf::weapon(0, sf::w_mods), 7);
    auto art = lettered_art(9);
    auto names = std::make_shared<std::vector<std::string>>(600, "A");
    art->texts.names = names;
    render::TextStyle body;
    body.font = 1;
    const int points = render::text_width(*art->fonts, body, "(32767/32767)");
    struct Row {
        std::size_t name, length;
        int y, start, end;  // end is the first column to leave untouched
    };
    constexpr int mark = ui::kBattleMarkSize + 2;
    const std::vector<Row> rows{
        {ui::kDesignNameArmour + 1, 23, 118, 165, 321},       {ui::kDesignNameShield + 1, 25, 160, 165, 321 - points},
        {ui::kDesignNameWeapon + 1, 28, 209, 8, 155},         {ui::kDesignNameMod, 16, 209, 208, 320},
        {ui::kDesignNameSpecial + 1, 34, 320, 8 + mark, 168}, {ui::kDesignNameSpecial + 2, 34, 320, 168 + mark, 321}};
    for (const bool remake : {false, true}) {
        for (const bool battle : {false, true}) {
            view.battle = battle;
            for (const int width : {640, 1120}) {
                for (const int factor : {1, 2}) {
                    if (!remake && factor > 1) {
                        continue;
                    }
                    const render::Size size{width * factor, 480 * factor};
                    ui::set_access_look({.signs = remake, .large_boxes = factor > 1});
                    ui::ScreenStack stack;
                    stack.push(std::make_unique<Background>());
                    auto window = std::make_unique<ui::ShipWindowScreen>(view, art);
                    if (remake) {
                        window->centre_name();
                    }
                    const auto* shown = window.get();
                    stack.push(std::move(window));
                    stack.set_canvas(size, {.now = factor > 1, .box_factor = factor});
                    ui::Surface reference;
                    stack.draw(reference);
                    REQUIRE(reference.pixels().size() == size);
                    const int left = shown->frame_x() + 159, top = shown->frame_y() + 46;
                    for (const Row& row : rows) {
                        CAPTURE(remake, battle, width, factor, row.name);
                        ui::Surface wide;
                        (*names)[row.name].assign(row.length, 'W');
                        stack.draw(wide);
                        (*names)[row.name] = "A";
                        int inside = 0, outside = 0;
                        for (int y = (top + row.y) * factor; y < (top + row.y + 10) * factor; ++y) {
                            for (int x = 0; x < size.w; ++x) {
                                if (wide.pixels().at({x, y}) != reference.pixels().at({x, y})) {
                                    const int column = x / factor - left;
                                    ++(column >= row.start && column < row.end ? inside : outside);
                                }
                            }
                        }
                        CHECK(inside > 0);
                        CHECK((outside == 0) == remake);
                    }
                }
            }
        }
    }
    ui::set_access_look({});
}

// The columns that differ between the window of a ship with that name and of one without: where the name is drawn.
static std::pair<std::int32_t, std::int32_t> name_columns(std::string_view name, bool centred, bool battle = false,
                                                          std::uint8_t advance = 5) {
    const auto art = lettered_art(advance);
    ui::Surface with;
    ui::Surface without;
    auto named = ship(name);
    auto nameless = ship("");
    named.battle = nameless.battle = battle;
    ui::draw_ship_window(with, *art, named, std::nullopt, false, {}, centred);
    ui::draw_ship_window(without, *art, nameless, std::nullopt, false, {}, centred);
    std::pair<std::int32_t, std::int32_t> columns{640, -1};
    for (std::int32_t y = 46; y < 70; ++y) {
        for (std::int32_t x = 0; x < 640; ++x) {
            if (with.pixels().at({x, y}) != without.pixels().at({x, y})) {
                columns = {std::min(columns.first, x), std::max(columns.second, x)};
            }
        }
    }
    return columns;
}

// The columns of the dark field behind the name; the box reaches from x 159 to 484.
static std::pair<std::int32_t, std::int32_t> field_columns(bool centred, bool battle) {
    auto view = ship("");
    view.battle = battle;
    ui::Surface surface;
    ui::draw_ship_window(surface, *art_with(5), view, std::nullopt, false, {}, centred);
    constexpr std::uint8_t kDark = 0xC7;
    std::pair<std::int32_t, std::int32_t> columns{640, -1};
    for (std::int32_t x = 0; x < 640; ++x) {
        if (surface.pixels().at({x, 50}) == kDark) {
            columns = {std::min(columns.first, x), std::max(columns.second, x)};
        }
    }
    return columns;
}

TEST_CASE("ship window: in the Remake the field behind the name stands in the window's middle (#2430)",
          "[ui][ship-window][classic]") {
    for (const bool battle : {false, true}) {
        CAPTURE(battle);
        CHECK(field_columns(false, battle) == std::pair{268, 383});  // the original's place
        const auto remake = field_columns(true, battle);
        CHECK(remake == std::pair{264, 379});
        CHECK(remake.first + remake.second == 159 + 484);
        const auto name = name_columns("Olde", true, battle);  // 20 columns, and a shadow in a battle
        CHECK(name.first == 312);
        CHECK(name.second == (battle ? 332 : 331));
        // Three empty columns behind every letter: the last ones do not push the name to the left.
        const auto wide = name_columns("Olde", true, battle, 8);
        CHECK(wide.first == 307);
        CHECK(wide.second == (battle ? 336 : 335));
    }
}

// The columns of each gap beside the dark fields for the ship, the bonuses and the officer or emblem, left to right.
static std::vector<std::int32_t> gaps(const sim::ShipWindowView& view, bool centred) {
    ui::Surface surface;
    ui::draw_ship_window(surface, *art_with(5), view, std::nullopt, false, {}, centred);
    std::vector<std::int32_t> out{0};
    bool field = false;
    for (std::int32_t x = 159; x <= 484; ++x) {
        // This row has the window colour in all three fields, and the background's colour between them.
        const bool dark = surface.pixels().at({x, 46 + 39}) == 0xC7;
        if (!dark) {
            if (field) {
                out.push_back(0);
            }
            ++out.back();
        }
        field = dark;
    }
    return out;
}

TEST_CASE("ship window: in the Remake the four gaps beside the three dark fields are equal (#2593)",
          "[ui][ship-window][classic]") {
    for (const bool battle : {false, true}) {
        CAPTURE(battle);
        auto view = ship("Old");
        view.battle = battle;
        CHECK(gaps(view, false) == std::vector<std::int32_t>{10, 10, 16, 17});  // the original's
        CHECK(gaps(view, true) == std::vector<std::int32_t>{10, 10, 10, 10});
        // The guardian and the monsters have no third field, in both modes.
        for (const auto who : {sim::SpecialOwner::guardian, sim::SpecialOwner::monster_1}) {
            view.record.w8(0, sim::sf::owner, view.layout.code(who));
            CHECK(gaps(view, false) == std::vector<std::int32_t>{10, 10, 106});
            CHECK(gaps(view, true) == std::vector<std::int32_t>{10, 10, 106});
        }
    }
}

TEST_CASE("ship window: in the Remake the field behind an officer has the rows of the portrait (#2593)",
          "[ui][ship-window][classic]") {
    // The first and last row where the field's left edge differs from the gap beside it. The first row of the lower
    // field is black in both, so it counts from the second.
    const auto rows = [](int officer, bool battle) {
        auto view = ship("Old");
        view.battle = battle;
        view.officer_portrait = officer;
        ui::Surface surface;
        ui::draw_ship_window(surface, *art_with(5), view, std::nullopt, false, {}, true);
        std::pair<std::int32_t, std::int32_t> out{640, -1};
        for (std::int32_t y = 20; y < 116; ++y) {
            if (surface.pixels().at({159 + 230, 46 + y}) != surface.pixels().at({159 + 229, 46 + y})) {
                out = {std::min(out.first, y), std::max(out.second, y)};
            }
        }
        return out;
    };
    CHECK(rows(-1, false) == std::pair{27, 105});
    CHECK(rows(-1, true) == std::pair{27, 105});
    CHECK(rows(3, false) == std::pair{22, 109});
    CHECK(rows(3, true) == std::pair{25, 112});
}

TEST_CASE("ship window: in the Remake the officer or emblem stands in the middle of the wider field (#2593)",
          "[ui][ship-window][classic]") {
    struct Sign {
        int officer;
        bool battle;
        std::int32_t first, last;  // the seen columns of a picture 73 wide
        std::pair<std::int32_t, std::int32_t> classic, remake;
    };
    // The field reaches from x 389 to 474 in the Remake, from 395 to 467 in the original.
    for (const Sign& s :
         {Sign{3, false, 0, 72, {395, 467}, {395, 467}}, Sign{3, true, 0, 72, {394, 466}, {395, 467}},
          Sign{-1, false, 4, 45, {409, 450}, {411, 452}}, Sign{-1, true, 4, 45, {409, 450}, {411, 452}}}) {
        for (const bool centred : {false, true}) {
            CAPTURE(s.officer, s.battle, centred);
            auto art = std::make_shared<ui::ShipWindowArt>(*art_with(5));
            auto view = ship("Old");
            view.battle = s.battle;
            view.officer_portrait = s.officer;
            ui::Surface without;
            ui::draw_ship_window(without, *art, view, std::nullopt, false, {}, centred);
            // One row of the picture, in a colour of its own, 20 rows down.
            const auto count = static_cast<std::uint32_t>(s.last - s.first + 1);
            render::Sprite picture{.size = {73, 88}, .runs = {{20, 0, s.first, 0, count}}};
            picture.bytes.assign(count, 0x33);
            art->portrait = std::make_shared<const render::Sprite>(std::move(picture));
            ui::Surface with;
            // White, so that the greys of a battle are none of the window's colours.
            formats::Vga6Palette palette = with.palette();
            palette[0x33] = {63, 63, 63};
            with.set_palette(palette);
            ui::draw_ship_window(with, *art, view, std::nullopt, false, {}, centred);
            std::pair<std::int32_t, std::int32_t> columns{640, -1};
            for (std::int32_t y = 46 + 40; y < 46 + 62; ++y) {
                for (std::int32_t x = 380; x < 485; ++x) {
                    if (with.pixels().at({x, y}) != without.pixels().at({x, y})) {
                        columns = {std::min(columns.first, x), std::max(columns.second, x)};
                    }
                }
            }
            CHECK(columns == (centred ? s.remake : s.classic));
        }
    }
}

TEST_CASE("ship window: in the Remake the headings of the bonuses and the crew stand in the middle, too (#2430)",
          "[ui][ship-window][classic]") {
    struct Heading {
        int message;
        std::string text;
        std::int32_t top;
        std::pair<std::int32_t, std::int32_t> classic;
    };
    // Letters 8 columns apart, 5 of them seen, and a shadow; behind the crew's name a blank and a bracket.
    for (const Heading& h : {Heading{8, "Olde", 46 + 26, {310, 339}}, Heading{31, "Olde (1)", 46 + 83, {305, 334}}}) {
        for (const bool battle : {false, true}) {
            for (const bool centred : {false, true}) {
                CAPTURE(h.message, battle, centred);
                auto view = ship("");
                view.battle = battle;
                const auto bare = lettered_art(8);
                const auto told = lettered_art(8);
                told->texts.messages[h.message] = h.text;
                ui::Surface with;
                ui::Surface without;
                ui::draw_ship_window(with, *told, view, std::nullopt, false, {}, centred);
                ui::draw_ship_window(without, *bare, view, std::nullopt, false, {}, centred);
                std::pair<std::int32_t, std::int32_t> columns{640, -1};
                for (std::int32_t y = h.top; y < h.top + 7; ++y) {
                    for (std::int32_t x = 0; x < 640; ++x) {
                        if (with.pixels().at({x, y}) != without.pixels().at({x, y})) {
                            columns = {std::min(columns.first, x), std::max(columns.second, x)};
                        }
                    }
                }
                CHECK(columns == (centred ? std::pair{307, 336} : h.classic));
            }
        }
    }
}

TEST_CASE("ship window: the Remake centres the name in its window, Classic starts it at x 272 (#1888)",
          "[ui][ship-window][classic]") {
    for (const std::string_view name : {"Old", "Old Glory 1234"}) {
        CAPTURE(name);
        const auto classic = name_columns(name, false);
        const auto remake = name_columns(name, true);
        // The outline of the letters aside, the original's place; the Remake's window reaches from x 264 to 379.
        CHECK(classic.first >= 271);
        CHECK(classic.first <= 273);
        CHECK(std::abs((remake.first - 264) - (379 - remake.second)) <= 3);
        CHECK(remake.first >= 264);
    }
}

TEST_CASE("ship window: the field of a centred name takes clicks and marks where the letters stand (#1888)",
          "[ui][ship-window][text-edit]") {
    test::FieldStack f(false);
    auto& window = f.open<ui::ShipWindowScreen>(ship("Olde"), art_with(5), [](const std::string&) {});
    window.centre_name();
    CHECK(window.name_field().x == 258);  // as far left of the window as the original's
    CHECK(window.name_field().x + window.name_field().w == 380);
    f.click({370, kOnName.y});  // right of the original's field, inside the window
    REQUIRE(window.typing());
    // Four letters of 5 pixels around x 321.5 start at 312; a drag from before the last one marks it.
    f.drag({312 + 3 * 5, kOnName.y}, {500, 300});
    f.type("x");
    CHECK(*window.typing() == "Oldx");
    f.click({382, kOnName.y});  // beside the window, where the original's one still is
    CHECK(f.stack.finished());
}

TEST_CASE("ship window with keys: the name, and a click's end for the others (#1970)", "[ui][ship-window][mark]") {
    using ui::Key;
    for (const bool classic : {true, false}) {
        CAPTURE(classic);
        std::string renamed;
        openmoo2::test::KeyWalk walk(std::make_unique<ui::ShipWindowScreen>(
                                         ship("Old"), art_with(5), [&renamed](const std::string& n) { renamed = n; }),
                                     classic);
        walk.press({Key::tab});
        CHECK(walk.stack.marked_place().has_value() == !classic);
        if (classic) {
            continue;  // Enter clicks at the pointer there
        }
        walk.press({Key::enter});
        REQUIRE(walk.stack.top()->takes_text());
        walk.letter('N');
        walk.press({Key::enter, Key::escape});
        CHECK(walk.stack.finished());
        CHECK(renamed.find('N') != std::string::npos);
    }
    openmoo2::test::KeyWalk fixed(std::make_unique<ui::ShipWindowScreen>(ship("Old"), art_with(5)));
    fixed.wait(1);
    fixed.press({Key::enter});
    CHECK(fixed.stack.finished());
}

// With French data the name of the best shield ran into its points (#2680); the original draws it so.
TEST_CASE("ship window: in the Remake the shield's name ends before its points", "[ui][ship-window][classic]") {
    auto fonts = std::make_shared<render::FontSet>();
    for (std::size_t f = 0; f < fonts->faces.size(); ++f) {
        const auto wide = static_cast<std::uint8_t>(3 + 2 * f);
        fonts->faces[f].advance.fill(wide);
        for (std::int16_t x = 0; x < wide; ++x) {
            fonts->faces[f].glyphs['S'].push_back({x, 1, 1});  // the points have no picture ...
        }
    }
    auto names = std::make_shared<std::vector<std::string>>(600);
    (*names)[ui::kDesignNameShield + 5] = std::string(21, 'S');
    auto art = std::make_shared<ui::ShipWindowArt>();
    art->fonts = fonts;
    art->texts.names = names;
    auto view = ship("Old");
    view.record.w8(0, sim::sf::shield_type, 5);
    const auto last = [&](bool remake) {
        ui::Surface with;
        ui::Surface without;
        ui::draw_ship_window(with, *art, view, std::nullopt, false, {}, remake);
        auto bare = std::make_shared<ui::ShipWindowArt>(*art);
        bare->texts.names = std::make_shared<std::vector<std::string>>(600);
        ui::draw_ship_window(without, *bare, view, std::nullopt, false, {}, remake);
        std::int32_t out = -1;
        for (std::int32_t y = 46 + 156; y < 46 + 172; ++y) {
            for (std::int32_t x = 0; x < 640; ++x) {
                out = with.pixels().at({x, y}) != without.pixels().at({x, y}) ? std::max(out, x) : out;
            }
        }
        return out;
    };
    const std::int32_t points = 159 + 320 + 1 - 5 * 5;  // "(0/0)" in the font of the values, five columns a sign
    CHECK(last(true) > 159 + 165);
    CHECK(last(true) < points);
    CHECK(last(false) >= points);
    // A mod can give a name that is too wide for the smallest letters: it is cut.
    (*names)[ui::kDesignNameShield + 5] = std::string(60, 'S');
    CHECK(last(true) > 159 + 165);
    CHECK(last(true) < points);
    // ... and with one they lie over the name in Classic, as the original draws them last.
    (*names)[ui::kDesignNameShield + 5] = std::string(21, 'S');
    constexpr std::size_t kPointsFont = 1, kNameFont = 2;
    for (std::int16_t x = 0; x < 7; ++x) {
        for (std::int16_t y = 3; y < 7; ++y) {  // the name reaches down to the rows of the points
            fonts->faces[kNameFont].glyphs['S'].push_back({x, y, 1});
        }
    }
    for (std::int16_t x = 0; x < 5; ++x) {
        for (std::int16_t y = 0; y < 3; ++y) {
            fonts->faces[kPointsFont].glyphs['('].push_back({x, y, 2});
        }
    }
    ui::Surface together;
    ui::draw_ship_window(together, *art, view, std::nullopt, false, {}, false);
    CHECK(together.pixels().at({points - 1, 46 + 164}) != 0);
    ui::Surface alone;
    (*names)[ui::kDesignNameShield + 5].clear();
    ui::draw_ship_window(alone, *art, view, std::nullopt, false, {}, false);
    for (std::int32_t y = 46 + 163; y < 46 + 166; ++y) {
        for (std::int32_t x = points; x < points + 5; ++x) {
            CAPTURE(x, y);
            CHECK(together.pixels().at({x, y}) == alone.pixels().at({x, y}));
        }
    }
}
