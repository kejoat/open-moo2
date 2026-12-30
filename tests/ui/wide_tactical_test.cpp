// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The battle screen on a canvas wider than the original's 640 columns (#164): which cells it shows, what clicks in the
// added columns mean, scrolling, the parts of the panel. The animations: tactical_anim_test.cpp. Synthetic data only.
#include "openmoo2/ui/wide_tactical.hpp"

#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

#include "../sim/tactical_cases.inc"
#include "lettered_fonts.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/ui/access.hpp"
#include "openmoo2/ui/tactical_effects.hpp"
#include "openmoo2/ui/tactical_options.hpp"
#include "openmoo2/ui/tactical_panel.hpp"
#include "openmoo2/ui/tactical_screen.hpp"

using namespace openmoo2;
namespace sf = sim::sf;
namespace mf = sim::mf;
using Kind = sim::TacticalEvent::Kind;

namespace {

// Canvas widths above the original's 640.
// The last one is the whole field.
constexpr std::array<std::int32_t, 7> kWidths{704, 854, 960, 1066, 1120, 1280, 1620};

struct Rules {
    sim::CombatRules combat;
    sim::TacticalRules tactical;
};

// The classic rules from data/rules, loaded once.
const Rules& classic() {
    static const Rules rules = [] {
        const auto file = content::load_rule_set(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules",
                                                 content::kClassicRuleSet);
        REQUIRE(file.has_value());
        const auto c = sim::CombatRules::from_rule_file(*file);
        const auto t = sim::TacticalRules::from_rule_file(*file);
        REQUIRE(c.has_value());
        REQUIRE(t.has_value());
        return Rules{*c, *t};
    }();
    return rules;
}

// A battle of two small ships: ship 1 of the attacker at (x1, 30), ship 2 of the defender at (x2, 30); all others gone.
sim::TacticalState two_ships(int x1, int x2) {
    const auto file = sim::parse_tactical_state(sim::tactical_cases::kBattles[0].state);
    REQUIRE(file.has_value());
    sim::TacticalState s = file->state;
    REQUIRE(s.combat.count > 2);
    sim::RecordTable& S = s.combat.ships;
    for (int i = 0; i < s.combat.count; ++i) {
        S.w8(i, sf::removed, i == 1 || i == 2 ? 0 : 5);
        S.w8(i, sf::hull_class, 0);
    }
    S.w8(1, sf::grid_x, x1);
    S.w8(1, sf::grid_y, 30);
    S.w8(1, sf::owner, s.combat.attacker_player);
    S.w8(2, sf::grid_x, x2);
    S.w8(2, sf::grid_y, 30);
    S.w8(2, sf::owner, s.combat.defender_player);
    for (int m = 0; m < s.combat.stacks.count(); ++m) {
        s.combat.stacks.w16(m, mf::weapon, 0);
    }
    s.grid.fill(sim::kGridEmpty);
    s.current = 1;
    s.scan = 0;
    s.boarding = 0;
    s.view_x = std::clamp(x1 - 16, 0, ui::kTacticalMaxViewX);  // as the battle jumps to a ship
    s.view_y = 21;
    return s;
}

// A camera for a canvas of this width.
ui::TacticalCamera camera(std::int32_t width) {
    ui::TacticalCamera c;
    c.set_width(width);
    return c;
}

// True when the ship's cell is inside the columns the camera shows.
bool whole(const ui::TacticalCamera& c, const sim::TacticalState& s, int ship) {
    const int x = s.combat.ships.u8(ship, sf::grid_x);
    return x >= c.left(s) && x < c.left(s) + c.cells();
}

// `state`: where the test can reach the battle of the screen.
std::unique_ptr<ui::TacticalScreen> human_screen(std::int32_t width, sim::TacticalState** state = nullptr) {
    const auto file = sim::parse_tactical_state(sim::tactical_cases::kBattles[0].state);
    REQUIRE(file.has_value());
    auto run = std::make_unique<ui::TacticalRun>();
    run->state = file->state;
    run->pictures = file->pictures;
    run->combat = &classic().combat;
    run->rules = &classic().tactical;
    run->animations = false;
    sim::CombatState& c = run->state.combat;
    constexpr int kHuman = 0x64;
    for (int p = 0; p < c.players.count(); ++p) {
        c.players.w8(p, sim::pf::control, p == c.attacker_player ? kHuman : 1);
    }
    run->state.auto_attacker = 0;
    run->state.auto_defender = 0;
    if (state != nullptr) {
        *state = &run->state;
    }
    auto setup = ui::tactical_setup_from_state(run->state, ui::tactical_human_side(run->state));
    auto screen =
        std::make_unique<ui::TacticalScreen>(std::move(setup), std::make_shared<ui::TacticalArt>(), std::move(run));
    screen->set_canvas_width(width);
    for (int k = 0; k < 5000 && !screen->waiting() && !screen->ended(); ++k) {
        screen->tick();
    }
    REQUIRE(screen->waiting());
    return screen;
}

// Sends one mouse event to the screen.
void mouse(ui::TacticalScreen& screen, ui::InputEvent::Type type, render::Point at,
           ui::MouseButton button = ui::MouseButton::left) {
    ui::InputEvent e;
    e.type = type;
    e.pos = at;
    e.button = button;
    screen.handle(e);
}

}  // namespace

TEST_CASE("wide battle: 640 columns show the battle's own view", "[ui][tactical][wide]") {
    const sim::TacticalState s = two_ships(25, 55);
    ui::TacticalCamera c = camera(640);
    CHECK_FALSE(c.wide());
    CHECK(c.cells() == ui::kTacticalViewCells);
    CHECK(c.max_left() == ui::kTacticalMaxViewX);
    c.settle(s);
    CHECK(c.left(s) == s.view_x);
    const ui::TacticalSetup plain = ui::tactical_setup_at(s, 0, render::Point{300, 100});
    const ui::TacticalSetup same = ui::tactical_setup_at(s, 0, render::Point{300, 100}, &c);
    CHECK(same.view_x == plain.view_x);
    CHECK(same.shift == render::Point{});
    CHECK(same.layers == plain.layers);
    CHECK(same.hover_x == plain.hover_x);
}

TEST_CASE("wide battle: both fleets are in sight when they fit", "[ui][tactical][wide]") {
    for (const std::int32_t width : kWidths) {
        INFO("width " << width);
        sim::TacticalState s = two_ships(25, 55);
        ui::TacticalCamera c = camera(width);
        c.settle(s);
        CHECK(whole(c, s, 1));
        CHECK(whole(c, s, 2) == (c.cells() > 35));
        CHECK(c.left(s) >= 0);
        CHECK(c.left(s) <= c.max_left());
        // The other side's turn: the battle jumps to its ship, the screen only when that is not in sight.
        const std::int32_t before = c.left(s);
        s.current = 2;
        s.view_x = 55 - 16;
        c.settle(s);
        CHECK(whole(c, s, 2));
        CHECK((c.left(s) == before) == (c.cells() > 35));
    }
}

TEST_CASE("wide battle: the screen moves only for what is not in sight", "[ui][tactical][wide]") {
    for (const std::int32_t width : kWidths) {
        INFO("width " << width);
        sim::TacticalState s = two_ships(25, 2);
        ui::TacticalCamera c = camera(width);
        c.look({25, 30}, s);
        const std::int32_t left = c.left(s);
        // A volley at a ship in an added column.
        s.combat.ships.w8(2, sf::grid_x, left + c.cells() - 1);
        s.view_x = std::clamp(left + c.cells() - 17, 0, ui::kTacticalMaxViewX);
        c.follow({.kind = Kind::view, .ship = 1, .target = 2}, s);
        c.follow({.kind = Kind::volley, .ship = 1, .target = 2}, s);
        CHECK(c.left(s) == left);
        const ui::TacticalSetup setup = ui::tactical_setup_at(s, 0, {}, &c);
        CHECK(setup.view_x == left);
        CHECK(setup.shift == render::Point{(s.view_x - left) * 20, 0});
        if (c.max_left() == 0) {
            continue;  // the whole field is in sight
        }
        // At one behind the last whole column.
        s.combat.ships.w8(2, sf::grid_x, left + c.cells());
        c.follow({.kind = Kind::volley, .ship = 1, .target = 2}, s);
        CHECK(c.left(s) > left);
        CHECK(whole(c, s, 2));
        // What is not in the battle's own view either is not followed, as in the original.
        const std::int32_t now = c.left(s);
        s.view_x = 49;
        s.combat.ships.w8(1, sf::grid_x, 0);
        c.look({70, 30}, s);
        c.follow({.kind = Kind::launch, .ship = 1, .weapon = 14}, s);
        CHECK_FALSE(whole(c, s, 1));
        CHECK(c.left(s) >= now);
    }
}

TEST_CASE("wide battle: the background moves with the screen, not with the battle's view", "[ui][tactical][wide]") {
    sim::TacticalState s = two_ships(25, 55);
    s.layer = {100, 0, 50, 0, 10, 0};
    ui::TacticalCamera c = camera(1280);
    c.settle(s);
    const auto layers = ui::tactical_setup_at(s, 0, {}, &c).layers;
    s.view_x = 39;
    s.layer = {300, 0, 250, 0, 210, 0};
    s.current = 2;
    c.settle(s);
    CHECK(ui::tactical_setup_at(s, 0, {}, &c).layers == layers);
    (void)c.scroll({3, 0}, s);
    CHECK(ui::tactical_setup_at(s, 0, {}, &c).layers != layers);
}

TEST_CASE("wide battle: scrolling goes to both ends of the map and takes the battle's view along",
          "[ui][tactical][wide]") {
    for (const std::int32_t width : kWidths) {
        INFO("width " << width);
        sim::TacticalState s = two_ships(40, 41);
        ui::TacticalCamera c = camera(width);
        c.settle(s);
        for (const int step : {3, -3}) {
            for (int k = 0; k < 40; ++k) {
                s.view_x += c.scroll({step, 0}, s).x;
                c.remember(s);
                c.settle(s);  // does not jump back
                CHECK(s.view_x >= c.left(s));
                CHECK(s.view_x + ui::kTacticalViewCells <= c.left(s) + c.cells());
            }
            CHECK(c.left(s) == (step > 0 ? c.max_left() : 0));
        }
        CHECK(c.max_left() + c.cells() == sim::kTacticalGridW);
    }
}

// A shot at a ship outside of the battle's own 32 columns takes that view there, the picture stays (#1154).
TEST_CASE("wide battle: scrolling up and down works while the battle's view stands beside the picture",
          "[ui][tactical][wide]") {
    sim::TacticalState s = two_ships(37, 45);
    ui::TacticalCamera c = camera(960);
    c.look({24, 30}, s);
    REQUIRE(c.left(s) == 0);
    s.view_x = 29;
    CHECK(c.scroll({0, 1}, s) == render::Point{-3, 1});  // no more than an order may ask for
    for (int k = 0; k < 10; ++k) {
        s.view_x += c.scroll({0, 1}, s).x;
    }
    CHECK(s.view_x + ui::kTacticalViewCells == c.left(s) + c.cells());
}

TEST_CASE("wide battle: a new width keeps the middle of the map", "[ui][tactical][wide]") {
    sim::TacticalState s = two_ships(40, 41);
    ui::TacticalCamera c = camera(854);
    c.look({40, 30}, s);
    CHECK(c.left(s) == 19);
    c.set_width(1280);
    CHECK(c.left(s) == 8);
    c.set_width(854);
    CHECK(c.left(s) == 19);
    c.set_width(640);
    CHECK(c.left(s) == s.view_x);
}

TEST_CASE("wide battle: what moves in the added columns is shown", "[ui][tactical][wide]") {
    sim::TacticalState s = two_ships(25, 55);
    ui::TacticalCamera narrow = camera(640);
    ui::TacticalCamera wide = camera(1280);
    wide.settle(s);
    // The battle's view ends at column 40: ship 2 turns outside of it.
    const sim::TacticalEvent turn{.kind = Kind::turn_step, .ship = 2, .visible = false};
    CHECK_FALSE(narrow.shown(turn, s).visible);
    CHECK(wide.shown(turn, s).visible);
    s.combat.ships.w8(2, sf::grid_y, 60);  // below the screen
    CHECK_FALSE(wide.shown(turn, s).visible);

    // A stack in the same place: only while it moves.
    const sim::TacticalEvent step{.kind = Kind::stacks_step, .visible = false};
    s.combat.stacks.w16(0, mf::weapon, 14);
    s.combat.stacks.w16(0, mf::x, 55 * 20);
    s.combat.stacks.w16(0, mf::y, 30 * 20);
    (void)wide.shown({.kind = Kind::stacks_begin}, s);
    CHECK_FALSE(wide.shown(step, s).visible);
    s.combat.stacks.w16(0, mf::x, 55 * 20 - 12);
    CHECK(wide.shown(step, s).visible);
    CHECK_FALSE(wide.shown(step, s).visible);
    CHECK_FALSE(narrow.shown(step, s).visible);
}

TEST_CASE("wide battle: the pointer picks cells, ships and stacks in the added columns", "[ui][tactical][wide]") {
    using What = ui::TacticalPick::What;
    sim::TacticalState s = two_ships(25, 55);
    const auto grid = [&s](int x, int y) -> std::int16_t& {
        return s.grid[static_cast<std::size_t>(x) * sim::kTacticalGridH + static_cast<std::size_t>(y)];
    };
    constexpr int kLeft = 10;
    grid(kLeft + 42, 23) = sim::kGridLegal;  // the part of a cell at the right edge of 854 columns
    grid(kLeft + 41, 30) = 2;
    grid(kLeft, 23) = sim::kGridLegal;
    s.combat.stacks.w16(3, mf::weapon, 14);
    s.combat.stacks.w16(3, mf::x, (kLeft + 38) * 20 + 10);
    s.combat.stacks.w16(3, mf::y, 25 * 20 + 10);
    auto p = ui::tactical_pick(s, {842, 2 * 20 - 4}, render::Point{kLeft, s.view_y});
    CHECK(p.what == What::move);
    CHECK(p.x == kLeft + 42);
    CHECK(p.y == 23);
    p = ui::tactical_pick(s, {820, 9 * 20 - 4}, render::Point{kLeft, s.view_y});
    CHECK(p.what == What::ship);
    CHECK(p.index == 2);
    p = ui::tactical_pick(s, {38 * 20 - 2, 4 * 20 - 2}, render::Point{kLeft, s.view_y});
    CHECK(p.what == What::stack);
    CHECK(p.index == 3);
    p = ui::tactical_pick(s, {0, 2 * 20 - 4}, render::Point{0, s.view_y});
    CHECK(p.what == What::nothing);
    CHECK(ui::tactical_pick(s, {0, 2 * 20 - 4}, render::Point{kLeft, s.view_y}).what == What::move);
    CHECK(ui::tactical_pick(s, {1279, 300}, render::Point{80, s.view_y}).what == What::nothing);  // right of the map
    CHECK(ui::tactical_cell(s, {0, 0}, render::Point{kLeft, s.view_y}) == render::Point{kLeft, 21});
}

TEST_CASE("wide battle: clicks, scrolling and the radar on the screen", "[ui][tactical][wide]") {
    using Type = ui::InputEvent::Type;
    for (const std::int32_t width : kWidths) {
        INFO("width " << width);
        const auto screen = human_screen(width);
        const sim::TacticalState& s = screen->run()->state;
        const auto ship = screen->setup().ships.at(static_cast<std::size_t>(s.current));
        const std::int32_t cells = width / 20;
        CHECK(ship.x >= screen->setup().view_x);
        CHECK(ship.x < screen->setup().view_x + cells);

        // The pointer at the last column scrolls, in column 639 it does not.
        const auto wait = [&] {
            for (int k = 0; k < 200; ++k) {
                screen->tick();
            }
        };
        const std::int32_t before = screen->setup().view_x;
        mouse(*screen, Type::mouse_move, {639, 170});
        wait();
        CHECK(screen->setup().view_x == before);
        mouse(*screen, Type::mouse_move, {width - 1, 170});
        wait();
        CHECK(screen->setup().view_x == sim::kTacticalGridW - cells);
        mouse(*screen, Type::mouse_move, {0, 170});
        wait();
        CHECK(screen->setup().view_x == 0);
        mouse(*screen, Type::mouse_move, {300, 170});
        wait();
        CHECK(screen->setup().view_x == 0);

        // The panel's parts: SCAN in the middle, the radar at the right.
        const std::int32_t extra = width - 640;
        mouse(*screen, Type::mouse_down, {362 + extra / 2, 373});
        CHECK(s.scan == 1);
        mouse(*screen, Type::mouse_down, {362 + extra / 2, 373});
        CHECK(s.scan == 0);
        mouse(*screen, Type::mouse_down, {300, 373});  // plate, where SCAN and AUTO were
        CHECK_FALSE(screen->auto_on());
        mouse(*screen, Type::mouse_down, {500 + extra + 120, 420});
        CHECK(screen->setup().view_x == sim::kTacticalGridW - cells);
        mouse(*screen, Type::mouse_down, {500 + extra + 60, 420});
        CHECK(screen->setup().view_x == 40 - cells / 2);
    }
}

TEST_CASE("wide battle: on a canvas wider than the field it stands in the middle and nothing scrolls (#454)",
          "[ui][tactical][wide][picture-size]") {
    using Type = ui::InputEvent::Type;
    sim::TacticalState s = two_ships(25, 55);
    ui::TacticalCamera c = camera(1920);
    CHECK(c.cells() == 96);
    CHECK(c.max_left() == -15);
    c.settle(s);
    CHECK(c.left(s) == -7);
    CHECK(whole(c, s, 1));
    CHECK(whole(c, s, 2));
    CHECK(c.scroll({5, 0}, s) == render::Point{});  // the battle's own view stays inside
    CHECK(c.left(s) == -7);
    c.look({80, 30}, s);
    CHECK(c.left(s) == -7);
    // Kept in a save and brought back.
    ui::TacticalCamera again = camera(1920);
    again.restore(c.memory());
    CHECK(again.left(s) == -7);

    // The screen: beside the field nothing can be hit, on it everything is where it is drawn.
    const auto screen = human_screen(1920);
    const sim::TacticalState& state = screen->run()->state;
    CHECK(screen->setup().view_x == -7);
    const auto ship = screen->setup().ships.at(static_cast<std::size_t>(state.current));
    const render::Point at{(ship.x + 7) * 20 + 4, (ship.y - screen->setup().view_y) * 20 + 4};
    const ui::TacticalPick hit =
        ui::tactical_pick(state, at, render::Point{screen->setup().view_x, screen->setup().view_y});
    CHECK(hit.what == ui::TacticalPick::What::ship);
    CHECK(hit.index == state.current);
    for (const std::int32_t x : {0, 100, 1800, 1919}) {
        CAPTURE(x);
        const ui::TacticalPick none =
            ui::tactical_pick(state, {x, 200}, render::Point{screen->setup().view_x, screen->setup().view_y});
        CHECK(none.what == ui::TacticalPick::What::nothing);
        mouse(*screen, Type::mouse_move, {x, 200});
        mouse(*screen, Type::mouse_down, {x, 200});
        for (int k = 0; k < 30; ++k) {
            screen->tick();
        }
        CHECK(screen->setup().view_x == -7);
        CHECK(screen->setup().hover_x < 0);
    }
    // The grid ends with the field.
    ui::Surface surface;
    surface.set_width(1920);
    const render::ClipRect field{140, 0, 140 + 81 * 20 - 1, 350};
    ui::draw_tactical_grid(surface, field);
    CHECK(surface.pixels().at({139, 100}) == 0);
    CHECK(surface.pixels().at({140, 100}) != 0);
    CHECK(surface.pixels().at({field.x2, 100}) != 0);
    CHECK(surface.pixels().at({field.x2 + 1, 100}) == 0);
}

TEST_CASE("wide battle: a canvas higher than the field has it in its middle, too (#454)",
          "[ui][tactical][wide][tall][picture-size]") {
    // A monitor that stands upright, at the smallest size of the picture.
    const render::Size canvas{1080, 1920};
    sim::TacticalState s = two_ships(25, 30);
    ui::TacticalCamera c;
    c.set_size(canvas);
    CHECK(c.rows() == 90);
    CHECK(c.max_top() == -22);
    c.settle(s);
    CHECK(c.top(s) == -11);
    c.scroll({0, 5}, s);
    c.look({30, 60}, s);
    CHECK(c.top(s) == -11);

    const auto screen = human_screen(640);
    screen->set_canvas(canvas, ui::BoxScale::over(canvas, 1), true);
    CHECK(screen->canvas_height() == 1920);
    CHECK(screen->setup().view_y == -11);
    const sim::TacticalState& state = screen->run()->state;
    const render::Point corner{screen->setup().view_x, screen->setup().view_y};
    const auto ship = screen->setup().ships.at(static_cast<std::size_t>(state.current));
    const ui::TacticalPick hit =
        ui::tactical_pick(state, {(ship.x - corner.x) * 20 + 4, (ship.y + 11) * 20 + 4}, corner);
    CHECK(hit.what == ui::TacticalPick::What::ship);
    CHECK(hit.index == state.current);
    for (const std::int32_t y : {0, 150, 1600, 1780}) {  // above and below the field
        CAPTURE(y);
        CHECK(ui::tactical_pick(state, {500, y}, corner).what == ui::TacticalPick::What::nothing);
    }
    // The grid stands on the field only.
    ui::TacticalSetup setup = screen->setup();
    setup.grid_lines = true;
    ui::Surface surface;
    surface.set_size(canvas);
    ui::draw_tactical(surface, ui::TacticalArt{}, setup);
    CHECK(surface.pixels().at({5, 11 * 20}) == ui::kGridColour);
    CHECK(surface.pixels().at({5, 10 * 20}) != ui::kGridColour);
    CHECK(surface.pixels().at({5, (11 + 67) * 20}) == ui::kGridColour);
    CHECK(surface.pixels().at({5, (11 + 68) * 20}) != ui::kGridColour);
}

TEST_CASE("wide battle: the panel's parts reach from edge to edge", "[ui][tactical][wide]") {
    ui::Surface panel;
    for (std::int32_t y = 351; y < 480; ++y) {
        for (std::int32_t x = 0; x < 640; ++x) {
            panel.pixels().put({x, y}, static_cast<std::uint8_t>((x * 7 + y * 13) % 251));
        }
    }
    for (const std::int32_t width : kWidths) {
        INFO("width " << width);
        const auto places = ui::TacticalPanelPlaces::for_width(width);
        ui::Surface wide;
        wide.set_width(width);
        wide.fill(255);
        places.spread(wide, panel);
        CHECK(wide.pixels().at({0, 350}) == 255);  // nothing above it
        for (std::int32_t y = 351; y < 480; ++y) {
            const auto row = wide.pixels().row(y);
            CHECK(std::ranges::count(row, 255) == 0);
            CHECK(row.front() == panel.pixels().at({0, y}));
            CHECK(row.back() == panel.pixels().at({639, y}));
        }
        ui::Surface back;
        places.gather(back, wide);
        CHECK(std::ranges::equal(back.pixels().pixels().subspan(std::size_t{640} * 351),
                                 panel.pixels().pixels().subspan(std::size_t{640} * 351)));
        int seen = 0;
        for (std::int32_t x = 0; x < width; ++x) {
            if (const auto at = places.on_panel({x, 400})) {
                CHECK(panel.pixels().at(*at) == wide.pixels().at({x, 400}));
                ++seen;
            }
        }
        CHECK(seen == 640);
        // The help areas move with the part they belong to and keep their size.
        const ui::ScreenHelp first = ui::help::battle({}, false);
        const ui::ScreenHelp moved = places.on_canvas(first);
        REQUIRE(moved.areas.size() == first.areas.size());
        for (std::size_t k = 0; k < first.areas.size(); ++k) {
            const auto& a = first.areas[k];
            const auto& b = moved.areas[k];
            CHECK(b.x2 - b.x1 == a.x2 - a.x1);
            const auto corner = places.on_panel({b.x1, b.y1});
            REQUIRE(corner.has_value());
            CHECK(*corner == render::Point{a.x1, a.y1});
        }
    }
    CHECK(ui::TacticalPanelPlaces::for_width(640).on_panel({300, 400}) == render::Point{300, 400});
}

TEST_CASE("wide battle: the map is drawn to the last column", "[ui][tactical][wide]") {
    ui::TacticalArt art;
    auto sky = std::make_shared<render::Sprite>();
    sky->size = {640, 480};
    sky->coding = render::Sprite::Coding::raw;
    sky->bytes.assign(std::size_t{640} * 480, 9);
    art.layers[0] = sky;
    ui::TacticalSetup setup;
    for (const std::int32_t width : kWidths) {
        for (const std::int32_t at : {0, 1, 320, 639}) {
            INFO("width " << width << ", layer at " << at);
            setup.layers = {at, at % 480, 0, 0, 0, 0};
            setup.hover_x = width / 20;  // the part of a cell at the edge, when there is one
            setup.hover_y = 3;
            ui::Surface surface;
            surface.set_width(width);
            ui::draw_tactical(surface, art, setup);
            for (std::int32_t y = 0; y <= ui::kTacticalMapClip.y2; y += 50) {
                const auto row = surface.pixels().row(y);
                CHECK(std::ranges::all_of(row, [](std::uint8_t c) { return c == 9 || c == 177; }));
            }
            CHECK(std::ranges::count(surface.pixels().row(60), 177) == width % 20);
        }
    }
}

TEST_CASE("wide battle: the radar frames the cells in sight", "[ui][tactical][wide]") {
    ui::TacticalPanelArt art;
    art.fonts = std::make_shared<render::FontSet>();
    const sim::TacticalState s = two_ships(25, 55);
    const auto corners = [&](std::optional<std::int32_t> left, std::int32_t cells) {
        ui::TacticalPanel panel;
        if (left) {
            panel.view = render::Point{*left, s.view_y};
        }
        panel.view_cells.w = cells;
        ui::Surface surface;
        ui::draw_tactical_panel(surface, art, panel, s, classic().combat, 0, nullptr);
        const auto row = surface.pixels().row(0x16B + s.view_y * 3 / 2);
        const auto first = std::ranges::find(row, 0x8A) - row.begin();
        const auto last = row.rend() - std::find(row.rbegin(), row.rend(), std::uint8_t{0x8A}) - 1;
        return std::pair{static_cast<int>(first), static_cast<int>(last)};
    };
    CHECK(corners(std::nullopt, 32) == std::pair{499 + s.view_x * 3 / 2, 499 + s.view_x * 3 / 2 + 50});
    CHECK(corners(0, 64) == std::pair{499, 499 + 98});
    CHECK(corners(17, 64) == std::pair{524, 622});  // the last column of the map ends inside the radar
    CHECK(corners(46, 35) == std::pair{568, 622});
    CHECK(corners(0, 81) == std::pair{499, 622});
}

// A panel made before the ship has moved: its blob stays at the old place, the pulsing one is at the new one (0x2f4ee).
TEST_CASE("tactical panel: the radar shows the current ship also where it is now", "[ui][tactical]") {
    ui::TacticalPanelArt art;
    art.fonts = std::make_shared<render::FontSet>();
    const sim::TacticalState made = two_ships(25, 55);
    sim::TacticalState now = made;
    const int ship = now.current;
    REQUIRE(ship > 0);
    constexpr int kFrom = 30, kTo = 40, kLine = 40;
    sim::TacticalState before = made;
    before.combat.ships.w8(ship, sim::sf::grid_x, kFrom);
    before.combat.ships.w8(ship, sim::sf::grid_y, kLine);
    now.combat.ships.w8(ship, sim::sf::grid_x, kTo);
    now.combat.ships.w8(ship, sim::sf::grid_y, kLine);
    const auto seen = [&](const ui::TacticalRadarNow& radar, int cell, std::int32_t tick) {
        ui::Surface surface;
        ui::draw_tactical_panel(surface, art, ui::TacticalPanel{}, before, classic().combat, tick, nullptr, radar);
        return static_cast<int>(surface.pixels().at({500 + cell * 3 / 2, 364 + kLine * 3 / 2}));
    };
    constexpr std::int32_t kDark = 4;  // the pulse is at its darkest
    const int bright = seen({}, kFrom, 0);
    CHECK(seen({}, kFrom, kDark) == bright + 5);
    CHECK(seen({}, kTo, 0) != bright);
    CHECK(seen({.state = &now}, kFrom, kDark) == bright);
    CHECK(seen({.state = &now}, kTo, kDark) == bright + 5);
    CHECK(seen({.state = &now, .all = true}, kTo, kDark) == bright);
    CHECK(seen({.state = &now, .pulse_kept = kDark}, kFrom, 0) == bright + 5);  // stored with a flight's still picture
    CHECK(seen({.state = &now, .pulse_kept = kDark}, kTo, 0) == bright);
}

// A stack is drawn as a whole or not at all, by the cell of its middle (0x3ce4f).
TEST_CASE("tactical panel: a stack whose middle is off the map is not drawn at all (#252)", "[ui][tactical]") {
    constexpr int kFighter = 0x1C, kView = 20, kSide = 24, kPictures = 4 * 16;
    ui::TacticalPanelArt art;
    render::Sprite block;
    block.size = {kSide, kSide};
    block.coding = render::Sprite::Coding::raw;
    block.bytes.assign(static_cast<std::size_t>(kSide * kSide), 9);
    for (auto& side : art.fighters) {
        side.assign(kPictures, {std::make_shared<const render::Sprite>(block)});
    }
    sim::TacticalState s = two_ships(25, 55);
    s.view_x = kView;
    s.view_y = kView;
    const auto drawn = [&](int x, int y, std::int32_t width = ui::kScreenSize.w) {
        sim::RecordTable& K = s.combat.stacks;
        K.w16(0, mf::weapon, kFighter);
        K.w16(0, mf::count, 4);
        K.w16(0, mf::x, x);
        K.w16(0, mf::y, y);
        ui::Surface surface;
        surface.set_size({width, ui::kScreenSize.h});
        ui::draw_tactical_stacks(surface, art, s, classic().combat, 1, -1, -1, std::nullopt);
        for (std::int32_t row = 0; row < ui::kScreenSize.h; ++row) {
            if (std::ranges::count(std::as_const(surface).pixels().row(row), std::uint8_t{9}) > 0) {
                return true;
            }
        }
        return false;
    };
    constexpr int kLeft = kView * 20, kRight = kLeft + 640, kBottom = kLeft + 18 * 20;
    CHECK(drawn(kLeft, kLeft + 100));
    CHECK_FALSE(drawn(kLeft - 1, kLeft + 100));
    CHECK(drawn(kRight - 1, kLeft + 100));
    CHECK_FALSE(drawn(kRight, kLeft + 100));
    CHECK(drawn(kLeft + 100, kLeft));
    CHECK_FALSE(drawn(kLeft + 100, kLeft - 1));
    CHECK_FALSE(drawn(kLeft + 100, kBottom));
    // On a wide canvas the last cell can be cut: it is shown, as a ship there is (#2568).
    for (const std::int32_t width : {854, 1066, 1138, 1148, 1280}) {
        CAPTURE(width);
        CHECK(drawn(kLeft + width - 1, kLeft + 100, width));
        CHECK_FALSE(drawn(kLeft + (width + 19) / 20 * 20, kLeft + 100, width));
    }
}

// The fighters of side 8 are pictures of their own (0x4a269).
TEST_CASE("tactical panel: the raiders' fighters are not those of an empire (#252)", "[ui][tactical]") {
    constexpr int kFighter = 0x1F, kSide = 24, kEmpire = 9, kRaid = 7;
    const auto block = [](int colour) {
        auto s = std::make_shared<render::Sprite>();
        s->size = {kSide, kSide};
        s->coding = render::Sprite::Coding::raw;
        s->bytes.assign(static_cast<std::size_t>(kSide * kSide), static_cast<std::uint8_t>(colour));
        return std::shared_ptr<const render::Sprite>{std::move(s)};
    };
    ui::TacticalPanelArt art;
    for (std::size_t side = 0; side < 2; ++side) {
        art.fighters.at(side).assign(std::size_t{4} * 16, {block(kEmpire)});
        art.raiders.at(side).assign(16, {block(kRaid)});
    }
    sim::TacticalState s = two_ships(25, 55);
    sim::RecordTable& K = s.combat.stacks;
    K.w16(0, mf::weapon, kFighter);
    K.w16(0, mf::count, 4);
    K.w16(0, mf::x, (s.view_x + 5) * 20);
    K.w16(0, mf::y, (s.view_y + 5) * 20);
    for (const int owner : {0, 7, 8}) {
        K.w16(0, mf::owner, owner);
        ui::Surface surface;
        ui::draw_tactical_stacks(surface, art, s, classic().combat, 1, -1, -1, std::nullopt);
        std::ptrdiff_t empire = 0, raid = 0;
        for (std::int32_t row = 0; row < ui::kScreenSize.h; ++row) {
            const auto line = std::as_const(surface).pixels().row(row);
            empire += std::ranges::count(line, std::uint8_t{kEmpire});
            raid += std::ranges::count(line, std::uint8_t{kRaid});
        }
        CAPTURE(owner);
        CHECK((empire > 0) == (owner != 8));
        CHECK((raid > 0) == (owner == 8));
    }
}

// Both bars of a monster are drawn whole, then the lost ends of the lower one, then those of the upper one: the line
// they share belongs to the upper one.
TEST_CASE("tactical panel: a monster's upper bar loses its ends last (#252)", "[ui][tactical]") {
    constexpr int kWide = 88, kHigh = 7, kUpper = 2, kLower = 3, kLost = 4;
    const auto bar = [](int colour) {
        auto s = std::make_shared<render::Sprite>();
        s->size = {kWide, kHigh};
        s->coding = render::Sprite::Coding::raw;
        s->bytes.assign(static_cast<std::size_t>(kWide * kHigh), static_cast<std::uint8_t>(colour));
        return std::shared_ptr<const render::Sprite>{std::move(s)};
    };
    ui::TacticalPanelArt art;
    art.fonts = std::make_shared<render::FontSet>();
    art.bar_monster = bar(kUpper);
    art.bar_full = bar(kLower);
    art.bar_lost = bar(kLost);
    ui::TacticalPanel panel;
    panel.left.ship = 2;
    panel.left.bars = ui::TacticalPanelShip::Bars::monster;
    panel.left.upper_lost = 10;
    panel.left.lower_lost = -1;
    ui::Surface surface;
    ui::draw_tactical_panel(surface, art, panel, two_ships(25, 55), classic().combat, 0,
                            [](int) { return std::shared_ptr<const render::Sprite>{}; });
    std::int32_t shared = 0;  // the first line with the lower bar is the last one of the upper bar
    while (shared < ui::kScreenSize.h &&
           std::ranges::count(std::as_const(surface).pixels().row(shared), std::uint8_t{kLower}) == 0) {
        ++shared;
    }
    REQUIRE(shared < ui::kScreenSize.h - 1);
    CHECK(std::ranges::count(std::as_const(surface).pixels().row(shared), std::uint8_t{kLost}) > 0);
    CHECK(std::ranges::count(std::as_const(surface).pixels().row(shared + 1), std::uint8_t{kLost}) == 0);
}

TEST_CASE("tactical panel: a ship's name of wide letters stays in its window in the Remake (#1871)",
          "[ui][tactical][classic]") {
    ui::TacticalPanelArt art;
    art.fonts = test::lettered_fonts();
    // The columns the name takes; the window has those from 15 to 102.
    const auto columns = [&art](const std::string& name, bool remake) {
        const auto drawn = [&](const std::string& text) {
            ui::TacticalPanel panel;
            panel.shorten_names = remake;
            panel.left.ship = 1;
            panel.left.name = text;
            ui::Surface surface;
            ui::draw_tactical_panel(surface, art, panel, two_ships(25, 55), classic().combat, 0,
                                    [](int) { return std::shared_ptr<const render::Sprite>{}; });
            return surface;
        };
        const ui::Surface with = drawn(name);
        const ui::Surface without = drawn("");
        std::pair<std::int32_t, std::int32_t> out{640, -1};
        for (std::int32_t y = 361; y <= 374; ++y) {
            for (std::int32_t x = 0; x < 200; ++x) {
                if (with.pixels().at({x, y}) != without.pixels().at({x, y})) {
                    out = {std::min(out.first, x), std::max(out.second, x)};
                }
            }
        }
        return out;
    };
    const std::string wide(15, 'W');  // 90 columns without any space between the letters
    CHECK(columns(wide, false).first < 15);
    CHECK(columns(wide, true).first >= 15);
    CHECK(columns(wide, true).second <= 102);
    CHECK(columns("Wide", true) == columns("Wide", false));
}

// The warning takes the radar's place only in the turn of a human player's ship (0x2fd2e).
TEST_CASE("tactical panel: a monster's turn has no missile warning (#252)", "[ui][tactical]") {
    constexpr int kHuman = 0x64, kSign = 6;
    ui::TacticalPanelArt art;
    art.fonts = std::make_shared<render::FontSet>();
    auto sign = std::make_shared<render::Sprite>();
    sign->size = {4, 4};
    sign->coding = render::Sprite::Coding::raw;
    sign->bytes.assign(16, kSign);
    art.warning.fill(sign);
    sim::TacticalState s = two_ships(25, 55);
    s.step_word = 1;
    for (int p = 0; p < 8; ++p) {
        s.combat.players.w8(p, sim::pf::control, p == 0 ? kHuman : 0);
    }
    for (const int owner : {0, 1, 8, 11}) {
        s.combat.ships.w8(s.current, sf::owner, owner);
        ui::Surface surface;
        ui::draw_tactical_panel(surface, art, ui::TacticalPanel{}, s, classic().combat, 0, nullptr);
        CAPTURE(owner);
        CHECK((surface.pixels().at({500, 0x16B}) == kSign) == (owner == 0));
    }
}

// A stack launched since the panel was made is on the radar once a flight has drawn its still picture.
TEST_CASE("tactical panel: the still picture of a flight brings the radar up to date (#252)", "[ui][tactical]") {
    constexpr int kFighter = 0x1C, kDot = 0x1C, kCell = 40;
    ui::TacticalPanelArt art;
    art.fonts = std::make_shared<render::FontSet>();
    const sim::TacticalState made = two_ships(25, 55);
    sim::TacticalState now = made;
    now.combat.stacks.w16(0, mf::weapon, kFighter);
    now.combat.stacks.w16(0, mf::x, kCell * 20);
    now.combat.stacks.w16(0, mf::y, kCell * 20);
    const auto dot = [&](const ui::TacticalRadarNow& radar) {
        ui::Surface surface;
        ui::draw_tactical_panel(surface, art, ui::TacticalPanel{}, made, classic().combat, 0, nullptr, radar);
        return surface.pixels().at({500 + kCell * 3 / 2, 364 + kCell * 3 / 2}) == kDot;
    };
    CHECK_FALSE(dot({.state = &now}));
    CHECK(dot({.state = &now, .still = &now}));
}

// The grid, the move boxes, the shield arcs and the pointer's box stand where they stand at 640 columns, seen from the
// ship (#252: the first two overlays took the battle's own view instead of the screen's).
TEST_CASE("wide battle: the options' overlays stay at the ship, also at both ends of the field",
          "[ui][tactical][wide]") {
    for (const int x : {0, 3, 16, 40, 64, 77, 80}) {
        sim::TacticalState s = two_ships(x, x > 40 ? 20 : 60);
        s.saved_cc = 1;  // the shield switch
        const auto legal = [&s](int gx, int gy) {
            if (gx >= 0 && gx < sim::kTacticalGridW) {
                s.grid[static_cast<std::size_t>(gx) * sim::kTacticalGridH + static_cast<std::size_t>(gy)] =
                    sim::kGridLegal;
            }
        };
        for (int d = 1; d <= 3; ++d) {
            legal(x - d, 30);
            legal(x + d, 31);
        }
        const std::int32_t side = s.combat.attacker_player;
        for (const std::int32_t width : {640, 704, 854, 1066, 1280, 1620}) {
            CAPTURE(x, width);
            ui::TacticalCamera c = camera(width);
            c.settle(s);
            const std::int32_t left = c.left(s);
            const ui::TacticalSetup setup = ui::tactical_setup_at(s, side, std::nullopt, &c);
            REQUIRE(setup.view_x == left);
            const render::Point cell{(x - left) * ui::kTacticalCell, (30 - s.view_y) * ui::kTacticalCell};
            CHECK(cell.x >= 0);
            CHECK(cell.x < width);
            REQUIRE(setup.arcs_at.has_value());
            CHECK(*setup.arcs_at == render::Point{cell.x + ui::kTacticalCell / 2, cell.y + ui::kTacticalCell / 2});
            // Every reachable cell in sight has its box, and no other cell.
            std::vector<render::ClipRect> want;
            for (std::int32_t gx = left; gx * ui::kTacticalCell < left * ui::kTacticalCell + width; ++gx) {
                for (const int gy : {30, 31}) {
                    const bool reach = gy == 30 ? gx >= x - 3 && gx < x : gx > x && gx <= x + 3;
                    if (reach && gx < sim::kTacticalGridW) {
                        const std::int32_t px = (gx - left) * ui::kTacticalCell;
                        const std::int32_t py = (gy - s.view_y) * ui::kTacticalCell;
                        want.push_back({px, py, px + ui::kTacticalCell - 1, py + ui::kTacticalCell - 1});
                    }
                }
            }
            CHECK(ui::tactical_legal_boxes(s, {setup.view_x, setup.view_y}, {width, 480}) == want);
            // The pointer on a reachable cell: its box is one of them.
            for (const render::ClipRect& box : want) {
                if (box.x1 + 2 >= width) {
                    continue;
                }
                const auto hover = ui::tactical_setup_at(s, side, render::Point{box.x1 + 2, box.y1 + 2}, &c);
                CHECK(hover.hover_x * ui::kTacticalCell == box.x1);
                CHECK(hover.hover_y * ui::kTacticalCell == box.y1);
            }
            // The grid's lines are the borders of the cells up to the canvas' edge.
            ui::Surface surface;
            surface.set_width(width);
            ui::draw_tactical_grid(surface);
            for (std::int32_t px = 0; px < width; ++px) {
                if ((surface.pixels().at({px, 30}) != 0) != (px % ui::kTacticalCell == 0)) {
                    FAIL_CHECK("grid at column " << px);
                }
            }
        }
    }
}

TEST_CASE("wide battle: the switched on move boxes follow the screen's view", "[ui][tactical][wide]") {
    for (const std::int32_t width : {640, 704, 854, 1066, 1280, 1620}) {
        sim::TacticalState* battle = nullptr;
        const auto screen = human_screen(width, &battle);
        REQUIRE(screen->waiting());
        const int gx = battle->combat.ships.u8(battle->current, sf::grid_x);
        const int gy = battle->combat.ships.u8(battle->current, sf::grid_y);
        for (int d = 1; d <= 3; ++d) {  // cells the ship could reach
            battle->grid[static_cast<std::size_t>(gx) * sim::kTacticalGridH + static_cast<std::size_t>(gy + d)] =
                sim::kGridLegal;
        }
        const auto click = [&screen](render::Point at) {
            ui::InputEvent e;
            e.type = ui::InputEvent::Type::mouse_down;
            e.button = ui::MouseButton::left;
            e.pos = at;
            screen->handle(e);
        };
        const std::int32_t dx = (width - 640) / 2;
        const render::ClipRect& options =
            ui::kTacticalButtons[static_cast<std::size_t>(ui::TacticalButton::options)].hit;
        render::Point button{};
        for (std::int32_t px = 0; px < width && button.x == 0; ++px) {  // the panel's parts stand further apart
            const auto at = ui::TacticalPanelPlaces::for_width(width).on_panel({px, options.y1 + 5});
            if (at && at->x == options.x1 + 5) {
                button = {px, options.y1 + 5};
            }
        }
        REQUIRE(button.x > 0);
        click(button);
        for (int k = 0; k < 60; ++k) {
            screen->tick();
        }
        REQUIRE(screen->options().is_open());
        for (const ui::TacticalSwitch which : {ui::TacticalSwitch::legal_boxes, ui::TacticalSwitch::shields}) {
            if (!screen->options().switches[which]) {
                const auto& rows = ui::kLampZoneY.at(static_cast<std::size_t>(which));
                click({ui::kLampZoneX1 + 10 + dx, (rows[0] + rows[1]) / 2});
            }
            REQUIRE(screen->options().switches[which]);
        }
        const sim::TacticalState& s = screen->run()->state;
        const ui::TacticalSetup& setup = screen->setup();
        CAPTURE(width, setup.view_x, s.view_x);
        CHECK(setup.legal_boxes.size() == 3);
        CHECK(setup.legal_boxes == ui::tactical_legal_boxes(s, {setup.view_x, setup.view_y}, {width, 480}));
        REQUIRE(setup.arcs_at.has_value());
        const std::int32_t cell = (s.combat.ships.u8(s.current, sf::grid_x) - setup.view_x) * ui::kTacticalCell;
        for (const render::ClipRect& box : setup.legal_boxes) {
            CHECK(box.x1 == cell);
        }
        CHECK(setup.arcs_at->x > cell);
        CHECK(setup.arcs_at->x <= cell + 40);
    }
}

// The column right of the view belongs to no cell on the screen (0x33b19), though a ship there may start a pixel
// earlier.
TEST_CASE("tactical screen: a ship right of the view is not drawn at all (#252)", "[ui][tactical]") {
    constexpr int kSide = 24, kColour = 9;
    ui::TacticalArt art;
    render::Sprite block;
    block.size = {kSide, kSide};
    block.coding = render::Sprite::Coding::raw;
    block.bytes.assign(static_cast<std::size_t>(kSide * kSide), kColour);
    const auto drawn = [&](int column, int hull) {
        ui::TacticalSetup setup;
        setup.view_x = 10;
        setup.view_y = 10;
        setup.ships.push_back({.slot = 1, .x = 10 + column, .y = 15, .hull = hull});
        const auto picture = std::make_shared<const render::Sprite>(block);
        for (std::int32_t k = 0; k < 4 * 2; ++k) {  // every engine frame, both sides
            art.ships[{0, 0, 0, k % 4, 0, 0, k / 4}] = picture;
        }
        ui::Surface surface;
        ui::draw_tactical(surface, art, setup);
        std::ptrdiff_t n = 0;
        for (std::int32_t row = 0; row < ui::kScreenSize.h; ++row) {
            n += std::ranges::count(std::as_const(surface).pixels().row(row), std::uint8_t{kColour});
        }
        return n > 0;
    };
    for (int hull = 0; hull < 6; ++hull) {
        CAPTURE(hull);
        CHECK(drawn(31, hull));
        CHECK_FALSE(drawn(32, hull));
    }
}

// Grey steps with nothing black but colour 0, for signs that look for the closest colour.
formats::Vga6Palette greys() {
    formats::Vga6Palette p{};
    for (std::size_t k = 1; k < p.size(); ++k) {
        const auto v = static_cast<std::uint8_t>(1 + k % 63);
        p.at(k) = {v, v, v};
    }
    return p;
}

// With `signs` a ship keeps the sign of its side while it vanishes and appears again, though it is drawn apart then.
TEST_CASE("tactical screen: a ship that cloaks keeps its sign (#252)", "[ui][tactical][access]") {
    constexpr int kSide = 24, kColour = 9;
    ui::TacticalArt art;
    auto block = std::make_shared<render::Sprite>();
    block->size = {kSide, kSide};
    block->coding = render::Sprite::Coding::raw;
    block->bytes.assign(static_cast<std::size_t>(kSide * kSide), kColour);
    art.ships[{0, 0, 0, 0, 0, 0, 0}] = block;
    const auto other_pixels = [&](bool signs, ui::TacticalShip::Cloak cloak) {
        ui::TacticalSetup setup;
        setup.ships.push_back({.slot = 1, .x = 10, .y = 10, .hull = 1, .cloak = cloak});
        ui::Surface surface;
        surface.set_palette(greys());
        const ui::TacticalEffectOp op{
            .kind = ui::TacticalEffectOp::Kind::cloaked, .at = {200, 200}, .ship = 1, .turn = 8};
        ui::set_access_look({.signs = signs});
        ui::draw_tactical_effects(surface, art, setup, 0, {op});
        ui::set_access_look({});
        std::ptrdiff_t n = 0;
        for (std::int32_t row = 0; row < ui::kScreenSize.h; ++row) {
            n += std::ranges::count_if(std::as_const(surface).pixels().row(row),
                                       [](std::uint8_t v) { return v != 0 && v != kColour; });
        }
        return n;
    };
    for (const auto cloak :
         {ui::TacticalShip::Cloak::none, ui::TacticalShip::Cloak::half, ui::TacticalShip::Cloak::hidden}) {
        CAPTURE(static_cast<int>(cloak));
        CHECK(other_pixels(false, cloak) == 0);
        CHECK(other_pixels(true, cloak) > 0);
    }
}

// The planet's picture on the map is packed; its sign is placed by the unpacked one.
TEST_CASE("tactical screen: with signs a colony has the sign of its side (#252)", "[ui][tactical][access]") {
    constexpr int kSide = 24, kColour = 9;
    ui::TacticalArt art;
    auto pixels = std::make_shared<render::Sprite>();
    pixels->size = {kSide, kSide};
    pixels->coding = render::Sprite::Coding::raw;
    pixels->bytes.assign(static_cast<std::size_t>(kSide * kSide), kColour);
    art.planet_pixels = pixels;
    art.palette = greys();
    auto packed = std::make_shared<render::Sprite>();  // nothing in it: only the sign is seen
    packed->size = pixels->size;
    art.planet = packed;
    const auto seen = [&](bool signs, int owner) {
        ui::TacticalSetup setup;
        setup.planet_type = 0;
        setup.ring = false;
        setup.sides = {{owner, 2}};
        setup.ships.push_back({.slot = 0, .owner = owner, .x = 10, .y = 10});
        ui::set_access_look({.signs = signs});
        ui::Surface surface;
        ui::draw_tactical(surface, art, setup);
        ui::set_access_look({});
        return surface;
    };
    const auto same = [](const ui::Surface& one, const ui::Surface& other) {
        for (std::int32_t row = 0; row < ui::kScreenSize.h; ++row) {
            if (!std::ranges::equal(one.pixels().row(row), other.pixels().row(row))) {
                return false;
            }
        }
        return true;
    };
    CHECK_FALSE(same(seen(true, 1), seen(false, 1)));
    CHECK(same(seen(true, 8), seen(false, 8)));  // side 8 has no sign
}

// 0x2e96f: the list has a line for each of the eight slots, an empty one stays free.
TEST_CASE("tactical panel: an empty weapon slot leaves its line free (#252)", "[ui][tactical]") {
    sim::TacticalState s = two_ships(25, 55);
    sim::RecordTable& S = s.combat.ships;
    for (int k = 0; k < 8; ++k) {
        S.w16(1, sf::weapon(k, sf::w_id), k == 1 || k == 4 ? 3 : 0);
        S.w8(1, sf::weapon(k, sf::w_count), k == 1 || k == 4 ? 2 : 0);
    }
    const ui::TacticalPanel panel =
        ui::tactical_panel(s, nullptr, classic().combat, nullptr, ui::TacticalTexts{}, 1, false, {});
    REQUIRE(panel.lines.size() == 2);
    CHECK(panel.lines[0].row == 1);
    CHECK(panel.lines[1].row == 4);
}

// 0x1489f4: a unit whose picture starts in the last column is not seen, one that reaches into it is.
TEST_CASE("tactical panel: a fighter that starts in the last column is not drawn (#252)", "[ui][tactical]") {
    constexpr int kFighter = 0x1F, kSide = 24, kColour = 9, kLast = 639;
    ui::TacticalPanelArt art;
    render::Sprite block;
    block.size = {kSide, kSide};
    block.coding = render::Sprite::Coding::raw;
    block.bytes.assign(static_cast<std::size_t>(kSide * kSide), kColour);
    for (auto& side : art.fighters) {
        side.assign(std::size_t{4} * 16, {std::make_shared<const render::Sprite>(block)});
    }
    sim::TacticalState s = two_ships(25, 55);
    sim::RecordTable& K = s.combat.stacks;
    K.w16(0, mf::weapon, kFighter);
    K.w16(0, mf::count, 12);
    K.w16(0, mf::y, (s.view_y + 5) * 20);
    bool reached = false;
    for (int back = 1; back <= 40; ++back) {
        CAPTURE(back);
        K.w16(0, mf::x, s.view_x * 20 + 640 - back);
        ui::Surface surface;
        surface.set_clip({0, 0, kLast, 350});
        ui::draw_tactical_stacks(surface, art, s, classic().combat, 1, -1, -1, std::nullopt);
        for (std::int32_t y = 0; y < 350; ++y) {
            const auto row = std::as_const(surface).pixels().row(y);
            if (row[kLast] == kColour) {
                reached = true;
                CHECK(row[kLast - 1] == kColour);
            }
        }
    }
    CHECK(reached);
}

TEST_CASE("tactical screen: a smaller size of the picture as long as the field is not in sight (#454)",
          "[ui][tactical][wide][picture-size]") {
    const auto screen = human_screen(640);
    CHECK(screen->shows_more({1920, 1080}, {960, 540}));
    CHECK(screen->shows_more({2560, 1440}, {1920, 1080}));        // 81 columns, but not all rows
    CHECK_FALSE(screen->shows_more({3840, 2160}, {1920, 1600}));  // the whole field
}

TEST_CASE("tactical screen: the options panel over smaller dots takes its clicks where it is seen (#454)",
          "[ui][tactical][wide][picture-size]") {
    using Type = ui::InputEvent::Type;
    const render::Size canvas{1920, 1080};
    const ui::BoxScale boxes = ui::BoxScale::over(canvas, 2);
    const auto screen = human_screen(640);
    screen->set_canvas(canvas, boxes, true);
    const render::ClipRect& button = ui::kTacticalButtons[static_cast<std::size_t>(ui::TacticalButton::options)].hit;
    mouse(*screen, Type::mouse_down,
          ui::TacticalPanelPlaces::for_canvas(canvas).on_canvas({button.x1 + 5, button.y1 + 5}));
    for (int k = 0; k < 60; ++k) {
        screen->tick();
    }
    REQUIRE(screen->options().is_open());
    // As at the automatic size: the lower edge of the panel is the lower edge of the window.
    const render::Point by = ui::options_shift({960, 540});
    CHECK(by == render::Point{160, 60});
    const auto& lamp = ui::kLampZoneY.at(static_cast<std::size_t>(ui::TacticalSwitch::grid));
    const bool on = screen->options().switches[ui::TacticalSwitch::grid];
    mouse(*screen, Type::mouse_down, boxes.to_whole(render::Point{ui::kLampZoneX1 + 10 + by.x, lamp[0] + 3 + by.y}));
    CHECK(screen->options().switches[ui::TacticalSwitch::grid] != on);
    mouse(*screen, Type::mouse_down,
          boxes.to_whole(render::Point{ui::kOptionsInfoAt.x + 5 + by.x, ui::kOptionsInfoAt.y + 5 + by.y}));
    CHECK_FALSE(screen->options().is_open());
}

// The moments of an animation are recorded before they are shown: the window may change its size in between (#1556).
TEST_CASE("wide battle: a moment recorded for another canvas is shown as this one shows it", "[ui][tactical][wide]") {
    const sim::TacticalState s = two_ships(40, 41);
    constexpr std::array<render::Size, 5> kCanvases{{{854, 480}, {1280, 480}, {1620, 480}, {1920, 1080}, {960, 720}}};
    for (const render::Size from : kCanvases) {
        for (const render::Size to : kCanvases) {
            INFO(from.w << "x" << from.h << " to " << to.w << "x" << to.h);
            if ((from.h > 480) != (to.h > 480)) {
                continue;  // rows begin anew there: below
            }
            ui::TacticalCamera c;
            c.set_size(from);
            c.look({40, 30}, s);
            ui::TacticalSetup recorded = ui::tactical_setup_at(s, 0, {}, &c);
            c.set_size(to);
            const ui::TacticalSetup now = ui::tactical_setup_at(s, 0, {}, &c);
            ui::TacticalCamera::fit(recorded, s, to);
            CHECK(recorded.view_x == now.view_x);
            CHECK(recorded.view_y == now.view_y);
            CHECK(recorded.shift == now.shift);
            CHECK(recorded.layers == now.layers);
            CHECK(recorded.canvas == to);
        }
    }
    // From and to the battle's own view: always on the field, and back where it was.
    for (const render::Size to : kCanvases) {
        INFO(to.w << "x" << to.h);
        ui::TacticalCamera c;
        ui::TacticalSetup setup = ui::tactical_setup_at(s, 0, {}, &c);
        const ui::TacticalSetup before = setup;
        ui::TacticalCamera::fit(setup, s, ui::kScreenSize);
        CHECK(setup.view_x == before.view_x);  // nothing to do, as always in Classic
        CHECK(setup.layers == before.layers);
        ui::TacticalCamera::fit(setup, s, to);
        c.set_size(to);
        CHECK(setup.view_x >= std::min(0, c.max_left() / 2));
        CHECK(setup.view_x <= std::max(0, c.max_left()));
        CHECK(setup.view_y >= std::min(0, c.max_top() / 2));
        CHECK(setup.view_y <= std::max(0, c.max_top()));
        ui::TacticalCamera::fit(setup, s, ui::kScreenSize);
        CHECK(setup.view_x == before.view_x);
        CHECK(setup.view_y == before.view_y);
        CHECK(setup.shift == before.shift);
    }
    // A set-up no camera has placed stays as it is.
    ui::TacticalSetup plain = ui::tactical_setup_at(s, 0, {});
    const std::int32_t view = plain.view_x;
    ui::TacticalCamera::fit(plain, s, {1920, 1080});
    CHECK(plain.view_x == view);
}

// F10 over a battle: the tiles, the notices and the refusals read the language anew (#1296).
TEST_CASE("wide battle: another language counts at once in a battle that runs", "[ui][tactical][wide][language]") {
    ui::set_access_look({}, Language::english);
    const auto screen = human_screen(1280);
    ui::set_access_look({}, Language::german);
    CHECK(static_cast<Language>(screen->run()->language) == Language::german);
    ui::set_access_look({}, Language::english);
    CHECK(static_cast<Language>(screen->run()->language) == Language::english);
}
