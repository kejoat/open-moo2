// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The Remake's view of a battle goes to the ship whose turn has come when it is not clearly in the picture (#1096), on
// an invented battle: two ships of a person and one of a computer player.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "../sim/tactical_cases.inc"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/core/comfort_features.hpp"
#include "openmoo2/sim/tactical.hpp"
#include "openmoo2/sim/tactical_moves.hpp"
#include "openmoo2/ui/tactical_screen.hpp"

using namespace openmoo2;
namespace sf = sim::sf;
using Kind = sim::TacticalOrder::Kind;

namespace {

// The rule groups of a battle, loaded once.
struct Rules {
    sim::CombatRules combat;
    sim::TacticalRules tactical;
};
const Rules& classic() {
    static const Rules rules = [] {
        const auto file = content::load_rule_set(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules",
                                                 content::kClassicRuleSet);
        REQUIRE(file.has_value());
        const auto c = sim::CombatRules::from_rule_file(*file);
        REQUIRE(c.has_value());
        const auto t = sim::TacticalRules::from_rule_file(*file);
        REQUIRE(t.has_value());
        return Rules{*c, *t};
    }();
    return rules;
}

// A battle that waits for the person's first ship; the other one is next. The view's corner is cell 20, 20.
struct Played {
    ComfortFeatures on;
    std::shared_ptr<sim::TacticalMoves> moves = std::make_shared<sim::TacticalMoves>();
    std::unique_ptr<ui::TacticalScreen> screen;
    sim::TacticalState* state = nullptr;
    int first = -1;
    int other = -1;

    explicit Played(const ComfortFeatures& features, render::Size canvas = ui::kScreenSize) : on(features) {
        const auto file = sim::parse_tactical_state(sim::tactical_cases::kBattles[0].state);
        REQUIRE(file.has_value());
        auto run = std::make_unique<ui::TacticalRun>();
        run->state = file->state;
        run->pictures = file->pictures;
        run->combat = &classic().combat;
        run->rules = &classic().tactical;
        run->comforts = &on;
        run->moves = moves;
        state = &run->state;
        sim::CombatState& c = state->combat;
        c.players.w8(0, sim::pf::control, 0x64);
        c.players.w8(1, sim::pf::control, 1);
        state->auto_attacker = state->auto_defender = 0;
        for (int i = 1; i < c.count; ++i) {  // nobody can shoot
            for (int k = 0; k < 8; ++k) {
                c.ships.w16(i, sf::weapon(k, sf::w_id), 0);
            }
            c.ships.w16(i, sf::leader, -1);
            c.ships.w8(i, sf::stasis_by, 0xFF);
            c.ships.w8(i, sf::black_hole_by, 0xFF);
        }
        auto setup = ui::tactical_setup_from_state(run->state, ui::tactical_human_side(run->state));
        screen =
            std::make_unique<ui::TacticalScreen>(std::move(setup), std::make_shared<ui::TacticalArt>(), std::move(run));
        screen->set_canvas(canvas);
        ticks();
        REQUIRE(screen->waiting());
        first = state->current;
        for (int i = 1; i < c.count; ++i) {
            other = c.ships.u8(i, sf::owner) == 0 && i != first ? i : other;
        }
        REQUIRE(other > 0);
        c.ships.w8(first, sf::grid_x, 36);
        c.ships.w8(first, sf::grid_y, 29);
        state->turn_list.fill(-10);
        state->turn_list[0] = static_cast<std::int16_t>(first);
        state->turn_list[1] = static_cast<std::int16_t>(other);
        state->turn_ptr = 0;
        screen->order({Kind::look, 36, 29});
        REQUIRE(state->view_x == 20);
        REQUIRE(state->view_y == 20);
    }
    // Until a ship waits for the player again.
    void ticks() const {
        for (int k = 0; k < 5000 && !screen->waiting() && !screen->ended(); ++k) {
            screen->tick();
        }
    }
    // DONE while the other ship stands at that cell; then it is its turn.
    void done(int x, int y) const {
        state->combat.ships.w8(other, sf::grid_x, x);
        state->combat.ships.w8(other, sf::grid_y, y);
        screen->order({Kind::done});
        ticks();
        REQUIRE(state->current == other);
    }
    [[nodiscard]] render::Point view() const { return {screen->setup().view_x, screen->setup().view_y}; }
};

// Cells the ship covers in each direction.
int size_of(const Played& p) {
    const int hull = p.state->combat.ships.u8(p.other, sf::hull_class);
    return hull == 0 ? 1 : hull < 3 ? 2 : 3;
}

}  // namespace

TEST_CASE("battle: the view goes to the next ship when it is not clearly in the picture (#1096)", "[ui][tactical]") {
    {
        const Played p{ComfortFeatures{}};
        p.done(60, 50);  // far outside
        CHECK(p.view() == render::Point{44, 41});
        // The player may look elsewhere: the view stays there.
        p.screen->order({Kind::look, 20, 20});
        const render::Point there = p.view();
        for (int k = 0; k < 100; ++k) {
            p.screen->tick();
        }
        CHECK(p.view() == there);
    }
    // The view shows the columns 20 to 51 and the rows 20 to 36, a part of row 37 and nothing below.
    const int size = size_of(Played{ComfortFeatures{}});
    const auto moves = [](int x, int y) {
        const Played p{ComfortFeatures{}};
        p.done(x, y);
        return p.view() != render::Point{20, 20};
    };
    CHECK_FALSE(moves(30, 25));  // well seen
    CHECK_FALSE(moves(21, 21));  // one cell away from the edge, all four sides
    CHECK_FALSE(moves(51 - size, 36 - size));
    CHECK(moves(20, 25));  // in the cells at the very edge
    CHECK(moves(30, 20));
    CHECK(moves(52 - size, 25));
    CHECK(moves(30, 37 - size));
    CHECK(moves(30, 37));  // behind the panel
}

TEST_CASE("battle: at the end of the field the edge of the picture is good enough (#1096)", "[ui][tactical]") {
    const Played p{ComfortFeatures{}};
    p.screen->order({Kind::look, 0, 0});
    REQUIRE(p.view() == render::Point{0, 0});
    p.done(0, 0);
    CHECK(p.view() == render::Point{0, 0});
    CHECK(p.moves->list.back().order.kind == Kind::done);  // no order for nothing
}

TEST_CASE("battle: a pointer that has left the window scrolls nothing (#1154)", "[ui][tactical]") {
    const Played p{ComfortFeatures{}};
    const auto point = [&p](render::Point at) {
        ui::InputEvent e;
        e.type = ui::InputEvent::Type::mouse_move;
        e.pos = at;
        p.screen->handle(e);
    };
    const auto wait = [&p] {
        for (int k = 0; k < 40; ++k) {
            p.screen->tick();
        }
    };
    const render::Point before = p.view();
    point({2, 200});  // the last place Windows tells on the way out
    p.screen->pointer_left();
    wait();
    CHECK(p.view() == before);
    point({2, 200});  // back at the edge
    wait();
    CHECK(p.view().x < before.x);
    CHECK(p.view().y == before.y);
}

TEST_CASE("battle: a wide picture goes to a ship behind the panel as well (#1096)", "[ui][tactical][wide]") {
    const Played p{ComfortFeatures{}, {1280, 480}};
    const render::Point before = p.view();
    p.done(before.x + 30, before.y + 17);
    CHECK(p.view().y != before.y);
    const Played seen{ComfortFeatures{}, {1280, 480}};
    seen.done(before.x + 50, before.y + 8);  // outside of the battle's own 32 columns, but in the picture
    CHECK(seen.view() == before);
}

TEST_CASE("battle: Classic keeps the view, and in the Remake nothing but the view is another one (#1096)",
          "[ui][tactical][classic]") {
    CHECK(ComfortFeatures{}.battle_follow);
    CHECK_FALSE(ComfortFeatures::none().battle_follow);
    const Played original{ComfortFeatures::none()};
    original.done(60, 50);
    CHECK(original.view() == render::Point{20, 20});
    ComfortFeatures off;
    off.battle_follow = false;
    const Played without{off};
    without.done(60, 50);
    CHECK(without.view() == render::Point{20, 20});

    const Played remake{ComfortFeatures{}};
    remake.done(60, 50);
    REQUIRE(remake.view() != render::Point{20, 20});
    // An order the player could have given himself, so saves and recordings know it.
    REQUIRE(remake.moves->list.size() == original.moves->list.size() + 1);
    CHECK(remake.moves->list.back().order.kind == Kind::look);
    remake.state->view_x = original.state->view_x;
    remake.state->view_y = original.state->view_y;
    remake.state->layer = original.state->layer;
    CHECK(sim::format_tactical_state(*remake.state) == sim::format_tactical_state(*original.state));  // the draws too
}

TEST_CASE(
    "battle: a click on an own ship at the edge of the map does not move the view, a choice elsewhere does (#1096)",
    "[ui][tactical]") {
    for (const std::int32_t width : {640, 1280}) {
        INFO("width " << width);
        const auto at_edge = [&](bool by_click) {
            const Played p{ComfortFeatures{}, {width, 480}};
            const render::Point before = p.view();
            // In the lowest rows, where a larger ship lies partly behind the panel.
            const int x = before.x + 10, y = before.y + 16;
            p.state->combat.ships.w8(p.other, sf::grid_x, x);
            p.state->combat.ships.w8(p.other, sf::grid_y, y);
            p.screen->order({Kind::scan_mode});  // makes the grid of the map anew
            p.screen->order({Kind::scan_mode});
            REQUIRE(p.view() == before);
            if (by_click) {
                ui::InputEvent e;
                e.type = ui::InputEvent::Type::mouse_down;
                e.pos = {(x - before.x) * 20 + 8, (y - before.y) * 20 + 8};
                p.screen->handle(e);
            } else {
                p.screen->order({Kind::select, p.other});  // as from the list of a wide panel
            }
            REQUIRE(p.state->current == p.other);
            for (int k = 0; k < 50; ++k) {
                p.screen->tick();
            }
            return p.view() != before;
        };
        CHECK_FALSE(at_edge(true));
        CHECK(at_edge(false));
    }
}
