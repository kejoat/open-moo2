// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The battle screen on a canvas higher than the original's 480 rows (#507, docs/design/tall-screens.md): which cells it
// shows, what clicks in the added rows mean, scrolling, the panel at the bottom, and that the rules do not notice the
// size. Columns: wide_tactical_test.cpp, animations: tactical_anim_test.cpp. Synthetic data only.
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <random>
#include <span>
#include <utility>
#include <vector>

#include "../sim/tactical_cases.inc"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/core/comfort_features.hpp"
#include "openmoo2/ui/battle_tiles_view.hpp"
#include "openmoo2/ui/tactical_options.hpp"
#include "openmoo2/ui/tactical_panel.hpp"
#include "openmoo2/ui/tactical_screen.hpp"
#include "openmoo2/ui/wide_tactical.hpp"

using namespace openmoo2;
namespace sf = sim::sf;
using Kind = sim::TacticalEvent::Kind;
using Type = ui::InputEvent::Type;

namespace {

constexpr std::int32_t kCell = ui::kTacticalCell;
// Canvases higher than 480 rows, with and without more columns, up to the largest.
constexpr std::array<render::Size, 9> kSizes{{{640, 525},
                                              {640, 600},
                                              {854, 533},
                                              {960, 540},
                                              {960, 600},
                                              {1280, 539},
                                              {1280, 720},
                                              {640, 1000},
                                              ui::kTacticalLargestCanvas}};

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

// A battle of two small ships: ship 1 of the attacker at (40, y1), ship 2 of the defender at (42, y2).
sim::TacticalState two_ships(int y1, int y2) {
    const auto file = sim::parse_tactical_state(sim::tactical_cases::kBattles[0].state);
    REQUIRE(file.has_value());
    sim::TacticalState s = file->state;
    REQUIRE(s.combat.count > 2);
    sim::RecordTable& S = s.combat.ships;
    for (int i = 0; i < s.combat.count; ++i) {
        S.w8(i, sf::removed, i == 1 || i == 2 ? 0 : 5);
        S.w8(i, sf::hull_class, 0);
    }
    for (const auto& [ship, x, y] : {std::array{1, 40, y1}, std::array{2, 42, y2}}) {
        S.w8(ship, sf::grid_x, x);
        S.w8(ship, sf::grid_y, y);
        S.w8(ship, sf::owner, ship == 1 ? s.combat.attacker_player : s.combat.defender_player);
    }
    for (int m = 0; m < s.combat.stacks.count(); ++m) {
        s.combat.stacks.w16(m, sim::mf::weapon, 0);
    }
    s.grid.fill(sim::kGridEmpty);
    s.current = 1;
    s.scan = 0;
    s.boarding = 0;
    s.view_x = 24;
    s.view_y = std::clamp(y1 - 9, 0, ui::kTacticalMaxViewY);  // as the battle jumps to a ship
    return s;
}

ui::TacticalCamera camera(render::Size canvas) {
    ui::TacticalCamera c;
    c.set_size(canvas);
    return c;
}

// True when the ship's cell is inside the rows the camera shows.
bool whole(const ui::TacticalCamera& c, const sim::TacticalState& s, int ship) {
    const int y = s.combat.ships.u8(ship, sf::grid_y);
    return y >= c.top(s) && y < c.top(s) + c.rows();
}

// A battle of a human attacker on a canvas, at the first ship that waits for an order.
std::unique_ptr<ui::TacticalScreen> human_screen(render::Size canvas, sim::TacticalState** state = nullptr,
                                                 std::size_t number = 0, bool animations = false) {
    const auto file = sim::parse_tactical_state(sim::tactical_cases::kBattles[number].state);
    REQUIRE(file.has_value());
    auto run = std::make_unique<ui::TacticalRun>();
    run->state = file->state;
    run->pictures = file->pictures;
    run->combat = &classic().combat;
    run->rules = &classic().tactical;
    run->animations = animations;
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
    screen->set_canvas(canvas);
    for (int k = 0; k < 20000 && !screen->waiting() && !screen->ended(); ++k) {
        screen->tick();
    }
    REQUIRE(screen->waiting());
    return screen;
}

// Sends one mouse event to the screen.
void mouse(ui::TacticalScreen& screen, Type type, render::Point at, ui::MouseButton button = ui::MouseButton::left) {
    ui::InputEvent e;
    e.type = type;
    e.pos = at;
    e.button = button;
    screen.handle(e);
}

// A place on the panel, in the original's pixels, as a click on this canvas.
render::Point on_canvas(render::Size canvas, render::Point panel) {
    return ui::TacticalPanelPlaces::for_canvas(canvas).on_canvas(panel);
}

std::shared_ptr<const render::Sprite> plain(render::Size size, std::uint8_t colour) {
    auto s = std::make_shared<render::Sprite>();
    s->size = size;
    s->coding = render::Sprite::Coding::raw;
    s->bytes.assign(static_cast<std::size_t>(size.w) * static_cast<std::size_t>(size.h), colour);
    return s;
}

}  // namespace

TEST_CASE("tall battle: with 480 rows the rows are those of the battle's own view", "[ui][tactical][tall]") {
    for (const std::int32_t width : {640, 854, 1280}) {
        CAPTURE(width);
        sim::TacticalState s = two_ships(30, 50);
        ui::TacticalCamera c = camera({width, 480});
        CHECK_FALSE(c.tall());
        CHECK(c.rows() == ui::kTacticalViewRows);
        CHECK(c.max_top() == ui::kTacticalMaxViewY);
        CHECK(c.map_height() == ui::kTacticalPanelAt.y);
        c.settle(s);
        c.look({40, 5}, s);
        CHECK(c.top(s) == s.view_y);
        const auto setup = ui::tactical_setup_at(s, 0, std::nullopt, &c);
        CHECK(setup.view_y == s.view_y);
        CHECK(setup.shift.y == 0);
        for (std::size_t k = 1; k < setup.layers.size(); k += 2) {
            CHECK(setup.layers.at(k) == ui::tactical_setup_at(s, 0, std::nullopt).layers.at(k));
        }
        const auto memory = c.memory();
        CHECK(std::all_of(memory.begin() + sim::kTacticalCameraColumns, memory.end(), [](int v) { return v == 0; }));
    }
}

TEST_CASE("tall battle: ships above each other are in sight when they fit", "[ui][tactical][tall]") {
    for (const render::Size size : kSizes) {
        CAPTURE(size.w, size.h);
        sim::TacticalState s = two_ships(20, 40);
        ui::TacticalCamera c = camera(size);
        c.settle(s);
        const bool fit = c.rows() > 25;  // the first ship keeps four cells to the edge
        CHECK(whole(c, s, 1));
        CHECK(whole(c, s, 2) == fit);
        CHECK(c.top(s) >= 0);
        CHECK(c.top(s) <= c.max_top());
        // The other side's turn: the battle jumps to its ship, the screen only when that is not in sight.
        const std::int32_t before = c.top(s);
        s.current = 2;
        s.view_y = 40 - 9;
        c.settle(s);
        CHECK(whole(c, s, 2));
        CHECK((c.top(s) == before) == fit);
        CHECK((c.left(s) == s.view_x) == (size.w == 640));
    }
}

TEST_CASE("tall battle: the screen moves only for what is not in sight", "[ui][tactical][tall]") {
    for (const render::Size size : kSizes) {
        CAPTURE(size.w, size.h);
        sim::TacticalState s = two_ships(25, 25);
        ui::TacticalCamera c = camera(size);
        c.look({40, 25}, s);
        const std::int32_t top = c.top(s);
        // A volley at a ship in the last whole row.
        s.combat.ships.w8(2, sf::grid_y, top + c.rows() - 1);
        s.view_y = std::clamp(top + c.rows() - 10, 0, ui::kTacticalMaxViewY);
        c.follow({.kind = Kind::volley, .ship = 1, .target = 2}, s);
        CHECK(c.top(s) == top);
        const ui::TacticalSetup setup = ui::tactical_setup_at(s, 0, {}, &c);
        CHECK(setup.view_y == top);
        CHECK(setup.shift == render::Point{(s.view_x - setup.view_x) * kCell, (s.view_y - top) * kCell});
        if (top == c.max_top()) {
            continue;  // the whole field is in sight
        }
        const std::int32_t left = c.left(s);
        s.combat.ships.w8(2, sf::grid_y, top + c.rows());
        c.follow({.kind = Kind::volley, .ship = 1, .target = 2}, s);
        CHECK(c.top(s) > top);
        CHECK(whole(c, s, 2));
        CHECK(c.left(s) == left);  // the columns had no reason to move
        // What the battle's own view does not show either is not followed.
        s.view_y = 50;
        s.combat.ships.w8(1, sf::grid_y, 0);
        c.look({40, 60}, s);
        const std::int32_t now = c.top(s);
        c.follow({.kind = Kind::launch, .ship = 1, .weapon = 14}, s);
        CHECK(c.top(s) == now);
    }
}

TEST_CASE("tall battle: what moves in the added rows is shown", "[ui][tactical][tall]") {
    const sim::TacticalState s = two_ships(25, 36);  // the battle's view ends at row 33
    const sim::TacticalEvent turn{.kind = Kind::turn_step, .ship = 2, .visible = false};
    ui::TacticalCamera wide = camera({1280, 480});
    ui::TacticalCamera tall = camera({640, 600});
    wide.settle(s);
    tall.settle(s);
    CHECK_FALSE(wide.shown(turn, s).visible);
    CHECK(tall.shown(turn, s).visible);
}

TEST_CASE("tall battle: scrolling goes to both ends of the map and takes the battle's view along",
          "[ui][tactical][tall]") {
    for (const render::Size size : kSizes) {
        CAPTURE(size.w, size.h);
        sim::TacticalState s = two_ships(30, 31);
        ui::TacticalCamera c = camera(size);
        c.settle(s);
        CHECK(c.max_top() + c.rows() == sim::kTacticalGridH);
        for (const int step : {3, -3}) {
            for (int k = 0; k < 40; ++k) {
                const render::Point along = c.scroll({0, step}, s);
                CHECK(along.x == 0);
                s.view_y += along.y;
                c.remember(s);
                c.settle(s);  // does not jump back
                CHECK(s.view_y >= c.top(s));
                CHECK(s.view_y + ui::kTacticalViewRows <= c.top(s) + c.rows());
            }
            CHECK(c.top(s) == (step > 0 ? c.max_top() : 0));
        }
    }
}

TEST_CASE("tall battle: a new size keeps the middle, and 480 rows are the battle's view again",
          "[ui][tactical][tall]") {
    const sim::TacticalState s = two_ships(30, 31);
    ui::TacticalCamera c = camera({960, 540});
    c.look({40, 40}, s);
    CHECK(c.corner(s) == render::Point{16, 30});
    c.set_size({960, 660});
    CHECK(c.corner(s) == render::Point{16, 27});
    c.set_size({960, 540});
    CHECK(c.corner(s) == render::Point{16, 30});
    c.set_size({960, 480});
    CHECK(c.corner(s) == render::Point{16, s.view_y});
    c.set_size({640, 540});
    CHECK(c.left(s) == s.view_x);
    c.settle(s);  // begins anew
    CHECK(whole(c, s, 1));
}

TEST_CASE("tall battle: the memory of the view comes back at the same size only", "[ui][tactical][tall]") {
    const sim::TacticalState s = two_ships(30, 31);
    for (const render::Size size : kSizes) {
        CAPTURE(size.w, size.h);
        ui::TacticalCamera c = camera(size);
        CHECK(c.memory() == sim::TacticalCameraMemory{});  // not begun
        c.settle(s);
        c.look({35, 45}, s);
        const auto memory = c.memory();
        ui::TacticalCamera again = camera(size);
        again.restore(memory);
        CHECK(again.memory() == memory);
        CHECK(again.corner(s) == c.corner(s));
        CHECK(ui::tactical_setup_at(s, 0, {}, &again).layers == ui::tactical_setup_at(s, 0, {}, &c).layers);
        for (const render::Size other : {render::Size{size.w, 480}, render::Size{size.w, size.h + 1}}) {
            ui::TacticalCamera begun = camera(other);
            begun.restore(memory);
            CHECK(begun.memory() == sim::TacticalCameraMemory{});
        }
    }
    // A save from before the rows: for 480 rows as it was, for more rows nothing.
    const sim::TacticalCameraMemory old{960, 12, 1, 2, 3, 24, 1, 40, 30};
    ui::TacticalCamera same = camera({960, 480});
    same.restore(old);
    CHECK(same.left(s) == 12);
    CHECK(same.memory() == old);
    ui::TacticalCamera tall = camera({960, 540});
    tall.restore(old);
    CHECK(tall.memory() == sim::TacticalCameraMemory{});
}

TEST_CASE("tall battle: clicks, scrolling and the radar on the screen", "[ui][tactical][tall]") {
    for (const render::Size size : kSizes) {
        CAPTURE(size.w, size.h);
        const auto screen = human_screen(size);
        CHECK(screen->canvas_height() == size.h);
        const sim::TacticalState& s = screen->run()->state;
        const ui::TacticalSetup& setup = screen->setup();
        const std::int32_t rows = 18 + (size.h - 480) / 20, last = sim::kTacticalGridH - rows;
        const auto ship = setup.ships.at(static_cast<std::size_t>(s.current));
        CHECK(ship.y >= setup.view_y);
        CHECK(ship.y < setup.view_y + rows);

        // The last row of the canvas scrolls, the one where the original's screen ended does not.
        const auto wait = [&] {
            for (int k = 0; k < 200; ++k) {
                screen->tick();
            }
        };
        const std::int32_t before = setup.view_y;
        if (size.h > 485) {
            mouse(*screen, Type::mouse_move, {300, 479});
            wait();
            CHECK(setup.view_y == before);
        }
        mouse(*screen, Type::mouse_move, {300, size.h - 1});
        wait();
        CHECK(setup.view_y == last);
        mouse(*screen, Type::mouse_move, {300, 0});
        wait();
        CHECK(setup.view_y == 0);
        mouse(*screen, Type::mouse_move, {300, 170});
        wait();
        CHECK(setup.view_y == 0);

        // SCAN stands at the bottom; where it was in the original there is map now.
        const render::Point scan{362, 373};
        mouse(*screen, Type::mouse_down, on_canvas(size, scan));
        CHECK(s.scan == 1);
        mouse(*screen, Type::mouse_down, on_canvas(size, scan));
        CHECK(s.scan == 0);
        CHECK(screen->drag_from({300, size.h - 121}));
        CHECK_FALSE(screen->drag_from({300, size.h - 120}));
        // The radar: a click on row 66 of its cells brings that row to the middle.
        mouse(*screen, Type::mouse_down, on_canvas(size, {500 + 60, 364 + 51}));
        CHECK(setup.view_y == std::clamp(34 - rows / 2, 0, last));
        mouse(*screen, Type::mouse_down, on_canvas(size, {500 + 60, 364 + 100}));
        CHECK(setup.view_y == last);
    }
}

TEST_CASE("tall battle: every cell in sight is picked where it is seen", "[ui][tactical][tall]") {
    using What = ui::TacticalPick::What;
    for (const render::Size size : kSizes) {
        CAPTURE(size.w, size.h);
        sim::TacticalState* battle = nullptr;
        const auto screen = human_screen(size, &battle);
        screen->order({sim::TacticalOrder::Kind::look, 40, 60});
        const render::Point corner{screen->setup().view_x, screen->setup().view_y};
        battle->grid.fill(sim::kGridLegal);
        const std::int32_t half = [&] {
            const int hull = battle->combat.ships.u8(battle->current, sf::hull_class);
            return hull == 0 ? 0 : hull < 3 ? 10 : 20;
        }();
        const std::int32_t height = ui::tactical_map_height(size.h);
        const std::int32_t column =
            10 + std::max(-corner.x, 0);  // of the canvas; a wide one has stars beside the field
        for (std::int32_t y = 0; y * kCell < height; ++y) {
            // The pointer's hot point is 12 pixels in; a larger ship is held at its middle.
            const render::Point at{column * kCell - 12 + half + 10, y * kCell - 12 + half + 5};
            if (at.y < 0 || at.y >= height) {
                continue;
            }
            const auto p = ui::tactical_pick(*battle, at, corner);
            const bool on_field = corner.y + y < sim::kTacticalGridH;
            CHECK((p.what == What::move) == on_field);
            if (on_field) {
                CHECK(p.x == corner.x + column);
                CHECK(p.y == corner.y + y);
            }
            mouse(*screen, Type::mouse_move, at);  // and the box stands there
            CHECK((screen->setup().hover_y == y) == on_field);
        }
        // Over the panel nothing is picked.
        mouse(*screen, Type::mouse_move, {200, height});
        CHECK(screen->setup().hover_y == -1);
        CHECK(screen->pointer_cursor({200, height}) == ui::kPointerNormal);
        CHECK(screen->pointer_cursor({200, height - 1}) != ui::kPointerNormal);
    }
}

TEST_CASE("tall battle: a turn towards the rows below the field stays on it", "[ui][tactical][tall]") {
    sim::TacticalState* battle = nullptr;
    const auto screen = human_screen({1280, 539}, &battle);  // half a row more than whole ones
    screen->order({sim::TacticalOrder::Kind::look, 40, 67});
    REQUIRE(screen->setup().view_y == 48);
    const render::Point below{600, ui::tactical_map_height(539) - 1};
    mouse(*screen, Type::mouse_down, below, ui::MouseButton::right);
    mouse(*screen, Type::mouse_up, below, ui::MouseButton::right);
    CHECK_FALSE(screen->ended());  // the order was one the battle knows
}

TEST_CASE("tall battle: the switched on overlays fill the added rows", "[ui][tactical][tall]") {
    for (const render::Size size : kSizes) {
        CAPTURE(size.w, size.h);
        sim::TacticalState s = two_ships(30, 31);
        s.grid.fill(sim::kGridLegal);
        ui::TacticalCamera c = camera(size);
        c.settle(s);
        const std::int32_t height = c.map_height();
        const auto boxes = ui::tactical_legal_boxes(s, c.corner(s), size);
        const auto columns = std::min(c.left(s) + (size.w + 19) / 20, sim::kTacticalGridW) - std::max(c.left(s), 0);
        const auto rows = std::min((height + 19) / 20, sim::kTacticalGridH - c.top(s));
        CHECK(boxes.size() == static_cast<std::size_t>(columns) * static_cast<std::size_t>(rows));
        ui::Surface surface;
        surface.set_size(size);
        ui::draw_tactical_grid(surface);
        for (std::int32_t y = 0; y < size.h; ++y) {
            const bool line = y < height && y % kCell == 0;
            CHECK((surface.pixels().at({30, y}) != 0) == line);
            CHECK((surface.pixels().at({40, y}) != 0) == (y < height));
        }
        // The shield arcs go to the last row of the map and not into the panel.
        surface.fill(0);
        ui::draw_tactical_arcs(surface, nullptr, {320, 100}, 2, 0);
        CHECK(surface.pixels().at({320, height - 1}) != 0);
        CHECK(std::ranges::count(surface.pixels().row(height), std::uint8_t{0}) == size.w);
    }
}

TEST_CASE("tall battle: the map is drawn down to the panel, the panel as at 480 rows", "[ui][tactical][tall]") {
    ui::TacticalArt art;
    art.layers.fill(plain({640, 480}, 9));
    auto metal = std::make_shared<render::Sprite>();
    metal->size = {640, 129};
    metal->coding = render::Sprite::Coding::raw;
    for (std::int32_t k = 0; k < 640 * 129; ++k) {
        metal->bytes.push_back(static_cast<std::uint8_t>(10 + k * 7 % 239));
    }
    art.panel = metal;
    for (const render::Size size : kSizes) {
        for (const std::int32_t at : {0, 1, 240, 479}) {
            CAPTURE(size.w, size.h, at);
            ui::TacticalSetup setup;
            setup.layers = {at, at, at, at, at, at};
            ui::Surface tall;
            tall.set_size(size);
            ui::draw_tactical(tall, art, setup);
            const std::int32_t height = ui::tactical_map_height(size.h);
            for (std::int32_t y = 0; y < height; ++y) {
                if (std::ranges::count(tall.pixels().row(y), std::uint8_t{9}) != size.w) {
                    FAIL_CHECK("a hole in row " << y);
                }
            }
            ui::Surface low;
            low.set_width(size.w);
            ui::draw_tactical(low, art, setup);
            for (std::int32_t y = 351; y < 480; ++y) {
                if (!std::ranges::equal(low.pixels().row(y), tall.pixels().row(y + size.h - 480))) {
                    FAIL_CHECK("another panel in row " << y);
                }
            }
        }
    }
}

TEST_CASE("tall battle: help, buttons and the options panel stand on the panel", "[ui][tactical][tall]") {
    for (const render::Size size : kSizes) {
        CAPTURE(size.w, size.h);
        const auto places = ui::TacticalPanelPlaces::for_canvas(size);
        const auto flat = ui::TacticalPanelPlaces::for_width(size.w);
        CHECK(places.down == size.h - 480);
        const auto first = flat.on_canvas(ui::help::battle({}, false));
        const auto moved = places.on_canvas(ui::help::battle({}, false));
        REQUIRE(first.areas.size() == moved.areas.size());
        for (std::size_t k = 0; k < first.areas.size(); ++k) {
            CHECK(moved.areas[k].x1 == first.areas[k].x1);
            CHECK(moved.areas[k].x2 == first.areas[k].x2);
            CHECK(moved.areas[k].y1 == first.areas[k].y1 + places.down);
            CHECK(moved.areas[k].y2 == first.areas[k].y2 + places.down);
        }
        for (const ui::TacticalButtonPlace& b : ui::kTacticalButtons) {
            const render::Point at = places.on_canvas({b.hit.x1 + 5, b.hit.y1 + 5});
            CHECK(places.on_panel(at) == render::Point{b.hit.x1 + 5, b.hit.y1 + 5});
        }
        // Clicks on the open options panel.
        const auto screen = human_screen(size);
        const render::ClipRect& button =
            ui::kTacticalButtons[static_cast<std::size_t>(ui::TacticalButton::options)].hit;
        mouse(*screen, Type::mouse_down, places.on_canvas({button.x1 + 5, button.y1 + 5}));
        for (int k = 0; k < 60; ++k) {
            screen->tick();
        }
        REQUIRE(screen->options().is_open());
        const render::Point by = ui::options_shift(size);
        CHECK(by == render::Point{(size.w - 640) / 2, size.h - 480});
        const auto& lamp = ui::kLampZoneY.at(static_cast<std::size_t>(ui::TacticalSwitch::grid));
        const bool on = screen->options().switches[ui::TacticalSwitch::grid];
        mouse(*screen, Type::mouse_down, {ui::kLampZoneX1 + 10 + by.x, lamp[0] + 3 + by.y});
        CHECK(screen->options().switches[ui::TacticalSwitch::grid] != on);
        mouse(*screen, Type::mouse_down, {ui::kOptionsInfoAt.x + 5 + by.x, ui::kOptionsInfoAt.y + 5 + by.y});
        CHECK_FALSE(screen->options().is_open());
    }
}

TEST_CASE("tall battle: the tiles in the panel are those of 480 rows, moved down", "[ui][tactical][tall]") {
    constexpr std::int32_t kDown = 120;
    const auto plan = ui::battle_tiles_for(1280, ComfortFeatures{});
    const ui::BattleOpenTabs tabs;
    REQUIRE_FALSE(plan.tiles.empty());
    ui::ScreenHelp low, tall;
    ui::add_battle_tiles_help(low, plan, tabs, {1, 2, 3}, {4, 5});
    ui::add_battle_tiles_help(tall, plan, tabs, {1, 2, 3}, {4, 5}, kDown);
    REQUIRE(low.areas.size() == tall.areas.size());
    for (std::size_t k = 0; k < low.areas.size(); ++k) {
        CHECK(tall.areas[k].record == low.areas[k].record);
        CHECK(tall.areas[k].x1 == low.areas[k].x1);
        CHECK(tall.areas[k].y1 == low.areas[k].y1 + kDown);
        CHECK(tall.areas[k].y2 == low.areas[k].y2 + kDown);
    }
    // Emptying the weapons touches the same pixels of the panel.
    ui::Surface a, b;
    a.set_size({1280, 480});
    b.set_size({1280, 480 + kDown});
    a.fill(7);
    b.fill(7);
    ui::clear_battle_weapons(a, plan, tabs);
    ui::clear_battle_weapons(b, plan, tabs);
    for (std::int32_t y = 0; y < 480 + kDown; ++y) {
        const auto row = std::as_const(b).pixels().row(y);
        const bool same = y < kDown ? std::ranges::count(row, std::uint8_t{7}) == 1280
                                    : std::ranges::equal(row, std::as_const(a).pixels().row(y - kDown));
        CHECK(same);
    }
}

TEST_CASE("tall battle: a set-up without a battle stands in the middle", "[ui][tactical][tall]") {
    ui::TacticalSetup setup;
    setup.view_x = 24;
    setup.view_y = 25;
    for (const render::Size size : kSizes) {
        CAPTURE(size.w, size.h);
        ui::TacticalScreen screen(setup, std::make_shared<ui::TacticalArt>());
        screen.set_canvas(size);
        const std::int32_t rows = 18 + (size.h - 480) / 20;
        CHECK(screen.setup().view_y == std::clamp(25 - (rows - 18) / 2, 0, sim::kTacticalGridH - rows));
        screen.set_canvas(ui::kScreenSize);
        CHECK(screen.setup().view_y == 25);
    }
}

TEST_CASE("tall battle: a larger canvas than the field leaves the screen at its limit", "[ui][tactical][tall]") {
    const auto screen = human_screen({1280, 2000});
    CHECK(screen->canvas_height() == ui::kTacticalLargestCanvas.h);
    CHECK(screen->setup().view_y == 0);
    CHECK(ui::tactical_map_height(screen->canvas_height()) <= sim::kTacticalGridH * kCell);
}

// The rules never see the size of the window.
TEST_CASE("tall battle: the same orders give the same battle at every size", "[ui][tactical][tall]") {
    using Order = sim::TacticalOrder;
    const std::array<render::Size, 5> sizes{{{640, 480}, {640, 600}, {960, 540}, {1280, 480}, {1280, 720}}};
    int orders = 0;
    for (std::size_t number = 0; number < std::min<std::size_t>(std::size(sim::tactical_cases::kBattles), 8);
         ++number) {
        CAPTURE(number);
        std::vector<std::unique_ptr<ui::TacticalScreen>> screens;
        for (const render::Size size : sizes) {
            screens.push_back(human_screen(size, nullptr, number, true));
        }
        std::mt19937 random(static_cast<unsigned>(number) + 7);
        const auto pick = [&random](int n) { return static_cast<int>(random() % static_cast<unsigned>(n)); };
        for (int k = 0; k < 40 && screens.front()->waiting(); ++k) {
            const sim::TacticalState& s = screens.front()->run()->state;
            Order order{Order::Kind::done};
            switch (pick(5)) {
                case 0: {  // to a cell the ship can reach
                    const int from = pick(static_cast<int>(s.grid.size()));
                    for (int n = 0; n < static_cast<int>(s.grid.size()); ++n) {
                        const int at = (from + n) % static_cast<int>(s.grid.size());
                        if (s.grid[static_cast<std::size_t>(at)] == sim::kGridLegal) {
                            order = {Order::Kind::move, at / sim::kTacticalGridH, at % sim::kTacticalGridH};
                            break;
                        }
                    }
                    break;
                }
                case 1:
                case 2:
                    order = {Order::Kind::fire_ship, pick(s.combat.count)};
                    break;
                case 3:
                    order = {Order::Kind::look, pick(sim::kTacticalGridW), pick(sim::kTacticalGridH)};
                    break;
                default:
                    break;
            }
            ++orders;
            for (const auto& screen : screens) {
                screen->order(order);
                for (int t = 0; t < 40000 && !screen->waiting() && !(screen->ended() && !screen->animating()); ++t) {
                    if (screen->box_waiting()) {
                        ui::InputEvent e;
                        e.type = Type::key_down;
                        e.key = ui::Key::escape;
                        screen->handle(e);
                    }
                    screen->tick();
                }
                INFO("order " << k << " on " << screen->canvas_width() << "x" << screen->canvas_height());
                REQUIRE(sim::compare_tactical_states(screen->run()->state, s).empty());
                REQUIRE(screen->ended() == screens.front()->ended());
            }
        }
    }
    CHECK(orders > 50);
}
