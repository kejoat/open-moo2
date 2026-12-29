// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// An invented battle with ship initiative on the screen: two ships of a person and one of a computer player.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <memory>
#include <utility>

#include "../sim/tactical_cases.inc"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/sim/tactical.hpp"
#include "openmoo2/ui/tactical_screen.hpp"

namespace openmoo2::test {

namespace sf = sim::sf;

// The rule groups of a battle, loaded once.
struct WaitBattleRules {
    sim::CombatRules combat;
    sim::TacticalRules tactical;
};
inline const WaitBattleRules& wait_battle_rules() {
    static const WaitBattleRules rules = [] {
        const auto file = content::load_rule_set(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules",
                                                 content::kClassicRuleSet);
        REQUIRE(file.has_value());
        const auto c = sim::CombatRules::from_rule_file(*file);
        REQUIRE(c.has_value());
        const auto t = sim::TacticalRules::from_rule_file(*file);
        REQUIRE(t.has_value());
        return WaitBattleRules{*c, *t};
    }();
    return rules;
}

// A battle that waits for the person's first ship; the turn order is that ship, the person's other one, the computer's.
// With `two_people` the last one belongs to a second person at the same computer.
struct WaitBattle {
    std::unique_ptr<ui::TacticalScreen> screen;
    sim::TacticalState* state = nullptr;
    int first = -1;
    int foe = -1;
    int other = -1;

    explicit WaitBattle(bool two_people = false) {
        const auto file = sim::parse_tactical_state(sim::tactical_cases::kBattles[0].state);
        REQUIRE(file.has_value());
        auto run = std::make_unique<ui::TacticalRun>();
        run->state = file->state;
        run->pictures = file->pictures;
        run->combat = &wait_battle_rules().combat;
        run->rules = &wait_battle_rules().tactical;
        state = &run->state;
        sim::CombatState& c = state->combat;
        c.players.w8(0, sim::pf::control, 0x64);
        c.players.w8(1, sim::pf::control, two_people ? 0x64 : 1);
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

}  // namespace openmoo2::test
