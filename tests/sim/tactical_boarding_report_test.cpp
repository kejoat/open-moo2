// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The numbers of the box after a boarding by a capture stack (issue #252, docs/re/tactical-boarding.md): the battle
// reports what the fight did, on the invented battle of tactical_cases.inc.
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <memory>
#include <optional>

#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/sim/tactical.hpp"
#include "tactical_cases.inc"

using namespace openmoo2;
using namespace openmoo2::sim;
using Kind = TacticalOrder::Kind;

TEST_CASE("tactical boarding: a capture tells the numbers of its fight", "[tactical]") {
    const auto file =
        content::load_rule_set(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules", content::kClassicRuleSet);
    REQUIRE(file.has_value());
    const auto combat = CombatRules::from_rule_file(*file);
    const auto tactical = TacticalRules::from_rule_file(*file);
    REQUIRE(combat.has_value());
    REQUIRE(tactical.has_value());
    auto parsed = parse_tactical_state(tactical_cases::kBattles[0].state);
    REQUIRE(parsed.has_value());
    TacticalState& s = parsed->state;
    for (int p = 0; p < s.combat.players.count(); ++p) {
        s.combat.players.w8(p, pf::control, p == s.combat.attacker_player ? 0x64 : 1);
    }
    s.auto_attacker = 0;
    s.auto_defender = 0;
    TacticalBattle b(s, *combat, *tactical, parsed->pictures);
    for (int k = 0; k < 200 && !b.waiting(); ++k) {
        REQUIRE(b.step() != TacticalBattle::Step::round_over);
    }
    REQUIRE(b.waiting());
    std::optional<TacticalEvent> seen;
    b.on_event([&](const TacticalEvent& e, const TacticalState&) {
        if (e.kind == TacticalEvent::Kind::boarding) {
            seen = e;
        }
    });
    RecordTable& S = s.combat.ships;
    const int cur = s.current;
    int target = -1;
    for (int i = 1; i < s.combat.count && target < 0; ++i) {
        if (i != cur && S.u8(i, sf::removed) == 0 && S.u8(i, sf::owner) != S.u8(cur, sf::owner) &&
            S.u8(i, sf::owner) < 8) {
            target = i;
        }
    }
    REQUIRE(target > 0);
    S.w8(target, sf::grid_x, S.u8(cur, sf::grid_x) + 1);
    S.w8(target, sf::grid_y, S.u8(cur, sf::grid_y));
    S.w16(target, sf::speed, 0);
    S.w16(target, sf::base_speed, 0);
    S.w16(target, sf::moves_left, 0);
    S.w8(cur, sf::marines, 20);
    S.w8(target, sf::marines, 3);
    b.fill_grid(cur);
    REQUIRE(b.order({Kind::board_mode, 0, 0}) == TacticalRefusal::none);
    REQUIRE(b.order({Kind::capture, target, 10}) == TacticalRefusal::none);
    REQUIRE(seen.has_value());
    const BoardingReport& r = seen->boarding;
    CHECK(seen->ship == cur);
    CHECK(seen->target == target);
    CHECK(r.start_a == 10);
    CHECK(r.start_b == 3);
    CHECK(r.left_b == 0);  // ten marines against three: the defenders are gone
    CHECK(r.left_a >= 1);
    CHECK(r.left_a <= 10);
    CHECK(r.result == 1);  // the ship was captured
    CHECK(r.wait);         // a human takes part: the box waits for a click
    CHECK(S.u8(target, sf::owner) == S.u8(cur, sf::owner));
}
