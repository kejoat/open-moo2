// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// A battle by hand without a mouse (#2052, docs/design/play-without-mouse.md "The battle"), on invented battles: the
// light on the field, the places of the panel, what a key may not do, and that keys give the orders of the mouse.
#include "openmoo2/ui/battle_light.hpp"

#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "../sim/tactical_cases.inc"
#include "key_walk.hpp"
#include "openmoo2/core/comfort_features.hpp"
#include "openmoo2/sim/tactical_moves.hpp"
#include "openmoo2/ui/message_box.hpp"
#include "openmoo2/ui/screen_stack.hpp"
#include "openmoo2/ui/tactical_panel.hpp"
#include "openmoo2/ui/tactical_screen.hpp"
#include "openmoo2/ui/wide_tactical.hpp"
#include "wait_battle.hpp"

using namespace openmoo2;
namespace sf = sim::sf;
using Order = sim::TacticalOrder::Kind;
using What = ui::BattleAim::What;
using ui::Key;

namespace {

// An invented battle of a person against the computer in a stack of screens.
struct Fight {
    ui::ScreenStack stack;
    ui::TacticalScreen* screen = nullptr;
    sim::TacticalState* state = nullptr;
    std::shared_ptr<sim::TacticalMoves> moves = std::make_shared<sim::TacticalMoves>();
    ComfortFeatures comforts{};
    int scanned = -1;

    explicit Fight(render::Size canvas = {640, 480}, bool classic = false, bool animations = true) {
        const auto file = sim::parse_tactical_state(sim::tactical_cases::kBattles[0].state);
        REQUIRE(file.has_value());
        auto run = std::make_unique<ui::TacticalRun>();
        run->state = file->state;
        run->pictures = file->pictures;
        run->combat = &test::wait_battle_rules().combat;
        run->rules = &test::wait_battle_rules().tactical;
        run->animations = animations;
        run->in_turn = true;
        run->close_after = 1'000'000;  // the end of the battle stays to be looked at
        run->moves = moves;
        run->comforts = classic ? nullptr : &comforts;
        run->scan = [this](const sim::TacticalState&, int ship) {
            scanned = ship;
            return ui::Transition::stay();
        };
        auto panel = std::make_shared<ui::TacticalPanelArt>();
        panel->confirm = std::make_shared<ui::ConfirmBoxArt>();
        panel->notice = std::make_shared<ui::NoticeBoxArt>();
        run->panel = std::move(panel);
        state = &run->state;
        sim::CombatState& c = state->combat;
        for (int p = 0; p < c.players.count(); ++p) {
            c.players.w8(p, sim::pf::control, p == c.attacker_player ? 0x64 : 1);
        }
        state->auto_attacker = state->auto_defender = 0;
        state->effects = animations ? 1 : 0;
        for (int i = 1; i < c.count; ++i) {  // every ship can fly, has a beam all round and a rack of missiles
            c.ships.w8(i, sf::stasis_by, 0xFF);
            c.ships.w8(i, sf::black_hole_by, 0xFF);
            c.ships.w8(i, sf::drive, 2);
            c.ships.w8(i, sf::base_speed, 14);
            c.ships.w16(i, sf::drive_hp, 100);
            c.ships.w16(i, sf::drive_max, 100);
            for (const auto& [slot, weapon, ammo] : {std::array{0, 3, 255}, std::array{1, 14, 5}}) {
                c.ships.w16(i, sf::weapon(slot, sf::w_id), weapon);
                c.ships.w8(i, sf::weapon(slot, sf::w_count), 12);
                c.ships.w8(i, sf::weapon(slot, sf::w_arc), 0xF);
                c.ships.w16(i, sf::weapon(slot, sf::w_mods), 0);
                c.ships.w16(i, sf::weapon(slot, sf::w_ammo), ammo);
                c.ships.w8(i, sf::weapon(slot, sf::w_state), 1);
                c.ships.w8(i, sf::weapon(slot, sf::w_shots), 12);
                c.ships.w16(i, sf::weapon_hp + 2 * slot, 10);
                c.ships.w16(i, sf::weapon_unit_hp + 2 * slot, 5);
            }
        }
        auto setup = ui::tactical_setup_from_state(run->state, ui::tactical_human_side(run->state));
        auto owned =
            std::make_unique<ui::TacticalScreen>(std::move(setup), std::make_shared<ui::TacticalArt>(), std::move(run));
        screen = owned.get();
        stack.set_original_keys([classic] { return classic; });
        stack.set_system_pointer(!classic);
        stack.set_fade_speed(0);
        stack.set_canvas(canvas);
        stack.push(std::move(owned));
        until_waiting();
        REQUIRE(screen->waiting());
    }
    void wait(int ticks) {
        for (int k = 0; k < ticks; ++k) {
            stack.tick();
        }
    }
    void until_waiting() {
        for (int k = 0; k < 20000 && !screen->waiting() && !screen->ended(); ++k) {
            stack.tick();
            if (screen->box_waiting()) {
                wait(ui::kMarkRestTicks + 1);
                press(Key::escape);
            }
        }
    }
    void press(Key k, bool shift = false, char letter = '\0') {
        ui::InputEvent e;
        e.key = k;
        e.shift = shift;
        e.character = letter;
        stack.handle(e);
    }
    void letter(char c) { press(Key::character, false, c); }
    // Enter of somebody who has looked.
    void enter() {
        wait(ui::kMarkRestTicks + 1);
        press(Key::enter);
    }
    void mouse(ui::InputEvent::Type type, render::Point at, ui::MouseButton button = ui::MouseButton::left) {
        ui::InputEvent e;
        e.type = type;
        e.pos = at;
        e.button = button;
        stack.handle(e);
    }
    void click(render::Point at, ui::MouseButton button = ui::MouseButton::left) {
        mouse(ui::InputEvent::Type::mouse_move, at);
        mouse(ui::InputEvent::Type::mouse_down, at, button);
        mouse(ui::InputEvent::Type::mouse_up, at, button);
    }
    [[nodiscard]] int ship() const { return state->current; }
    [[nodiscard]] int foe() const {
        for (int i = 1; i < state->combat.count; ++i) {
            if (state->combat.ships.u8(i, sf::removed) == 0 &&
                state->combat.ships.u8(i, sf::owner) != state->combat.ships.u8(ship(), sf::owner)) {
                return i;
            }
        }
        return -1;
    }
    // The orders that are more than looking about.
    [[nodiscard]] std::vector<std::string> orders() const {
        std::vector<std::string> out;
        for (const sim::TacticalMove& m : moves->list) {
            if (m.kind == sim::TacticalMove::Kind::order && m.order.kind != Order::look &&
                m.order.kind != Order::scroll) {
                for (std::uint32_t n = 0; n < m.times; ++n) {
                    out.push_back(sim::format_tactical_order(m.order));
                }
            }
        }
        return out;
    }
    [[nodiscard]] render::Point cell() const { return screen->light().cell; }
    // Tab until the mark is in an area.
    void to_area(std::size_t area) {
        for (int k = 0; k < 4; ++k) {
            stack.tick();
            if (stack.marked_place() && screen->mark_fields().area_of(screen->marked().value_or(0)) == area) {
                return;
            }
            press(Key::tab);
        }
        FAIL("the mark does not come to area " << area);
    }
};

render::Point middle(const render::Rect& r) {
    return {r.x + r.w / 2, r.y + r.h / 2};
}

}  // namespace

TEST_CASE("battle light: it begins on the ship that has its turn, and the first key only shows it",
          "[ui][tactical][mark]") {
    Fight f;
    CHECK_FALSE(f.stack.marked_place());
    const render::Point home = ui::battle_light_on(*f.state, f.ship()).cell;
    f.press(Key::right);
    REQUIRE(f.stack.marked_place());
    CHECK(f.cell() == home);
    CHECK(f.screen->light_aim().what == What::own);
    CHECK(f.screen->light_words().find("your ship") == 0);
    f.enter();  // an Enter too many
    CHECK(f.orders().empty());
    f.press(Key::right);
    CHECK(f.cell() == render::Point{home.x + 1, home.y});
    f.press(Key::down);
    f.press(Key::left);
    f.press(Key::up);
    CHECK(f.cell() == home);
    f.press(Key::page_down);
    CHECK(f.screen->light_aim().what == What::ship);
    CHECK(f.screen->light_aim().index == f.foe());
    f.press(Key::home);
    CHECK(f.cell() == home);
    CHECK(f.orders().empty());
}

TEST_CASE("battle light: Enter flies to the lit cell, and the words say what it costs", "[ui][tactical][mark]") {
    Fight f;
    const int ship = f.ship();
    f.press(Key::right);
    const bool left = f.state->combat.ships.u8(ship, sf::grid_x) > sim::kTacticalGridW / 2;
    for (int k = 0; k < 3; ++k) {  // as far as it comes, three cells at most
        f.press(left ? Key::left : Key::right);
        if (f.screen->light_aim().what != What::move) {
            f.press(left ? Key::right : Key::left);
            break;
        }
    }
    const ui::BattleAim aim = f.screen->light_aim();
    REQUIRE(aim.what == What::move);
    CHECK(f.screen->light_words().find("fly here: ") == 0);
    CHECK(f.stack.marked_place()->w == ui::battle_ship_cells(*f.state, ship).w * ui::kTacticalCell);
    f.enter();
    REQUIRE(f.orders() ==
            std::vector<std::string>{"move " + std::to_string(aim.to.x) + " " + std::to_string(aim.to.y)});
    // While it flies there is no light, and no key does anything.
    if (f.screen->animating()) {
        CHECK_FALSE(f.stack.marked_place());
        f.press(Key::enter);
        f.press(Key::right);
        f.press(Key::page_down);
        f.letter('d');
        f.letter('t');
        CHECK(f.orders().size() == 1);
    }
    f.until_waiting();
    CHECK(f.state->combat.ships.u8(ship, sf::grid_x) == aim.to.x);
    CHECK(f.state->combat.ships.u8(ship, sf::grid_y) == aim.to.y);
    f.stack.tick();
    CHECK(f.stack.marked_place());
}

TEST_CASE("battle light: what costs something happens once, however quickly a key comes again",
          "[ui][tactical][mark]") {
    const bool animations = GENERATE(true, false);
    CAPTURE(animations);
    SECTION("Enter at an enemy") {
        Fight f({640, 480}, false, animations);
        f.press(Key::page_down);
        f.wait(ui::kMarkRestTicks + 1);
        for (int k = 0; k < 5; ++k) {
            f.press(Key::enter);
            f.wait(2);
        }
        CHECK(f.orders().size() == 1);
    }
    SECTION("D for this ship is none for the next") {
        Fight f({640, 480}, false, animations);
        f.wait(ui::kMarkRestTicks + 1);
        for (const char c : {'d', 'd', 't', 'w', 'a', 'z', 'r'}) {
            f.letter(c);
        }
        CHECK(f.orders() == std::vector<std::string>{"done"});
        CHECK(f.stack.top() == f.screen);
        f.until_waiting();
        f.wait(ui::kMarkRestTicks + 1);
        f.letter('d');
        CHECK(f.orders().size() == 2);
    }
    SECTION("DONE by Enter leads back to the field") {
        Fight f({640, 480}, false, animations);
        f.to_area(2);
        CHECK(f.stack.marked_place()->contains(
            middle(f.screen->mark_fields().places.at(f.screen->mark_fields().areas.at(2).first))));
        f.press(Key::down);
        f.press(Key::down);  // SCAN, RETREAT, DONE
        f.enter();
        REQUIRE(f.orders() == std::vector<std::string>{"done"});
        for (int k = 0; k < 200; ++k) {  // hammering: the light stands on the next ship, where Enter does nothing
            f.press(Key::enter);
            f.stack.tick();
        }
        CHECK(f.orders().size() == 1);
    }
}

TEST_CASE("battle light: a held arrow goes on, faster and faster, and ends with everything else",
          "[ui][tactical][mark]") {
    Fight f({1280, 720});
    f.press(Key::down);
    f.press(Key::home);
    const render::Point home = f.cell();
    const Key to = home.x < sim::kTacticalGridW / 2 ? Key::right : Key::left;
    const auto gone = [&] { return std::abs(f.cell().x - home.x); };
    ui::InputEvent arrow;
    arrow.key = to;
    const auto hold = [&] {
        f.stack.handle(arrow);
        f.stack.hold_key(arrow);
    };
    hold();
    CHECK(gone() == 1);
    f.wait(20);
    CHECK(gone() == 1);  // a short press is one step
    f.wait(30);
    const int slow = gone();
    CHECK(slow > 2);
    f.wait(30);
    CHECK(gone() - slow > slow);
    f.stack.let_go();
    int stood = gone();
    f.wait(60);
    CHECK(gone() == stood);
    f.press(Key::home);
    hold();
    f.wait(30);
    f.press(Key::home);  // another key ends it
    f.wait(60);
    CHECK(f.cell() == home);
    hold();
    f.stack.forget_press();  // so does the window that loses the focus
    f.wait(60);
    CHECK(gone() == 1);
    hold();
    f.enter();  // and an order: nothing walks on when the ship has flown
    f.until_waiting();
    stood = f.cell().x;
    f.wait(60);
    CHECK(f.cell().x == stood);
    // A key that no window has got is not held either.
    f.stack.hold_key(arrow);
    f.wait(60);
    CHECK(f.cell().x == stood);
    // At the edge of the field it stops.
    f.press(Key::home);
    hold();
    f.wait(600);
    CHECK((f.cell().x == 0 || f.cell().x == sim::kTacticalGridW - 1));
    CHECK(f.stack.marked_place());
}

TEST_CASE("battle light: it is always in sight, in every window", "[ui][tactical][mark][wide]") {
    const auto canvas = GENERATE(render::Size{640, 480}, render::Size{854, 480}, render::Size{1280, 720},
                                 render::Size{640, 900}, render::Size{2560, 1440});
    CAPTURE(canvas.w, canvas.h);
    Fight f(canvas);
    f.press(Key::right);
    const auto seen = [&] {
        const auto place = f.stack.marked_place();
        REQUIRE(place);
        CHECK(render::Rect{0, 0, canvas.w, ui::tactical_map_height(canvas.h)}.contains(middle(*place)));
        CHECK(place->w > 1);
    };
    for (const Key k : {Key::left, Key::up, Key::right, Key::down}) {
        for (int n = 0; n < 90; ++n) {
            f.press(k);
            seen();
        }
    }
    CHECK(f.cell() == render::Point{sim::kTacticalGridW - 1, sim::kTacticalGridH - 1});
    f.press(Key::page_down);
    seen();
    f.press(Key::home);
    seen();
    CHECK(f.screen->light_aim().what == What::own);
    for (int n = 0; n < 60; ++n) {  // the map alone: the light comes along at its edge
        f.press(Key::right, true);
        f.press(Key::down, true);
        f.stack.tick();
        seen();
    }
    CHECK(f.orders().empty());
}

TEST_CASE("battle light: it never stands on something that is gone", "[ui][tactical][mark]") {
    Fight f;
    f.press(Key::page_down);
    f.press(Key::page_down);
    const int foe = f.screen->light_aim().index;
    REQUIRE(f.screen->light_aim().what == What::ship);
    f.state->combat.ships.w8(foe, sf::removed, 1);
    f.screen->order({Order::look, f.cell().x, f.cell().y});
    f.stack.tick();
    CHECK(f.screen->light_aim().what == What::own);
    f.press(Key::enter);  // at once: it was meant for the ship that is gone
    f.wait(ui::kMarkRestTicks + 1);
    f.press(Key::enter);
    CHECK(f.orders().empty());
}

TEST_CASE("battle light: a hidden ship is not told of", "[ui][tactical][mark]") {
    Fight f;
    f.press(Key::right);
    const int foe = f.foe();
    f.state->combat.ships.w8(foe, sf::cloak_state, 4);
    for (const bool hide : {false, true}) {
        f.comforts.battle_hide_cloaked = hide;
        f.press(Key::home);
        for (int k = 0; k < 6; ++k) {
            f.press(Key::page_down);
            CHECK_FALSE((hide && f.screen->light_aim().index == foe));
        }
    }
    const ui::BattleHidden hidden = [foe](int ship) { return ship == foe; };
    const ui::BattleLight on = ui::battle_light_on(*f.state, foe);
    CHECK_FALSE(ui::battle_light_holds(*f.state, on, hidden));
    CHECK(ui::battle_aim(*f.state, {on.cell}, hidden).what == What::nothing);
}

TEST_CASE("battle light: missiles are targets when a weapon reaches them", "[ui][tactical][mark]") {
    Fight f;
    sim::RecordTable& stacks = f.state->combat.stacks;
    const auto at = [&](int stack, render::Point cell, int owner) {
        stacks.w16(stack, sim::mf::weapon, 1);
        stacks.w16(stack, sim::mf::owner, owner);
        stacks.w16(stack, sim::mf::count, 1);
        stacks.w16(stack, sim::mf::x, cell.x * ui::kTacticalCell + 3);
        stacks.w16(stack, sim::mf::y, cell.y * ui::kTacticalCell + 3);
    };
    const int own = f.state->combat.ships.u8(f.ship(), sf::owner);
    const int other = f.state->combat.ships.u8(f.foe(), sf::owner);
    const render::Point home = ui::battle_light_on(*f.state, f.ship()).cell;
    const int way = home.x < sim::kTacticalGridW / 2 ? 1 : -1;
    at(7, {home.x + way * 3, home.y}, own);  // the player's own are no target and take no cell away
    at(8, {home.x + way * 5, home.y}, other);
    f.press(Key::right);
    f.press(Key::home);
    const Key to = way > 0 ? Key::right : Key::left;
    for (int k = 0; k < 3; ++k) {
        f.press(to);
    }
    CHECK(f.screen->light_aim().what != What::stack);
    f.press(to);
    f.press(to);
    const auto& rules = test::wait_battle_rules().combat;
    sim::TacticalState copy = *f.state;
    const sim::TacticalBattle asked(copy, rules, test::wait_battle_rules().tactical, {}, {});
    const bool reached = ui::battle_weapons_reach(asked, copy, rules, 8, true) > 0;
    REQUIRE(reached);
    CHECK(f.screen->light_aim().what == What::stack);
    const auto enemies = ui::battle_light_enemies(asked, copy, rules, {});
    REQUIRE_FALSE(enemies.empty());
    CHECK(enemies.back().stack == 8);
    CHECK(std::ranges::none_of(enemies, [](const ui::BattleLight& l) { return l.stack == 7; }));
    CHECK(enemies.front().ship >= 0);
    f.press(to);  // on from there
    CHECK(f.cell() == render::Point{home.x + way * 6, home.y});
}

TEST_CASE("battle light: SCAN and BOARD take it to the ships, Escape ends both", "[ui][tactical][mark]") {
    Fight f;
    f.press(Key::right);
    f.wait(ui::kMarkRestTicks + 1);
    f.letter('s');
    REQUIRE(f.state->scan == 1);
    CHECK(f.screen->light_aim().what == What::ship);
    CHECK(f.screen->light_aim().index == f.foe());
    CHECK(f.screen->light_words() == "scan this ship");
    f.enter();
    CHECK(f.scanned == f.foe());
    f.press(Key::escape);
    CHECK(f.state->scan == 0);
    CHECK(f.stack.top() == f.screen);
    // The same with the button; Tab leads there.
    f.press(Key::home);
    f.to_area(2);
    f.press(Key::down);
    f.press(Key::left);  // SCAN, RETREAT, BOARD
    f.enter();
    REQUIRE(f.state->boarding == 1);
    f.stack.tick();
    CHECK(f.screen->light_aim().index == f.foe());
    f.press(Key::enter);  // still meant for the button
    CHECK(f.orders().size() == 3);
    f.press(Key::escape);
    CHECK(f.state->boarding == 0);
    CHECK(f.orders() == std::vector<std::string>{"scan-mode", "scan-mode", "board-mode", "board-mode"});
}

TEST_CASE("battle light: weapons that are switched off are named, one and many", "[ui][tactical][mark]") {
    Fight f;
    sim::RecordTable& ships = f.state->combat.ships;
    const int ship = f.ship();
    f.press(Key::right);
    f.press(Key::page_down);
    REQUIRE(f.screen->light_words().find("fire: ") == 0);
    const auto set = [&](int slot, int state) { ships.w8(ship, sf::weapon(slot, sf::w_state), state); };
    for (int k = 0; k < 8; ++k) {
        set(k, 0xFF);
    }
    CHECK(f.screen->light_words() == "weapons switched off");
    ships.w16(ship, sf::weapon(1, sf::w_id), 0);  // only the beam is left
    CHECK(f.screen->light_words() == "weapon switched off");
    set(0, 0xFE);  // off against missiles and fighters, too
    CHECK(f.screen->light_words() == "weapon switched off");
    set(0, 0);  // only held, it comes back by itself
    CHECK(f.screen->light_words() == "held for one volley");
    set(0, 1);
    CHECK(f.screen->light_words().find("fire: 1 weapon reaches") == 0);
    ships.w8(ship, sf::weapon(0, sf::w_shots), 0);  // on, but empty
    CHECK(f.screen->light_words() == "no shot left");
}

TEST_CASE("battle light: BOARD counts one marine as one", "[ui][tactical][mark]") {
    Fight f;
    sim::RecordTable& ships = f.state->combat.ships;
    const int ship = f.ship();
    const int foe = f.foe();
    // A transporter reaches the enemy two cells away, which has no shields.
    constexpr int kTransporter = 0x23;
    for (int k = 0; k < 5; ++k) {
        ships.w8(ship, sf::specials + k, 0);
        ships.w8(foe, sf::specials + k, 0);
    }
    ships.w8(ship, sf::specials + kTransporter / 8, 1 << (kTransporter % 8));
    for (int k = 0; k < 4; ++k) {
        ships.w16(foe, sf::shield_facing + 2 * k, 0);
    }
    const int x = ships.u8(ship, sf::grid_x);
    ships.w8(foe, sf::grid_x, x < sim::kTacticalGridW / 2 ? x + 2 : x - 2);
    ships.w8(foe, sf::grid_y, ships.u8(ship, sf::grid_y));
    ships.w8(ship, sf::marines, 1);
    f.press(Key::right);
    f.screen->order({Order::board_mode});
    REQUIRE(f.state->boarding == 1);
    f.press(Key::home);
    f.press(Key::page_down);
    REQUIRE(f.screen->light_aim().what == What::ship);
    REQUIRE(f.screen->light_aim().index == foe);
    // Half of the marines, rounded up.
    for (const auto& [marines, words] :
         {std::pair{1, "board: 1 marine"}, std::pair{2, "board: 1 marine"}, std::pair{3, "board: up to 2 marines"}}) {
        ships.w8(ship, sf::marines, marines);
        CHECK(f.screen->light_words() == words);
    }
}

TEST_CASE("battle light: RETREAT by a key asks first and begins on NO, by the mouse it does not ask",
          "[ui][tactical][mark]") {
    const auto speed = [](Fight& f) {  // whoever has no speed may not go
        f.state->combat.ships.w8(f.ship(), sf::drive, 1);
        f.state->combat.ships.w16(f.ship(), sf::speed, 10);
    };
    {
        Fight f;
        speed(f);
        f.wait(ui::kMarkRestTicks + 1);
        f.letter('r');
        REQUIRE(f.stack.top()->name() == "confirm-box");
        CHECK(f.orders().empty());
        for (int k = 0; k < 4; ++k) {  // Enter alone never agrees
            if (f.stack.top() != f.screen) {
                f.enter();
            }
        }
        CHECK(f.stack.top() == f.screen);
        CHECK(f.orders().empty());
        f.wait(ui::kMarkRestTicks + 1);
        f.letter('r');
        f.letter('r');  // a second one is no answer
        CHECK(f.orders().empty());
        f.letter('y');
        CHECK(f.orders() == std::vector<std::string>{"retreat"});
    }
    {
        Fight f;
        speed(f);
        const render::ClipRect& r = ui::kTacticalButtons[static_cast<std::size_t>(ui::TacticalButton::retreat)].hit;
        f.click({(r.x1 + r.x2) / 2, (r.y1 + r.y2) / 2});
        CHECK(f.stack.top() == f.screen);
        CHECK(f.orders() == std::vector<std::string>{"retreat"});
    }
}

TEST_CASE("battle light: Shift + Enter turns the ship towards it, and never towards itself", "[ui][tactical][mark]") {
    Fight f;
    f.press(Key::right);
    f.press(Key::home);
    f.press(Key::enter, true);
    CHECK(f.orders().empty());
    f.press(Key::up);
    f.press(Key::up);
    f.press(Key::up);
    const render::Point cell = f.cell();
    f.press(Key::enter, true);
    CHECK(f.orders() == std::vector<std::string>{"turn " + std::to_string(cell.x) + " " + std::to_string(cell.y)});
}

TEST_CASE("battle light: every place of the panel can be reached and pressed", "[ui][tactical][mark][wide]") {
    const auto canvas = GENERATE(render::Size{640, 480}, render::Size{1280, 720}, render::Size{1920, 1080});
    CAPTURE(canvas.w, canvas.h);
    Fight f(canvas);
    f.comforts.battle_tiles = true;
    f.press(Key::right);
    const ui::MarkFields fields = f.screen->mark_fields();
    REQUIRE(fields.areas.size() == 3);
    CHECK(fields.names.size() == fields.places.size());
    CHECK(test::arrows_reach_areas(fields));
    const auto names = std::vector<std::int64_t>(fields.names);
    for (std::size_t k = 0; k < names.size(); ++k) {
        CHECK(std::ranges::count(names, names[k]) == 1);
    }
    // A weapon goes from on to held to off, and the light stays.
    f.to_area(1);
    const int before = f.state->combat.ships.i8(f.ship(), sf::weapon(0, sf::w_state));
    f.enter();
    CHECK(f.orders() == std::vector<std::string>{"weapon 0"});
    CHECK(f.state->combat.ships.i8(f.ship(), sf::weapon(0, sf::w_state)) != before);
    f.press(Key::enter);  // a step, so at once
    CHECK(f.orders().size() == 2);
    CHECK(f.screen->mark_fields().area_of(f.screen->marked().value_or(0)) == 1);
}

TEST_CASE("battle light: a pointer that rests at the window's edge does not scroll while the keys play",
          "[ui][tactical][mark]") {
    Fight f;
    f.mouse(ui::InputEvent::Type::mouse_move, {639, 200});
    f.press(Key::right);
    const int view = f.state->view_x;
    f.wait(200);
    CHECK(f.state->view_x == view);
    f.wait(ui::kMarkRestTicks);
    f.letter('d');
    f.until_waiting();
    const int next = f.state->view_x;
    f.wait(200);
    CHECK(f.state->view_x == next);
    f.mouse(ui::InputEvent::Type::mouse_move, {300, 200});  // the hand comes back
    CHECK_FALSE(f.stack.marked_place());
}

// Two battles from the same start, one with keys and one with the mouse on the same cells: the same orders, and at the
// end the same ships, missiles and random numbers.
TEST_CASE("battle light: a battle by keys gives the orders of the mouse and ends the same", "[ui][tactical][mark]") {
    Fight keys;
    Fight mouse;
    keys.press(Key::right);
    const auto shown_in = [](Fight& f, render::Point cell) {  // the pixel of a cell's middle, after a look there
        f.screen->order({Order::look, cell.x, cell.y});
        return render::Point{(cell.x - f.screen->setup().view_x) * ui::kTacticalCell + ui::kTacticalCell / 2,
                             (cell.y - f.screen->setup().view_y) * ui::kTacticalCell + ui::kTacticalCell / 2};
    };
    // Both do what the light is on now.
    const auto both = [&] {
        const ui::BattleAim aim = keys.screen->light_aim();
        const render::Point cell = keys.cell();
        const std::int32_t size = ui::battle_ship_cells(*keys.state, keys.ship()).w;
        keys.enter();
        render::Point at = shown_in(mouse, cell);
        if (aim.what == What::move && size == 2) {
            at = {at.x - 5, at.y - 5};  // the middle of four cells: any place near it holds the ship over them
        }
        mouse.click(at);
        keys.until_waiting();
        mouse.until_waiting();
    };
    int fired = 0;
    for (int n = 0; n < 60 && !keys.screen->ended() && !mouse.screen->ended(); ++n) {
        REQUIRE(keys.screen->waiting());
        REQUIRE(mouse.screen->waiting());
        REQUIRE(keys.ship() == mouse.ship());
        const int round = keys.state->round, ship = keys.ship();
        keys.stack.tick();
        keys.press(Key::page_down);
        // Towards the enemy, as far as it goes.
        const render::Point foe = keys.cell();
        keys.press(Key::home);
        std::optional<ui::BattleAim> best;
        for (int k = 0; k < 12; ++k) {
            const render::Point c = keys.cell();
            if (std::abs(foe.x - c.x) <= 4) {
                break;
            }
            keys.press(foe.x > c.x ? Key::right : Key::left);
            if (keys.screen->light_aim().what != What::move) {
                keys.press(foe.x > c.x ? Key::left : Key::right);
                break;
            }
            best = keys.screen->light_aim();
        }
        if (best) {
            both();
        }
        if (!keys.screen->ended() && keys.ship() == ship && keys.state->round == round) {
            keys.stack.tick();
            keys.press(Key::page_down);
            if (keys.screen->light_aim().what == What::ship) {
                fired += keys.screen->light_words().find("fire") == 0 ? 1 : 0;
                both();
            }
        }
        if (keys.screen->waiting() && keys.ship() == ship && keys.state->round == round) {
            for (Fight* f : {&keys, &mouse}) {
                f->wait(ui::kMarkRestTicks + 1);
                f->letter('d');
                f->until_waiting();
            }
        }
        REQUIRE(keys.orders() == mouse.orders());
        REQUIRE(std::ranges::equal(keys.state->combat.ships.bytes(), mouse.state->combat.ships.bytes()));
        REQUIRE(std::ranges::equal(keys.state->combat.stacks.bytes(), mouse.state->combat.stacks.bytes()));
    }
    CHECK(fired > 0);
    CHECK(keys.orders().size() > 4);
    CHECK(keys.screen->ended());
    CHECK(mouse.screen->ended());
}

TEST_CASE("battle light: Classic has none of it", "[ui][tactical][mark][classic]") {
    Fight f({640, 480}, true);
    const std::string before = sim::format_tactical_state(*f.state);
    const std::size_t moves = f.moves->list.size();
    for (const Key k : {Key::right, Key::down, Key::tab, Key::page_down, Key::page_up, Key::home, Key::end}) {
        for (const bool shift : {false, true}) {
            f.press(k, shift);
            f.wait(3);
            CHECK_FALSE(f.stack.marked_place());
        }
    }
    ui::InputEvent arrow;
    arrow.key = Key::right;
    f.stack.handle(arrow);
    f.stack.hold_key(arrow);
    f.wait(100);
    CHECK(sim::format_tactical_state(*f.state) == before);
    CHECK(f.moves->list.size() == moves);
    // Its letters as ever: twice is twice, and RETREAT asks nothing.
    f.letter('s');
    f.letter('s');
    CHECK(f.orders() == std::vector<std::string>{"scan-mode", "scan-mode"});
    f.state->combat.ships.w8(f.ship(), sf::drive, 1);
    f.state->combat.ships.w16(f.ship(), sf::speed, 10);
    f.letter('r');
    CHECK(f.stack.top() == f.screen);
    CHECK(f.orders().back() == "retreat");
}

TEST_CASE("boarding box: left and right are the number, RAID and CAPTURE need the way there", "[ui][tactical][mark]") {
    std::optional<std::pair<bool, int>> answer;
    const auto open = [&answer] {
        answer.reset();
        return std::make_unique<ui::TacticalBoardScreen>(
            std::make_shared<ui::TacticalPanelArt>(), 9,
            [&answer](bool capture, int marines) { answer = {capture, marines}; });
    };
    const auto number = [](test::KeyWalk& w) {
        return dynamic_cast<ui::TacticalBoardScreen&>(*w.stack.top()).marines();
    };
    test::KeyWalk w(
        std::make_unique<ui::TacticalBoardScreen>(std::make_shared<ui::TacticalPanelArt>(), 1, [](bool, int) {}));
    w.stack.push(open());
    w.press({Key::left});  // the first one counts, as before there was a mark
    CHECK(number(w) == 8);
    w.press({Key::left, Key::left, Key::right});
    CHECK(number(w) == 7);
    w.press({Key::enter, Key::enter, Key::enter});  // beside the number Enter sends nobody
    CHECK(number(w) == 9);
    CHECK_FALSE(answer);
    w.press({Key::down});
    w.press({Key::left, Key::right, Key::enter});
    REQUIRE(answer);
    CHECK(*answer == std::pair{true, 9});
    w.stack.push(open());
    w.press({Key::left, Key::down, Key::enter});
    REQUIRE(answer);
    CHECK(*answer == std::pair{false, 8});
}

// The first press at a light that is out of the picture only brings the view there, whatever has moved it.
TEST_CASE("battle light: nothing is done at a place out of the picture", "[ui][tactical][mark][wide]") {
    const auto in_picture = [](const Fight& f) {
        const render::Point cell = f.cell();
        const std::int32_t rows = ui::tactical_map_height(f.screen->canvas_height());
        const render::Point at{(cell.x - f.screen->setup().view_x) * ui::kTacticalCell + ui::kTacticalCell / 2,
                               (cell.y - f.screen->setup().view_y) * ui::kTacticalCell + ui::kTacticalCell / 2};
        return render::Rect{0, 0, f.screen->canvas_width(), rows}.contains(at);
    };
    const auto first_and_second = [&in_picture](Fight& f, std::size_t before) {
        const render::Point cell = f.cell();
        f.press(Key::enter);
        CHECK(f.orders().size() == before);
        CHECK(f.cell() == cell);
        CHECK(in_picture(f));
        f.enter();
        CHECK(f.orders().size() == before + 1);
    };
    const auto at_enemy = [](Fight& f) {
        f.press(Key::page_down);
        REQUIRE(f.screen->light_aim().what == What::ship);
        f.wait(ui::kMarkRestTicks + 1);
    };
    SECTION("the pointer at the edge of the picture") {
        int gone = 0;
        for (const render::Point edge : {render::Point{0, 200}, {639, 200}, {300, 0}, {300, 479}}) {
            Fight f;
            at_enemy(f);
            f.mouse(ui::InputEvent::Type::mouse_move, {300, 200});
            f.mouse(ui::InputEvent::Type::mouse_move, edge);
            f.wait(400);
            gone += in_picture(f) ? 0 : 1;
            if (!in_picture(f)) {
                first_and_second(f, 0);
            }
        }
        CHECK(gone > 0);
    }
    SECTION("the small map") {
        int gone = 0;
        for (const render::Point corner : {render::Point{502, 366}, {618, 366}, {502, 463}, {618, 463}}) {
            Fight f;
            at_enemy(f);
            f.click(corner);
            gone += in_picture(f) ? 0 : 1;
            if (!in_picture(f)) {
                first_and_second(f, 0);
            }
        }
        CHECK(gone > 0);
    }
    SECTION("a smaller window") {
        for (const bool tick : {false, true}) {
            Fight f({1620, 1120});
            f.press(Key::right);
            for (int k = 0; k < 90; ++k) {
                f.press(Key::up);
                f.press(Key::left);
            }
            REQUIRE(f.cell() == render::Point{0, 0});
            f.wait(ui::kMarkRestTicks + 1);
            f.stack.set_canvas({640, 480});
            if (tick) {
                f.wait(2);
                CHECK(in_picture(f));
            } else {
                REQUIRE_FALSE(in_picture(f));
                f.press(Key::enter, true);  // it is out of reach for a flight, but the ship can turn towards it
                CHECK(f.orders().empty());
                CHECK(in_picture(f));
                f.wait(ui::kMarkRestTicks + 1);
                f.press(Key::enter, true);
                CHECK(f.orders() == std::vector<std::string>{"turn 0 0"});
            }
        }
    }
    SECTION("a picture that played") {
        Fight f;
        at_enemy(f);
        f.press(Key::enter);
        REQUIRE(f.orders().size() == 1);
        REQUIRE(f.screen->animating());
        f.state->view_x = f.cell().x > sim::kTacticalGridW / 2 ? 0 : ui::kTacticalMaxViewX;
        f.until_waiting();
        f.wait(2);
        CHECK(in_picture(f));
        f.enter();
    }
    SECTION("anything else: the press itself looks") {
        for (const bool turns : {false, true}) {
            Fight f;
            at_enemy(f);
            f.state->view_x = f.cell().x > sim::kTacticalGridW / 2 ? 0 : ui::kTacticalMaxViewX;
            f.press(Key::enter, turns);
            CHECK(f.orders().empty());
            CHECK(in_picture(f));
            f.wait(ui::kMarkRestTicks + 1);
            f.press(Key::enter, turns);
            CHECK(f.orders().size() == 1);
        }
    }
}

TEST_CASE("battle light: the questions of a battle begin on NO, by keys and after a click", "[ui][tactical][mark]") {
    const auto answers_no = [](Fight& f) {
        REQUIRE(f.stack.top()->name() == "confirm-box");
        const std::size_t before = f.orders().size();
        for (int k = 0; k < 4 && f.stack.top() != f.screen; ++k) {
            f.enter();
        }
        CHECK(f.stack.top() == f.screen);
        CHECK(f.orders().size() == before);
    };
    for (const bool keys : {true, false}) {
        CAPTURE(keys);
        {
            Fight f;  // a frozen enemy
            const int foe = f.foe();
            f.press(Key::page_down);
            f.press(Key::page_up);
            f.press(Key::home);
            f.press(Key::page_down);
            const int target = f.screen->light_aim().index;
            REQUIRE(target > 0);
            f.state->combat.ships.w8(target, sf::stasis_by, foe == target ? f.ship() : foe);
            CHECK(f.screen->light_words() == "frozen: release it?");
            if (keys) {
                f.enter();
            } else {
                f.click(middle(*f.stack.marked_place()));
            }
            answers_no(f);
        }
        {
            Fight f;  // SELF DESTRUCT
            f.press(Key::right);
            f.letter('o');
            f.wait(90);
            REQUIRE(f.screen->options().is_open());
            const render::Point button{ui::kOptionsDestructAt.x + 20, ui::kOptionsDestructAt.y + 8};
            f.click(button);
            answers_no(f);
        }
    }
}

TEST_CASE("battle light: a letter counts at once for a ship the player has just chosen", "[ui][tactical][mark]") {
    Fight f;
    const int first = f.ship();
    int other = -1;
    for (int i = 1; i < f.state->combat.count; ++i) {
        const bool own = f.state->combat.ships.u8(i, sf::owner) == f.state->combat.ships.u8(first, sf::owner);
        other = own && i != first ? i : other;
    }
    REQUIRE(other > 0);
    f.screen->order({Order::select, other});
    REQUIRE(f.ship() == other);
    f.letter('d');
    CHECK(f.orders().back() == "done");
    const std::size_t given = f.orders().size();
    f.letter('d');  // the ship that comes then was not chosen
    CHECK(f.orders().size() == given);
}

TEST_CASE("battle light: the words tell what the press does", "[ui][tactical][mark]") {
    Fight f;
    f.press(Key::right);
    sim::RecordTable& ships = f.state->combat.ships;
    ships.w8(f.ship(), sf::hull_class, 1);
    ships.w16(f.ship(), sf::moves_left, 0);
    f.screen->order({Order::look, 40, 30});  // makes the grid of moves again
    f.press(Key::home);
    f.press(Key::up);
    CHECK(f.screen->light_words() == "out of reach");
    f.press(Key::left);  // the top left cell of the ship itself
    CHECK(f.screen->light_aim().what == What::own);
    CHECK(f.screen->light_words().find("your ship") == 0);
    f.enter();
    CHECK(f.orders().empty());
    f.comforts.battle_hide_cloaked = false;
    f.press(Key::page_down);
    ships.w8(f.screen->light_aim().index, sf::cloak_state, 4);
    CHECK(f.screen->light_words() == "cloaked: no shot");
}
