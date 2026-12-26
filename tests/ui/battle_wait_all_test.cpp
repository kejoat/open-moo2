// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The Remake's key for all ships of a battle to wait (#699), on an invented battle with ship initiative: two ships of a
// person and one of a computer player.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <memory>
#include <string>
#include <utility>

#include "../sim/tactical_cases.inc"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/sim/tactical.hpp"
#include "openmoo2/ui/tactical_screen.hpp"

using namespace openmoo2;
namespace sf = sim::sf;
using WaitAll = ui::TacticalScreen::WaitAll;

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

// A battle that waits for the person's first ship; the turn order is that ship, the person's other one, the computer's.
struct Played {
    std::unique_ptr<ui::TacticalScreen> screen;
    sim::TacticalState* state = nullptr;
    int first = -1;
    int foe = -1;
    int other = -1;

    Played() {
        const auto file = sim::parse_tactical_state(sim::tactical_cases::kBattles[0].state);
        REQUIRE(file.has_value());
        auto run = std::make_unique<ui::TacticalRun>();
        run->state = file->state;
        run->pictures = file->pictures;
        run->combat = &classic().combat;
        run->rules = &classic().tactical;
        state = &run->state;
        sim::CombatState& c = state->combat;
        c.players.w8(0, sim::pf::control, 0x64);
        c.players.w8(1, sim::pf::control, 1);
        state->auto_attacker = state->auto_defender = 0;
        state->initiative = 1;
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
        ticks();
        REQUIRE(screen->waiting());
        first = state->current;
        for (int i = 1; i < c.count; ++i) {
            const bool own = c.ships.u8(i, sf::owner) == 0;
            foe = own ? foe : i;
            other = own && i != first ? i : other;
        }
        REQUIRE(foe > 0);
        REQUIRE(other > 0);
        state->turn_list.fill(-10);
        state->turn_list[0] = static_cast<std::int16_t>(first);
        state->turn_list[1] = static_cast<std::int16_t>(other);
        state->turn_list[2] = static_cast<std::int16_t>(foe);
        state->turn_ptr = 0;
    }
    // Until a ship waits for the player again.
    void ticks() {
        for (int k = 0; k < 5000 && !screen->waiting() && !screen->ended(); ++k) {
            screen->tick();
        }
    }
    [[nodiscard]] bool to_act(int ship) const {
        return std::ranges::find(state->turn_list, ship) != state->turn_list.end();
    }
};

}  // namespace

TEST_CASE("battle: with one key all own ships let the enemy act first (#699)", "[ui][tactical]") {
    Played p;
    const int round = p.state->round;
    CHECK(p.screen->let_all_wait() == WaitAll::started);
    p.ticks();
    REQUIRE(p.screen->waiting());
    CHECK(p.state->current == p.first);  // not the other own ship: it waited without being asked
    CHECK_FALSE(p.to_act(p.foe));        // the enemy has acted
    CHECK(p.to_act(p.first));            // no own ship lost its turn
    CHECK(p.to_act(p.other));
    CHECK(p.state->round == round);

    // Now nobody is left to wait for: nothing changes.
    const std::string before = sim::format_tactical_state(*p.state);
    CHECK(p.screen->let_all_wait() == WaitAll::nobody);
    CHECK(sim::format_tactical_state(*p.state) == before);
    p.screen->order({sim::TacticalOrder::Kind::done});
    p.ticks();
    CHECK(p.state->current == p.other);  // the next one is the player's again
}

TEST_CASE("battle: WAIT for one ship stays as it was (#699)", "[ui][tactical]") {
    Played p;
    p.screen->order({sim::TacticalOrder::Kind::wait});
    p.ticks();
    CHECK(p.to_act(p.foe));  // the other own ship is asked first
    CHECK(p.state->current == p.other);
}

TEST_CASE("battle: all ships wait only when an enemy still acts in the same turn (#699)", "[ui][tactical]") {
    Played p;
    p.state->turn_list[2] = static_cast<std::int16_t>(-1);  // it has acted
    CHECK(p.screen->let_all_wait() == WaitAll::nobody);
    CHECK(p.state->current == p.first);
    p.state->turn_list[2] = static_cast<std::int16_t>(p.foe);
    p.state->combat.ships.w8(p.foe, sf::departed, 1);  // it is gone
    CHECK(p.screen->let_all_wait() == WaitAll::nobody);
    p.state->combat.ships.w8(p.foe, sf::departed, 0);
    ui::InputEvent options;
    options.type = ui::InputEvent::Type::key_down;
    options.key = ui::Key::character;
    options.character = 'o';
    p.screen->handle(options);  // behind the open options panel no order is given
    p.screen->tick();
    CHECK(p.screen->let_all_wait() == WaitAll::not_now);
    CHECK(p.state->current == p.first);
}

TEST_CASE("battle: ships that wait one by one are counted, the key for all is not (#1053)", "[ui][tactical]") {
    Played p;
    CHECK(p.screen->single_waits() == 0);
    CHECK(p.screen->wait_line().empty());  // nothing names the key unless the program says so
    ui::InputEvent wait;
    wait.type = ui::InputEvent::Type::key_down;
    wait.key = ui::Key::character;
    wait.character = 'w';
    p.screen->handle(wait);
    CHECK(p.screen->single_waits() == 1);
    p.ticks();
    CHECK(p.screen->let_all_wait() == WaitAll::started);
    CHECK(p.screen->single_waits() == 1);
}
