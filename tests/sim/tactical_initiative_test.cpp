// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Monsters and the ship initiative option in a tactical battle (issue #228, docs/re/tactical-ai.md sections 18, 19) on
// an invented battle: records 1 and 3 belong to player 0, record 2 to the other side.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <memory>
#include <vector>

#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/sim/tactical.hpp"
#include "tactical_cases.inc"

using namespace openmoo2;
using namespace openmoo2::sim;
using Kind = TacticalOrder::Kind;
using Step = TacticalBattle::Step;

namespace {

// The rule groups of a battle.
struct Rules {
    CombatRules combat;
    TacticalRules tactical;
};

// The classic rules from data/rules, loaded once.
const Rules& classic() {
    static const Rules rules = [] {
        const auto file = content::load_rule_set(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules",
                                                 content::kClassicRuleSet);
        REQUIRE(file.has_value());
        const auto c = CombatRules::from_rule_file(*file);
        REQUIRE(c.has_value());
        const auto t = TacticalRules::from_rule_file(*file);
        REQUIRE(t.has_value());
        return Rules{*c, *t};
    }();
    return rules;
}

// A loaded battle with its file.
struct Battle {
    TacticalFile file;
    std::unique_ptr<TacticalBattle> b;

    explicit Battle(bool initiative, TacticalOptions options = {}) {
        auto parsed = parse_tactical_state(tactical_cases::kBattles[0].state);
        REQUIRE(parsed.has_value());
        file = *parsed;
        TacticalState& s = file.state;
        REQUIRE(s.combat.count == 4);
        s.initiative = initiative ? 1 : 0;
        s.effects = 1;
        s.fast_forward = 0;
        s.auto_attacker = 1;
        s.auto_defender = 1;
        for (int i = 1; i < s.combat.count; ++i) {
            for (int k = 0; k < 8; ++k) {  // nobody can shoot or fly away: the tests arm the ships they need
                s.combat.ships.w16(i, sf::weapon(k, sf::w_id), 0);
            }
            s.combat.ships.w16(i, sf::leader, -1);
            s.combat.ships.w8(i, sf::cloak_state, 0);
            s.combat.ships.w8(i, sf::removed, 0);
            s.combat.ships.w8(i, sf::departed, 0);
            s.combat.ships.w8(i, sf::stasis_by, 0xFF);
            s.combat.ships.w8(i, sf::black_hole_by, 0xFF);
        }
        b = std::make_unique<TacticalBattle>(s, classic().combat, classic().tactical, file.pictures, options);
    }
    RecordTable& ships() { return file.state.combat.ships; }
    void round() {
        for (int k = 0; k < 1000; ++k) {
            REQUIRE(b->unsupported().empty());
            if (b->step() == Step::round_over) {
                return;
            }
        }
        FAIL("the round does not end");
    }
};

}  // namespace

TEST_CASE("tactical: a destroyed monster breaks up without a blast", "[tactical]") {
    for (const bool monster : {true, false}) {
        CAPTURE(monster);
        Battle t(false);
        RecordTable& S = t.ships();
        S.w8(2, sf::owner, monster ? 12 : 1);
        S.w8(2, sf::original_owner, monster ? 12 : 1);
        S.w16(2, sf::web_damage, 9);
        S.w8(1, sf::grid_x, S.u8(2, sf::grid_x));  // close enough for the blast of a ship
        S.w8(1, sf::grid_y, S.u8(2, sf::grid_y) + 4);
        const std::uint32_t rng = t.file.state.combat.rng.seed();
        t.b->combat().hooks.destroy_ship(2, 2);  // the drive blows up
        CHECK(S.u8(2, sf::removed) == 5);
        CHECK((S.i16(2, sf::web_damage) == 0) == monster);
        if (monster) {
            CHECK(t.file.state.combat.rng.seed() == rng);  // and it takes no draw
        }
        CHECK(t.b->unsupported().empty());
    }
}

TEST_CASE("tactical: the monster of side 11 takes over a ship without marines", "[tactical]") {
    std::vector<TacticalState> ends;  // without marines: unwatched, then watched
    for (const auto& [marines, watched] : {std::pair{0, false}, std::pair{0, true}, std::pair{5, false}}) {
        CAPTURE(marines, watched);
        Battle t(false);
        std::vector<TacticalEvent::Kind> told;
        if (watched) {
            t.b->on_event([&](const TacticalEvent& e, const TacticalState&) { told.push_back(e.kind); });
        }
        TacticalState& s = t.file.state;
        RecordTable& S = t.ships();
        s.combat.defender_player = 11;
        S.w8(2, sf::owner, 11);
        S.w8(2, sf::original_owner, 11);
        S.w16(2, sf::armour, 400);
        S.w16(2, sf::weapon(0, sf::w_id), 3);  // beams that fire in every direction
        S.w8(2, sf::weapon(0, sf::w_count), 10);
        S.w8(2, sf::weapon(0, sf::w_arc), 15);
        S.w8(2, sf::weapon(0, sf::w_state), 1);
        S.w16(2, sf::weapon(0, sf::w_ammo), -1);
        S.w8(2, sf::weapon(0, sf::w_shots), 10);
        S.w8(2, sf::base_speed, 10);
        S.w16(2, sf::weapon_hp, 100);
        S.w16(2, sf::weapon_unit_hp, 10);
        for (const int i : {1, 3}) {
            S.w8(i, sf::marines, marines);
            S.w16(i, sf::armour, 400);  // nobody dies of the shots
            S.w8(i, sf::shield_type, 0);
            for (int facing = 0; facing < 4; ++facing) {
                S.w16(i, sf::shield_facing + 2 * facing, 0);
            }
            S.w8(i, sf::grid_x, S.u8(2, sf::grid_x) - 4);
            S.w8(i, sf::grid_y, S.u8(2, sf::grid_y) + (i == 1 ? 5 : -5));
        }
        bool taken = false;
        for (int k = 0; k < 6 && t.b->winner() == 0; ++k) {
            t.round();
            for (const int i : {1, 3}) {
                taken = taken || S.u8(i, sf::owner) == 11;
                CHECK(S.u8(i, sf::departed) == 0);  // it stays in the battle and fights for the monster
            }
        }
        CHECK(taken == (marines == 0));
        if (watched) {  // the box, then the whole screen and one more picture of the monster's turn
            const auto box = std::ranges::find(told, TacticalEvent::Kind::control);
            REQUIRE(told.end() - box > 2);
            CHECK(box[1] == TacticalEvent::Kind::panel);
            CHECK(box[2] == TacticalEvent::Kind::drawn);
        }
        if (marines == 0) {
            ends.push_back(t.file.state);
        }
    }
    REQUIRE(ends.size() == 2);
    CHECK(compare_tactical_states(ends[0], ends[1]).empty());
}

// The web's lasting damage is told after it is done, with what the four facings took together (0x4a5ce).
TEST_CASE("tactical: a web tells its lasting damage once a round (#252)", "[tactical]") {
    std::vector<TacticalState> ends;
    for (const bool watched : {false, true}) {
        Battle t(false);
        RecordTable& S = t.ships();
        S.w16(1, sf::web_damage, 12);
        S.w16(1, sf::armour, 400);
        for (int facing = 0; facing < 4; ++facing) {
            S.w16(1, sf::shield_facing + 2 * facing, 0);
        }
        int told = 0;
        if (watched) {
            t.b->on_event([&](const TacticalEvent& e, const TacticalState& s) {
                if (e.kind == TacticalEvent::Kind::web_hit) {
                    ++told;
                    CHECK(e.ship == 1);
                    CHECK(e.damage + e.absorbed > 0);
                    CHECK(s.combat.ships.i16(1, sf::web_damage) == 12);
                }
            });
        }
        t.round();
        CHECK(told == (watched ? 1 : 0));
        CHECK(S.i16(1, sf::web_damage) == 7);
        ends.push_back(t.file.state);
    }
    CHECK(compare_tactical_states(ends[0], ends[1]).empty());
}

TEST_CASE("tactical: with the initiative option the ships of both sides act in falling initiative", "[tactical]") {
    Battle t(true);
    TacticalState& s = t.file.state;
    REQUIRE(t.b->step() == Step::acted);
    std::vector<int> order;
    for (int k = 0; s.turn_list.at(static_cast<std::size_t>(k)) != -10; ++k) {
        REQUIRE(k < 4);
        order.push_back(s.turn_list.at(static_cast<std::size_t>(k)));
    }
    // a ship that has acted is -1 in the list: at least the ships still to act are in falling initiative
    std::vector<int> left;
    std::copy_if(order.begin(), order.end(), std::back_inserter(left), [](int i) { return i > 0; });
    REQUIRE(left.size() >= 2);
    for (std::size_t k = 1; k < left.size(); ++k) {
        CHECK(t.b->combat().initiative(left[k - 1]) >= t.b->combat().initiative(left[k]));
    }
    const int round = s.round;
    t.round();
    CHECK(s.round == round + 1);
}

TEST_CASE("tactical orders: with the initiative option the turn order is fixed", "[tactical]") {
    Battle t(true);
    TacticalState& s = t.file.state;
    TacticalBattle& b = *t.b;
    for (int p = 0; p < s.combat.players.count(); ++p) {
        s.combat.players.w8(p, pf::control, 0x64);  // both sides are human
    }
    s.auto_attacker = 0;
    s.auto_defender = 0;
    for (int k = 0; k < 20 && !b.waiting(); ++k) {
        (void)b.step();
    }
    REQUIRE(b.waiting());
    const int first = s.current;
    const int own = first == 1 ? 3 : 1;
    CHECK(b.order({Kind::select, own, 0}) == TacticalRefusal::fixed_order);
    CHECK(b.order({Kind::end_turn, 0, 0}) == TacticalRefusal::none);
    CHECK(s.end_flags.at(static_cast<std::size_t>(t.ships().u8(first, sf::owner))) == 1);
    CHECK(s.current != first);  // the round goes on with the next ship, not with the next side
    CHECK(b.waiting());
}

TEST_CASE("tactical: the two options for battles with ship initiative", "[tactical]") {
    const auto held = [](bool initiative, bool option) {  // the counted turns of a held ship after one round
        TacticalOptions o;
        o.initiative_vortex_counts = option;
        Battle t(initiative, o);
        for (const int i : {1, 2}) {
            t.ships().w8(i, sf::black_hole_by, 3 - i);
            t.ships().w8(i, sf::vortex_turns, 0);
        }
        t.round();
        return t.ships().u8(2, sf::vortex_turns);
    };
    CHECK(held(false, false) == 1);
    CHECK(held(false, true) == 1);
    CHECK(held(true, false) == 0);  // the original never counts with the option
    CHECK(held(true, true) == 1);

    const auto cloak = [](bool initiative, bool option,
                          int ship) {  // a cloak that was down for this turn, after a round
        TacticalOptions o;
        o.initiative_updates_all_sides = option;
        Battle t(initiative, o);
        t.ships().w8(ship, sf::cloak_state, 3);
        t.round();
        return t.ships().u8(ship, sf::cloak_state);
    };
    for (const int ship : {1, 2}) {
        CHECK(cloak(false, false, ship) == 1);
        CHECK(cloak(false, true, ship) == 1);
        CHECK(cloak(true, true, ship) == 1);
    }
    CHECK(cloak(true, false, 1) == 1);
    CHECK(cloak(true, false, 2) == 3);  // only player 0's ships

    const TacticalOptions on = tactical_options_from(
        {"opt.combat.special_destroys_with_initiative", "opt.tech.cloak_expires_for_all_players"});
    CHECK(on.initiative_vortex_counts);
    CHECK(on.initiative_updates_all_sides);
}
