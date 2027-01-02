// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The repairs of faults of movement, boarding and display (#720 to #740, docs/re/original-bugs.md 2.5) on an invented
// battle: records 1 and 3 belong to player 0, record 2 to the other side. Every test shows the original's behaviour
// without the switch and the repaired one with it.
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <filesystem>
#include <iterator>
#include <memory>
#include <string>
#include <tuple>
#include <vector>

#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/sim/invaders.hpp"
#include "openmoo2/sim/rule_fixes.hpp"
#include "openmoo2/sim/tactical.hpp"
#include "tactical_cases.inc"
#include "tactical_test_access.hpp"

using namespace openmoo2;
using namespace openmoo2::sim;
using Kind = TacticalOrder::Kind;
using Step = TacticalBattle::Step;
using Access = TacticalTestAccess;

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

// A battle of unarmed ships with the switch `id` on (empty: none).
struct Battle {
    TacticalFile file;
    CombatRules rules = classic().combat;
    std::unique_ptr<TacticalBattle> b;

    explicit Battle(const std::string& id) {
        auto parsed = parse_tactical_state(tactical_cases::kBattles[0].state);
        REQUIRE(parsed.has_value());
        file = *parsed;
        file.pictures = {{{240, 8}, {240, 8}, {160, 10}, {240, 12}, {240, 20}}};
        TacticalState& s = file.state;
        REQUIRE(s.combat.count == 4);
        s.initiative = 0;
        s.effects = 1;
        s.fast_forward = 0;
        s.impact_test = 0;
        s.ai_retreat = 0;
        RecordTable& S = s.combat.ships;
        for (int i = 1; i < s.combat.count; ++i) {
            for (int k = 0; k < 8; ++k) {
                arm(i, k, 0, 0);
                S.w16(i, sf::special_hp + 2 * k, 0);
                S.w8(i, 0xB8 + k, 1);  // every special slot works
            }
            for (int k = 0; k < 5; ++k) {
                S.w8(i, sf::specials + k, 0);
                S.w8(i, sf::damaged_specials + k, 0);
            }
            S.w16(i, sf::leader, -1);
            for (const int field :
                 {sf::cloak_state, sf::removed, sf::departed, sf::flag_48, sf::retreating, sf::vortex_turns}) {
                S.w8(i, field, 0);
            }
            for (const int field : {sf::stasis_by, sf::black_hole_by, sf::tractor_target}) {
                S.w8(i, field, 0xFF);
            }
            S.w8(i, sf::hull_class, 3);
            S.w8(i, sf::shield_type, 0);
            S.w16(i, sf::structure_max, 5000);
            S.w16(i, sf::structure_damage, 0);
            S.w16(i, sf::armour, 5000);
            S.w8(i, sf::drive, 2);
            S.w16(i, sf::drive_max, 20);
            S.w16(i, sf::drive_hp, 20);
            S.w8(i, sf::marines, 20);
            speed(i, 12);
        }
        for (int m = 0; m < kTacticalStacks; ++m) {
            s.combat.stacks.w16(m, mf::weapon, 0);
        }
        const std::vector<std::string> ids{id};
        apply_rule_fixes(rules, ids);
        b = std::make_unique<TacticalBattle>(s, rules, classic().tactical, file.pictures, tactical_options_from(ids));
        place(1, 30, 30);
        place(2, 60, 30);
        place(3, 5, 60);
    }
    RecordTable& ships() { return file.state.combat.ships; }
    RecordTable& stacks() { return file.state.combat.stacks; }
    void speed(int i, int v) {
        ships().w8(i, sf::base_speed, v);
        ships().w16(i, sf::speed, v);
        ships().w16(i, sf::moves_left, v);
    }
    void place(int i, int x, int y, int facing = 0) {
        ships().w8(i, sf::grid_x, x);
        ships().w8(i, sf::grid_y, y);
        ships().w8(i, 0x23, facing);
    }
    void special(int i, int bit) {
        ships().w8(i, sf::specials + bit / 8, ships().u8(i, sf::specials + bit / 8) | 1 << (bit % 8));
    }
    void arm(int i, int slot, int weapon, int count, int ammo = 255, int arc = 15) {
        RecordTable& S = file.state.combat.ships;
        S.w16(i, sf::weapon(slot, sf::w_id), weapon);
        S.w8(i, sf::weapon(slot, sf::w_count), count);
        S.w8(i, sf::weapon(slot, sf::w_shots), count);
        S.w8(i, sf::weapon(slot, sf::w_arc), arc);
        S.w16(i, sf::weapon(slot, sf::w_mods), 0);
        S.w16(i, sf::weapon(slot, sf::w_ammo), ammo);
        S.w8(i, sf::weapon(slot, sf::w_state), 1);
        S.w8(i, sf::weapon(slot, sf::w_fired), 0);
        S.w16(i, sf::weapon_hp + 2 * slot, 10 * count);
        S.w16(i, sf::weapon_unit_hp + 2 * slot, 10);
    }
    // Missiles of ship `from` in flight to `to`, `dx` pixels right of its middle.
    void missiles(int from, int to, int dx, int units = 9) {
        RecordTable& K = stacks();
        K.w16(0, mf::weapon, 14);
        K.w16(0, mf::owner, ships().u8(from, sf::owner));
        K.w16(0, mf::ship, from);
        K.w16(0, mf::target, to);
        K.w8(0, mf::target_is_stack, 0);
        K.w16(0, mf::x, ships().u8(to, sf::grid_x) * 20 + 30 + dx);
        K.w16(0, mf::y, ships().u8(to, sf::grid_y) * 20 + 30);
        K.w16(0, mf::partial, 0);
        K.w16(0, mf::count, units);
        K.w16(0, mf::mods, 0);
        K.w16(0, mf::flight, 240);
        K.w8(0, mf::facing, 8);
        K.w8(0, mf::speed, 12);
        K.w8(0, mf::shots, 0);
        K.w8(0, mf::state, 1);
    }
    // Ship 1 has the order to leave and faces the wrong way; missiles of ship 2 reach it on the turn and break half of
    // its drive (modification 0x2000: the drive first).
    void leaves_under_fire() {
        RecordTable& S = file.state.combat.ships;
        place(1, 30, 30, S.u8(1, sf::owner) == file.state.combat.attacker_player ? 0 : 8);
        S.w16(1, sf::drive_max, 1000);
        S.w16(1, sf::drive_hp, 505);
        S.w16(1, sf::missile_defence, 0);
        S.w8(1, sf::retreating, 1);
        missiles(2, 1, 36);
        stacks().w16(0, mf::mods, 0x2000);
    }
    // Player 0 gives the orders: plays on until his ship waits.
    void wait() {
        TacticalState& s = file.state;
        const int me = ships().u8(1, sf::owner);
        s.combat.players.w8(me, pf::control, 0x64);
        s.auto_attacker = 0;
        s.auto_defender = 0;
        for (int k = 0; k < 500; ++k) {
            REQUIRE(b->unsupported().empty());
            if (b->step() == Step::waiting) {
                return;
            }
        }
        FAIL("no ship of the player waits");
    }
};

// Both runs of a test: without any switch and with this one.
std::array<std::string, 2> off_and(const char* id) {
    return {std::string{}, std::string{id}};
}

}  // namespace

TEST_CASE("battle repairs: a sphere weapon is aimed at what its blast reaches (#720)", "[tactical]") {
    for (const std::string& id : off_and("fix.combat.sphere_reach")) {
        CAPTURE(id);
        const bool fixed = !id.empty();
        // Free squares between two large ships; blasts of 6, 6 and 4 squares round the middle.
        for (const auto& [weapon, gap, aimed, hit] :
             {std::tuple{0x2C, 3, false, true}, std::tuple{0x24, 3, false, true}, std::tuple{0x2C, 4, false, false},
              std::tuple{0x0D, 2, true, false}, std::tuple{0x0D, 1, true, true}}) {
            CAPTURE(weapon, gap);
            Battle t(id);
            t.arm(1, 0, weapon, 1);
            t.place(2, 33 + gap, 30);
            CHECK(t.b->slot_reaches(1, 0, 2, false) == (fixed ? hit : aimed));
            // The computer rates the shot by the same rule.
            CHECK((t.b->expected_slot_damage(1, 0, 2, 0, t.b->range_to_ship(1, 2)) > 0) == (fixed ? hit : aimed));
        }
    }
}

TEST_CASE("battle repairs: a planet is as far away on every side (#721)", "[tactical]") {
    for (const std::string& id : off_and("fix.combat.planet_range")) {
        CAPTURE(id);
        Battle t(id);
        t.file.state.combat.colony_slot = -1;  // a planet of 6 x 6 squares
        t.place(0, 30, 30);
        t.ships().w8(1, sf::hull_class, 0);
        // The square of a small ship with `gap` free squares to the planet: left, above, right, below.
        const auto range = [&](int side, int gap) {
            const std::array<std::array<int, 2>, 4> at{
                {{29 - gap, 33}, {33, 29 - gap}, {36 + gap, 33}, {33, 36 + gap}}};
            t.place(1, at.at(static_cast<std::size_t>(side))[0], at.at(static_cast<std::size_t>(side))[1]);
            const int out = t.b->range_to_ship(1, 0);
            CHECK(t.b->range_to_ship(0, 1) == out);
            return out;
        };
        for (const int side : {0, 1, 2, 3}) {
            CAPTURE(side);
            const bool near = !id.empty() || side < 2;
            CHECK((range(side, 0) == 1) == near);
            CHECK((range(side, 2) == 1) == near);
            CHECK(range(side, 3) > 1);
        }
    }
}

TEST_CASE("battle repairs: a jump goes 20 squares at most (#722)", "[tactical]") {
    for (const std::string& id : off_and("fix.combat.jump_reach")) {
        CAPTURE(id);
        for (const int speed : {10, 30}) {
            CAPTURE(speed);
            Battle t(id);
            t.special(1, 0x21);
            t.speed(1, speed);
            t.file.state.current = 1;
            t.b->fill_grid(1);
            CHECK(t.b->grid(50, 50) == kGridLegal);  // both axes 20 away
            // Straight ahead a fast ship also flies there; sideways it would have to turn and cannot pay for it.
            CHECK((t.b->grid(30, 59) == kGridLegal) == (id.empty() && speed == 30));
            CHECK((t.b->grid(55, 30) == kGridLegal) == (speed == 30));
            if (speed == 30) {
                const int paid = Access::move_ship(*t.b, 1, 55, 30);
                CHECK(t.ships().u8(1, sf::grid_x) == 55);
                CHECK(paid == (id.empty() ? 0 : 25));  // jumped, or flown and paid for
                CHECK((t.ships().u8(1, sf::flag_48) & 1) == (id.empty() ? 1 : 0));
            }
        }
    }
}

TEST_CASE("battle repairs: a holding beam ends with a jump out of its reach (#723)", "[tactical]") {
    for (const std::string& id : off_and("fix.combat.jump_breaks_beam")) {
        CAPTURE(id);
        for (const bool holder_jumps : {false, true}) {
            CAPTURE(holder_jumps);
            Battle t(id);
            const int holder = holder_jumps ? 1 : 2;
            t.arm(holder, 0, 0x27, 2);
            t.special(1, 0x21);
            t.place(2, 36, 30);
            t.ships().w8(holder, sf::tractor_target, 3 - holder);
            Access::move_ship(*t.b, 1, 26, 30);  // still in reach
            CHECK(t.ships().u8(holder, sf::tractor_target) == 3 - holder);
            t.ships().w8(1, sf::flag_48, 0);
            Access::move_ship(*t.b, 1, 14, 30);  // 19 free squares between them
            CHECK((t.ships().u8(holder, sf::tractor_target) == 0xFF) == !id.empty());
        }
    }
}

TEST_CASE("battle repairs: the speed for the label follows beams and black holes (#724)", "[tactical]") {
    Battle t("fix.combat.battle_signs");
    CHECK(t.file.state.true_signs);
    CHECK_FALSE(Battle("").file.state.true_signs);
    const auto now = [&] { return combat_speed(t.file.state.combat, t.rules, 2); };
    CHECK(now() == 12);
    t.arm(1, 0, 0x27, 4);
    t.ships().w8(1, sf::tractor_target, 2);
    CHECK(now() == 0);
    t.ships().w8(1, sf::tractor_target, 0xFF);
    CHECK(now() == 12);
    t.ships().w8(2, sf::black_hole_by, 1);
    CHECK(now() == 0);
    CHECK(t.ships().i16(2, sf::speed) == 12);  // the stored speed, which the original's label shows, lags behind
}

TEST_CASE("weapon mods: stack speed, defence, hit points and fighter sorties use the battle rows",
          "[tactical][weapon-mods]") {
    Battle t("");
    const int owner = t.ships().u8(1, sf::owner);
    Combat combat(t.file.state.combat, t.rules);
    combat.hooks.best_drive = [](int) { return 1; };
    combat.hooks.best_armour = [](int) { return 0; };
    const int fighter_hp = combat.missile_hits(29, owner, 0).value_or(0);
    const int missile_defence = combat.missile_dcv(14, owner, 0);
    const int fighter_speed = combat.missile_speed(29, 0, owner);
    t.rules.missile_speed[0] += 3;
    t.rules.missile_defence[0] += 2;
    t.rules.missile_hp[0] = 9;
    t.rules.fighter_speed[1] += 2;
    t.rules.fighter_hp[1] *= 2;
    t.rules.fighter_shots[1] = 7;
    CHECK(combat.missile_speed(14, 0, owner) == 15);
    CHECK(combat.missile_dcv(14, owner, 0) == missile_defence + 17);
    CHECK(combat.missile_hits(14, owner, 0) == 9);
    CHECK(combat.missile_speed(29, 0, owner) == fighter_speed + 2);
    CHECK(combat.missile_hits(29, owner, 0) == fighter_hp * 2);
    t.arm(1, 0, 29, 3);
    Access::launch(*t.b, 1, 2);
    REQUIRE(t.stacks().i16(0, mf::weapon) == 29);
    CHECK(t.stacks().u8(0, mf::shots) == 7);
    CHECK(t.b->shot_forecast(1, 29, 0, 2, false).shots == 7);
}

TEST_CASE("weapon mods: weaker torpedo loss leaves more damage at impact and in the forecast",
          "[tactical][weapon-mods]") {
    Battle t("");
    t.place(2, 35, 30);
    t.missiles(1, 2, 0);
    t.stacks().w16(0, mf::weapon, 20);
    t.stacks().w16(0, mf::flight, 380);
    Combat combat(t.file.state.combat, t.rules);
    const int original = combat.missile_damage_per_hit(0);
    const int launch = t.b->shot_forecast(1, 20, 0, -1, false).high;
    REQUIRE(launch > 30);
    t.rules.torpedo_loss[0] = 1;
    CHECK(combat.missile_damage_per_hit(0) == original + 16);
    t.place(2, 42, 30);  // beyond the first range band: at its near end nothing is lost (#3035)
    t.rules.torpedo_loss[0] = 6;
    const int estimate = t.b->shot_forecast(1, 20, 0, 2, false).high;
    CHECK(estimate < launch);
    t.rules.torpedo_loss[0] = 0;
    CHECK(t.b->shot_forecast(1, 20, 0, 2, false).high == launch);
    // At the longest distance, a high loss must not wrap into positive damage.
    t.stacks().w16(0, mf::weapon, 40);
    t.stacks().w16(0, mf::flight, 0);
    t.rules.torpedo_loss[1] = 100;
    CHECK(combat.missile_damage_per_hit(0) == 0);
    CHECK(t.stacks().i16(0, mf::count) == 0);
}

TEST_CASE("review 2948 again: lower torpedo loss leaves at least as much damage after a refill", "[tactical]") {
    Battle t("");
    t.missiles(1, 2, -900, 1);
    auto& k = t.stacks();
    auto& combat = Access::combat(*t.b);
    k.w16(0, mf::weapon, 20);
    const int owner = k.i16(0, mf::owner);
    t.file.state.combat.set_ordnance(owner, 100);
    const int speed = combat.missile_speed(20, 0, owner);
    const int budget = speed * 20;
    k.w8(0, mf::speed, speed);
    t.rules.torpedo_loss[0] = 4;
    k.w16(0, mf::flight, budget - 20);
    k.w8(0, mf::shots, 0xFF);
    CHECK(combat.missile_damage_per_hit(0) == combat.missile_start_damage(20, 0, owner));
    k.w16(0, mf::flight, budget);
    k.w8(0, mf::shots, 0);
    const int target_side = t.ships().u8(2, sf::owner);
    Access::move_stacks(*t.b, target_side);
    REQUIRE(k.i16(0, mf::weapon) == 20);
    const int after_first_leg = combat.missile_start_damage(20, 0, owner) - (speed - 1) * 4;
    CHECK(combat.missile_damage_per_hit(0) == after_first_leg);
    Access::round_begins(*t.b);
    CHECK(combat.missile_damage_per_hit(0) == combat.missile_start_damage(20, 0, owner));
    k.w16(0, mf::flight, budget - 6 * 20);
    const int modded_impact = combat.missile_damage_per_hit(0);
    t.rules.torpedo_loss[0] = 5;
    const int standard_impact = combat.missile_damage_per_hit(0);
    CHECK(modded_impact == standard_impact + 5);
}

TEST_CASE("review 3028: a torpedo reaches a planet before its damage is halved", "[tactical]") {
    Battle t("");
    auto& k = t.stacks();
    auto& combat = Access::combat(*t.b);
    t.missiles(1, 0, 200, 1);
    k.w16(0, mf::weapon, 20);
    const int owner = k.i16(0, mf::owner);
    t.file.state.combat.set_ordnance(owner, 100);
    const int budget = combat.missile_speed(20, 0, owner) * 20;
    k.w16(0, mf::flight, budget);
    t.rules.weapons[20][4] = 1;
    t.rules.torpedo_loss[0] = 0;
    Access::steps_to_hit(*t.b, 0, 0, 200, 1);
    REQUIRE(k.i16(0, mf::weapon) == 20);
    CHECK(combat.missile_damage_per_hit(0) == 0);
    CHECK(k.i16(0, mf::count) == 1);
}

TEST_CASE("review 3028: the AI estimates modded dissipation at the range it is considering", "[tactical]") {
    Battle t("");
    t.rules.torpedo_loss[0] = 4;
    t.ships().w16(2, sf::missile_defence, 0);
    t.arm(1, 0, 20, 1, 0);
    const int owner = t.ships().u8(1, sf::owner);
    t.file.state.combat.set_ordnance(owner, 100);
    CHECK(Access::expected_slot(*t.b, 1, 2, 0) > 0);
    CHECK(Access::expected_slot(*t.b, 1, 2, 1) > 0);
}

TEST_CASE("review 2948 again: the AI and forecast never weaken a torpedo due to lower loss", "[tactical]") {
    Battle t("");
    t.rules.torpedo_loss[0] = 4;
    t.ships().w16(2, sf::armour, 0);
    t.ships().w16(2, sf::structure_max, 10);
    t.ships().w16(2, sf::missile_defence, 0);
    t.missiles(1, 2, 30, 20);
    t.stacks().w16(0, mf::weapon, 20);
    const int owner = t.stacks().i16(0, mf::owner);
    t.file.state.combat.set_ordnance(owner, 100);
    CHECK(Access::overkill(*t.b, 2) == 1);
    t.stacks().w8(0, mf::shots, 2);
    CHECK(Access::overkill(*t.b, 2) == 1);
    t.place(2, 60, 30);
    const int lowered = t.b->shot_forecast(1, 20, 0, 2, false).high;
    t.rules.torpedo_loss[0] = 5;
    CHECK(lowered >= t.b->shot_forecast(1, 20, 0, 2, false).high);
}

TEST_CASE("review 2948 again: a modded stack pays only for the step it can move", "[tactical]") {
    Battle t("");
    auto& k = t.stacks();
    const auto step = [&](int speed) {
        t.missiles(1, 2, 600, 1);
        k.w8(0, mf::speed, speed);
        k.w16(0, mf::flight, 1000);
        const int x = k.i16(0, mf::x);
        Access::stack_step(*t.b, 0, x - 600, k.i16(0, mf::y), 310);
        return x - k.i16(0, mf::x);
    };
    const int standard = Access::combat(*t.b).missile_speed(14, 0, t.ships().u8(1, sf::owner));
    CHECK(step(standard) == 54);
    CHECK(k.i16(0, mf::flight) == 690);
    t.rules.missile_speed[0] = 60;
    CHECK(step(60) == 255);
    CHECK(k.i16(0, mf::flight) == 745);
}

TEST_CASE("review 3028: overwatch uses the modded beam limit for readiness and rolls", "[tactical]") {
    Battle t("");
    t.arm(1, 0, 3, 4);
    t.place(2, 84, 30);
    t.speed(2, 0);
    for (int i = 0; i < 4; ++i) {
        t.ships().w8(i, sf::defence_range, 0);
    }
    t.rules.reach[0] = 3;
    CHECK(Access::defence_range(*t.b, 1) == 9);
    t.ships().w8(1, sf::defence_range, 9);
    const auto seed = t.file.state.combat.rng.seed();
    Access::overwatch(*t.b, 2, 42 * 20, 30 * 20);
    CHECK(t.file.state.combat.rng.seed() == seed);

    t.rules.reach[0] = 15;
    CHECK(Access::defence_range(*t.b, 1) == 45);
    t.ships().w8(1, sf::defence_range, 45);
    const auto before = t.file.state.combat.rng.seed();
    Access::overwatch(*t.b, 2, 61 * 20, 30 * 20);
    CHECK(t.file.state.combat.rng.seed() != before);
}

TEST_CASE("review 3028: self-destruct scoring follows both explosion radii", "[tactical]") {
    for (const std::size_t kind : {3U, 4U}) {
        CAPTURE(kind);
        Battle t("");
        t.ships().w8(1, sf::original_owner, t.ships().u8(1, sf::owner));
        if (kind == 4) {
            t.special(1, sp::death_blast);
        }
        t.speed(1, 0);
        t.place(2, 42, 30);
        for (int i = 0; i < 4; ++i) {
            t.ships().w8(i, sf::marines, 0);
        }
        t.rules.blast_ships[kind] = 10;
        t.rules.blast_stacks[kind] = 10;
        CHECK(Access::self_destruct(*t.b, 1) == 0);
        t.rules.blast_ships[kind] = 250;
        const auto seed = t.file.state.combat.rng.seed();
        Access::self_destruct(*t.b, 1);
        CHECK(t.file.state.combat.rng.seed() != seed);

        t.rules.blast_ships[kind] = 10;
        t.missiles(2, 1, 240, 120);
        CHECK(Access::self_destruct(*t.b, 1) == 0);
        t.rules.blast_stacks[kind] = 250;
        CHECK(Access::self_destruct(*t.b, 1) == 1);
    }
}

TEST_CASE("review 3028: one modded fighter hit point survives armour scaling and AI estimates", "[tactical]") {
    Battle t("");
    auto& combat = Access::combat(*t.b);
    combat.hooks.best_armour = [](int) { return 1; };
    t.rules.fighter_hp[1] = 1;
    CHECK(combat.missile_hits(29, 0, 0) == 1);
    CHECK(combat.missile_hits(29, 0, 0x800) == 2);
    t.missiles(2, 1, 120, 3);
    t.stacks().w16(0, mf::weapon, 29);
    const int owner = t.stacks().i16(0, mf::owner);
    CHECK(combat.stack_hits(0, owner) == 1);
    t.arm(1, 0, 1, 1);
    t.rules.weapons[1][3] = 1;
    t.rules.weapons[1][4] = 1;
    t.rules.range_to_hit.fill(0);
    t.rules.range_damage.fill(0);
    t.ships().w16(1, sf::beam_attack, combat.missile_dcv(29, owner, 0) - 10);
    CHECK(Access::average_kills(*t.b, 1, 29, 1, 0) == 0);

    // At 50 percent, a three-point beam averages 1.5 HP. The reinforced fighter has two.
    t.stacks().w16(0, mf::mods, 0x800);
    t.rules.weapons[1][3] = 3;
    t.rules.weapons[1][4] = 3;
    CHECK(combat.stack_hits(0, owner) == 2);
    CHECK(Access::average_kills(*t.b, 1, 29, 1, 0) == 0);
}

TEST_CASE("weapon mods: blast reach is shared by the forecast, AI and the actual blast", "[tactical][weapon-mods]") {
    Battle t("");
    t.arm(1, 0, 13, 1);
    t.place(2, 35, 30);
    t.missiles(1, 2, 0);
    t.rules.weapons[13][3] = 1'000;
    t.rules.weapons[13][4] = 1'000;
    t.rules.blast_ships[2] = 120;
    t.rules.blast_stacks[2] = 80;
    CHECK(t.b->slot_reaches(1, 0, 2, false));
    CHECK_FALSE(t.b->slot_reaches(1, 0, 0, true));
    REQUIRE(t.ships().i16(2, sf::structure_damage) == 0);
    Access::blast(*t.b, 1, 2, 1);
    CHECK(t.ships().i16(2, sf::structure_damage) > 0);
    CHECK(t.stacks().i16(0, mf::count) == 9);
    t.place(3, 30, 31);
    CHECK(Access::sphere_safe(*t.b, 1));
    t.rules.blast_ships[2] = 20;
    CHECK_FALSE(Access::sphere_safe(*t.b, 1));
}

TEST_CASE("weapon mods: tractors and engine devices change the ship's live speed", "[tactical][weapon-mods]") {
    Battle t("");
    t.arm(1, 0, 0x27, 4);
    t.ships().w8(1, sf::tractor_target, 2);
    t.special(2, sp::speed_plus5);
    const auto now = [&] { return combat_speed(t.file.state.combat, t.rules, 2); };
    CHECK(now() == 0);
    t.rules.tractors[3] = 8;
    t.rules.speed_bonus[2] = 6;
    CHECK(now() == 9);
    t.ships().w8(1, sf::tractor_target, 0xFF);
    CHECK(now() == 18);
    t.ships().w8(2, sf::damaged_specials, 1 << sp::speed_plus5);
    t.speed(2, 1);
    t.rules.minimum_speed[0] = 3;
    CHECK(now() == 3);
    t.ships().w8(2, sf::black_hole_by, 1);
    CHECK(now() == 0);
}

TEST_CASE("battle repairs: a ship in a black hole does not retreat (#725)", "[tactical]") {
    for (const std::string& id : off_and("fix.combat.black_hole_retreat")) {
        CAPTURE(id);
        for (const bool held : {false, true}) {
            CAPTURE(held);
            Battle t(id);
            t.ships().w8(2, sf::retreating, 1);
            if (held) {
                t.ships().w8(2, sf::black_hole_by, 1);
                t.ships().w8(2, sf::vortex_turns, 1);
            }
            Access::turn_start(*t.b, 2);
            const bool stays = held && !id.empty();
            CHECK((t.ships().u8(2, sf::removed) == 0) == stays);
            if (stays) {
                CHECK(t.ships().u8(2, sf::retreating) == 0);
                CHECK(t.ships().i16(2, sf::moves_left) == 0);
            }
        }
    }
}

TEST_CASE("battle repairs: a ship taken while it turns to leave stays (#726)", "[tactical]") {
    for (const std::string& id : off_and("fix.combat.captured_retreat")) {
        CAPTURE(id);
        Battle t(id);
        t.file.state.turn_list.fill(-10);
        RecordTable& S = t.ships();
        const int before = S.u8(1, sf::owner);
        const int edge = before == t.file.state.combat.attacker_player ? 0 : 8;  // away from its side's edge
        t.place(1, 30, 30, edge);
        S.w8(1, sf::marines, 0);
        S.w8(1, sf::retreating, 1);
        t.missiles(2, 1, 36, 4);
        t.stacks().w16(0, mf::weapon, 28);  // shuttles that arrive during the turn
        t.stacks().w8(0, mf::speed, 12);
        t.stacks().w8(0, mf::shots, 1);
        Access::turn_start(*t.b, 1);
        CHECK(t.b->unsupported().empty());
        REQUIRE(S.u8(1, sf::owner) != before);
        CHECK((S.u8(1, sf::removed) == 0) == !id.empty());
        CHECK(S.u8(1, sf::retreating) == (id.empty() ? 2 : 0));
    }
}

// The mark of a ship that has left is all that tells it from a destroyed one at the end of the battle.
TEST_CASE("battle repairs: a ship that got away stays away with a broken drive (#1033)", "[tactical]") {
    for (const std::string& id : off_and("fix.combat.fled_ship_saved")) {
        CAPTURE(id);
        Battle t(id);
        RecordTable& S = t.ships();
        t.leaves_under_fire();
        Access::turn_start(*t.b, 1);
        REQUIRE(S.u8(1, sf::removed) == 5);
        REQUIRE(S.u8(1, sf::retreating) == 2);
        t.file.state.auto_attacker = t.file.state.auto_defender = 1;
        (void)t.b->play_round();  // begins with the new speeds of all ships
        REQUIRE(t.b->unsupported().empty());
        CHECK(S.u8(1, sf::removed) == 5);
        CHECK(S.u8(1, sf::retreating) == (id.empty() ? 0 : 2));
        // The order of a ship that is still there goes as before.
        S.w8(3, sf::retreating, 1);
        S.w16(3, sf::drive_hp, S.i16(3, sf::drive_max) / 2);
        CHECK(t.b->combat().current_speed(3) == 0);
        CHECK(S.u8(3, sf::retreating) == 0);
    }
}

// Missiles that hit the drive first arrive during the turn to the edge: the ship is not taken, it only stands still.
TEST_CASE("battle repairs: a ship shot to a standstill while it turns to leave gets away (#988)", "[tactical]") {
    for (const std::string& id : off_and("fix.combat.captured_retreat")) {
        CAPTURE(id);
        Battle t(id);
        RecordTable& S = t.ships();
        const int before = S.u8(1, sf::owner);
        t.leaves_under_fire();
        Access::turn_start(*t.b, 1);
        REQUIRE(t.b->unsupported().empty());
        REQUIRE(S.i16(1, sf::drive_hp) > 0);
        REQUIRE(S.i16(1, sf::drive_hp) <= S.i16(1, sf::drive_max) / 2);
        CHECK(S.u8(1, sf::owner) == before);
        CHECK(S.u8(1, sf::removed) == 5);
        CHECK(S.u8(1, sf::retreating) == 2);
    }
}

// With ship initiative the ships of both sides are in the turn that begins, so the taken ship acts in it.
TEST_CASE("battle repairs: a ship that stays with its new owner starts its turn (#988)", "[tactical]") {
    Battle t("fix.combat.captured_retreat");
    TacticalState& s = t.file.state;
    s.turn_list.fill(-10);
    s.initiative = 1;
    RecordTable& S = t.ships();
    const int before = S.u8(1, sf::owner);
    s.combat.players.w8(S.u8(2, sf::owner), 0x8B8, 1);  // this empire keeps taken ships in the battle
    t.place(1, 30, 30, before == s.combat.attacker_player ? 0 : 8);
    S.w8(1, sf::marines, 0);
    S.w8(1, sf::retreating, 1);
    S.w16(1, sf::moves_left, 1);  // left over from its last turn
    t.arm(1, 0, 3, 4);
    S.w8(1, sf::weapon(0, sf::w_shots), 0);
    t.missiles(2, 1, 36, 4);
    t.stacks().w16(0, mf::weapon, 28);
    t.stacks().w8(0, mf::shots, 1);
    Access::turn_start(*t.b, 1);
    REQUIRE(t.b->unsupported().empty());
    REQUIRE(S.u8(1, sf::owner) != before);
    CHECK(S.u8(1, sf::removed) == 0);
    CHECK(S.i16(1, sf::moves_left) == S.i16(1, sf::speed));
    CHECK(S.i16(1, sf::moves_left) > 1);
    CHECK(S.u8(1, sf::weapon(0, sf::w_shots)) == 4);
}

// Two people at one computer. 1.31 hangs here without ship initiative (docs/re/original-bugs.md L14): it asks for no
// order for a ship of the other side and never leaves it. A guard, so in both modes and without a switch.
TEST_CASE("battle repairs: a ship taken while it turns on the spot is done (#949)", "[tactical]") {
    for (const bool keeps : {false, true}) {
        for (const int initiative : {0, 1}) {
            CAPTURE(keeps, initiative);
            Battle t("");
            TacticalState& s = t.file.state;
            RecordTable& S = t.ships();
            const int me = S.u8(1, sf::owner);
            const int foe = S.u8(2, sf::owner);
            REQUIRE(S.u8(3, sf::owner) == me);
            s.combat.players.w8(foe, pf::control, 0x64);
            s.combat.players.w8(foe, 0x8B8, keeps ? 1 : 0);
            s.initiative = initiative;
            t.speed(1, 24);  // so that it is the first one with ship initiative, too
            t.arm(1, 0, 3, 3);
            t.arm(3, 0, 3, 3);
            S.w8(1, sf::marines, 0);
            t.wait();
            while (s.current != 1) {
                REQUIRE(t.b->order({Kind::done}) == TacticalRefusal::none);
                t.wait();
            }
            t.missiles(2, 1, 45, 4);  // shuttles just outside their reach
            t.stacks().w16(0, mf::weapon, 28);
            t.stacks().w16(0, mf::flight, 120);
            t.stacks().w8(0, mf::speed, 6);
            t.stacks().w8(0, mf::shots, 1);
            REQUIRE(t.b->order({Kind::turn, 30, 60}) == TacticalRefusal::none);
            REQUIRE(S.u8(1, sf::owner) == foe);
            t.wait();
            if (initiative == 0) {
                CHECK(s.current == 3);  // the next ship of the side whose turn it is
                CHECK(t.b->order_check({Kind::fire_ship, 1}) == TacticalRefusal::none);
                for (int k = 0; k < kTacticalTurnList && s.turn_list[static_cast<std::size_t>(k)] != -10; ++k) {
                    CHECK(s.turn_list[static_cast<std::size_t>(k)] != 1);
                }
            } else {
                CHECK(s.current == 1);  // 1.31 goes on asking for orders for it
            }
        }
    }
}

TEST_CASE("battle repairs: a device breaks when its last point is gone (#727)", "[tactical]") {
    for (const std::string& id : off_and("fix.combat.system_exact_damage")) {
        CAPTURE(id);
        for (const auto& [damage, left, works] :
             {std::tuple{7, 1, true}, std::tuple{8, 0, id.empty()}, std::tuple{9, 0, false}}) {
            CAPTURE(damage);
            Battle t(id);
            t.special(1, 7);
            t.ships().w16(1, sf::special_hp, 8);
            const int over = t.b->combat().internal_damage(1, damage, 9, 0, 0);
            CHECK(over == std::max(damage - 8, 0));
            CHECK(t.ships().i16(1, sf::special_hp) == left);
            CHECK((t.b->combat().has_special(1, 7) != 0) == works);
        }
    }
}

TEST_CASE("battle repairs: a raid can pick the last system (#728)", "[tactical]") {
    for (const std::string& id : off_and("fix.combat.raid_last_system")) {
        CAPTURE(id);
        for (const bool alone : {true, false}) {
            CAPTURE(alone);
            Battle t(id);
            t.ships().w16(1, sf::computer_hp, alone ? 0 : 6);
            t.ships().w16(1, sf::shield_hp, 0);
            int none = 0;
            for (int k = 0; k < 50; ++k) {
                none += t.b->combat().select_raid_internal(1).first == -1 ? 1 : 0;  // only the drive is left
            }
            CHECK(none == (alone && id.empty() ? 50 : 0));
        }
    }
}

TEST_CASE("battle repairs: the crews count in a capture (#728)", "[tactical]") {
    for (const std::string& id : off_and("fix.combat.capture_crew")) {
        CAPTURE(id);
        // Bonus of both sides in the box after the fight, by the crews' levels.
        const auto bonus = [&](int own, int other) {
            Battle t(id);
            t.file.state.turn_list.fill(-10);
            BoardingReport seen;
            t.b->combat().hooks.boarding_report = [&](const BoardingReport& r) { seen = r; };
            t.ships().w8(1, sf::crew_level, own);
            t.ships().w8(2, sf::crew_level, other);
            Access::capture(*t.b, 1, 2, 5);
            return std::array{seen.bonus_a, seen.bonus_b};
        };
        const auto green = bonus(0, 0);
        const auto elite = bonus(4, 3);
        CHECK(elite[0] - green[0] == (id.empty() ? 0 : 20));
        CHECK(elite[1] - green[1] == (id.empty() ? 0 : 15));
    }
}

TEST_CASE("battle repairs: weapons broken in this turn do not fire (#729)", "[tactical]") {
    for (const std::string& id : off_and("fix.combat.broken_weapon_fires")) {
        CAPTURE(id);
        Battle t(id);
        t.arm(1, 0, 9, 5);
        t.ships().w16(1, sf::beam_attack, 200);
        t.place(2, 36, 30);
        t.b->combat().internal_damage(1, 10, 3, 0, 0);  // one of the five is gone
        CHECK(t.ships().u8(1, sf::weapon(0, sf::w_count)) == 4);
        CHECK(t.ships().u8(1, sf::weapon(0, sf::w_shots)) == (id.empty() ? 5 : 4));
        for (int k = 0; k < 4; ++k) {
            t.b->combat().internal_damage(1, 10, 3, 0, 0);
        }
        CHECK(t.ships().u8(1, sf::weapon(0, sf::w_count)) == 0);
        Access::fire_ship(*t.b, 1, 2);
        CHECK((t.ships().i16(2, sf::armour) == 5000) == !id.empty());
    }
}

TEST_CASE("battle repairs: a ship without weapons waits after its last step (#732)", "[tactical]") {
    for (const std::string& id : off_and("fix.combat.ship_without_shots")) {
        CAPTURE(id);
        enum class What { unarmed, fired, boards };
        for (const What what : {What::unarmed, What::fired, What::boards}) {
            CAPTURE(static_cast<int>(what));
            Battle t(id);
            t.arm(2, 0, 3, 1);  // the enemy stays
            if (what != What::unarmed) {
                t.arm(1, 0, 3, 1);
                t.arm(3, 0, 3, 1);
            }
            t.place(1, 30, 30);
            t.place(3, 30, 10);
            if (what == What::boards) {
                t.place(2, 46, 30);
                t.ships().w16(2, sf::drive_hp, 11);  // hardly any drive: it cannot move
                t.speed(2, 1);
            }
            t.wait();
            const int cur = t.file.state.current;
            if (what != What::unarmed) {
                t.ships().w8(cur, sf::weapon(0, sf::w_shots), 0);  // it has fired
            }
            if (what == What::boards && cur != 1) {
                t.place(1, 30, 10);
                t.place(cur, 30, 30);
            }
            t.b->fill_grid(cur);
            const int y = t.ships().u8(cur, sf::grid_y);
            REQUIRE(t.b->order({Kind::move, 42, y}) == TacticalRefusal::none);
            REQUIRE(t.ships().i16(cur, sf::moves_left) == 0);
            const bool waits = t.file.state.current == cur && t.b->waiting();
            CHECK(waits == (!id.empty() && what != What::fired));
            if (waits) {
                CHECK(t.b->order({Kind::retreat, 0, 0}) == TacticalRefusal::none);
            }
        }
    }
}

TEST_CASE("battle repairs: the missile warning stops a turn on the spot (#734)", "[tactical]") {
    for (const std::string& id : off_and("fix.combat.turn_missile_warning")) {
        CAPTURE(id);
        for (const bool warning : {true, false}) {  // the player's own switch
            CAPTURE(warning);
            Battle t(id);
            t.arm(1, 0, 3, 1);
            t.arm(2, 0, 3, 1);
            t.wait();
            t.file.state.impact_test = warning ? 1 : 0;
            RecordTable& S = t.ships();
            const int cur = t.file.state.current;
            t.missiles(2, cur, 34);
            const int x = S.u8(cur, sf::grid_x), y = S.u8(cur, sf::grid_y);
            const std::uint32_t seed = t.file.state.combat.rng.seed();
            REQUIRE(t.b->order({Kind::turn, x, y + 15}) == TacticalRefusal::none);
            const bool stopped = warning && !id.empty();
            CHECK((S.i16(cur, sf::armour) == 5000) == stopped);
            CHECK((S.u8(cur, 0x23) == 12) == !stopped);
            CHECK(t.file.state.step_word == (stopped ? 1 : 0));
            CHECK((t.file.state.combat.rng.seed() == seed) == stopped);  // the test itself draws nothing
            if (stopped) {
                const int paid = 12 - S.i16(cur, sf::moves_left);
                CHECK(paid == 2 * ((16 - S.u8(cur, 0x23)) % 16));
                REQUIRE(t.b->order({Kind::ignore_impact, 0, 0}) == TacticalRefusal::none);
                CHECK(S.u8(cur, 0x23) != 12);  // the click alone turns nothing (#1835)
                REQUIRE(t.b->order({Kind::turn, x, y + 15}) == TacticalRefusal::none);
                CHECK(S.u8(cur, 0x23) == 12);
                CHECK(S.i16(cur, sf::armour) < 5000);
                CHECK(t.file.state.step_word == 0);
            }
        }
    }
}

TEST_CASE("battle repairs: missiles look at a target that jumped (#735)", "[tactical]") {
    for (const std::string& id : off_and("fix.combat.battle_signs")) {
        CAPTURE(id);
        Battle t(id);
        t.special(1, 0x21);
        t.missiles(2, 1, 270);
        CHECK(stack_facing_shown(t.file.state, t.stacks(), 0) == 8);
        Access::move_ship(*t.b, 1, 48, 36);
        CHECK(t.stacks().u8(0, mf::facing) == 8);  // the record is the original's
        CHECK(stack_facing_shown(t.file.state, t.stacks(), 0) == (id.empty() ? 8 : 14));
    }
}

TEST_CASE("battle repairs: the invaders' bombs fall in every direction (#740)", "[tactical]") {
    TurnRules rules;
    CHECK_FALSE(rules.small.fix_invader_bomb_arc);
    apply_rule_fixes(rules, std::vector<std::string>{"fix.invaders.bomb_arc"});
    CHECK(rules.small.fix_invader_bomb_arc);
    for (int size = 0; size < 5; ++size) {
        CAPTURE(size);
        const auto before = invader_design(kLayout8, size, 2, "X", nullptr);
        const auto after = invader_design(kLayout8, size, 2, "X", nullptr, true);
        for (std::size_t at = 0; at < before.size(); ++at) {
            CAPTURE(at);
            const bool arc = at >= 0x1C && at < 0x5C && (at - 0x1C) % 8 == 4 && before[at - 4] == 0x18;
            CHECK(after[at] == (arc ? 0xF : before[at]));
            CHECK((before[at] == 1 || !arc || size < 3));  // 1.31: only straight ahead for the two largest
        }
    }
}

TEST_CASE("battle repairs: the box after a capture tells the strength of the fight (#1148)", "[tactical]") {
    for (const std::string& id : off_and("fix.ui.troop_numbers")) {
        CAPTURE(id);
        // What the box shows of both sides at a level of difficulty, played by a person or by the computer.
        const auto shown = [&](int level, bool person) {
            Battle t(id);
            t.file.state.turn_list.fill(-10);
            CombatState& c = t.file.state.combat;
            c.ground_level = level;
            for (int p = 0; p < c.players.count(); ++p) {
                c.players.w8(p, pf::control, person ? 0x64 : 1);
            }
            BoardingReport seen;
            t.b->combat().hooks.boarding_report = [&](const BoardingReport& r) { seen = r; };
            Access::capture(*t.b, 1, 2, 5);
            return std::array{seen.bonus_a, seen.bonus_b};
        };
        const auto person = shown(4, true);
        CHECK(shown(0, true) == person);  // the level helps computer players only
        for (int level = 0; level <= 4; ++level) {
            CAPTURE(level);
            const int help = level - 2;  // the fight counts it (ground::troop_block)
            const auto computer = shown(level, false);
            CHECK(computer[0] == person[0] + (id.empty() ? 0 : help));
            CHECK(computer[1] == person[1] + (id.empty() ? 0 : help));
        }
    }
}

TEST_CASE("battle repairs: the report of a raid tells the attackers' strength, too (#857)", "[tactical]") {
    for (const std::string& id : off_and("fix.ui.troop_numbers")) {
        CAPTURE(id);
        const auto strength = [&](int crew) {
            Battle t(id);
            RaidReport seen;
            t.b->combat().hooks.raid_report = [&](const RaidReport& r) { seen = r; };
            t.ships().w8(1, sf::crew_level, crew);
            t.ships().w8(2, sf::owner, t.ships().u8(1, sf::owner) == 0 ? 1 : 0);  // no raid on an own ship
            t.b->combat().resolve_raid(1, 2, 4);
            CHECK(seen.target == 2);
            CHECK((seen.bonus_b > -200 && seen.bonus_b < 200));  // signed, as in the original: no 65534
            return seen.bonus_a;
        };
        REQUIRE(strength(0).has_value() == !id.empty());
        if (!id.empty()) {
            CHECK(*strength(4) > *strength(0));
            CHECK(*strength(0) > -200);
        }
    }
}

TEST_CASE("battle repairs: defensive fire at a ship that turns does not ask where the picture stands (#1175)",
          "[tactical]") {
    for (const std::string& id : off_and("fix.combat.screen_independent_rules")) {
        CAPTURE(id);
        // Ship 2 turns between two ships with loaded beams; the picture shows it, or another part of the map.
        const auto turn = [&](int view_x, int view_y) {
            Battle t(id);
            t.arm(1, 0, 3, 4);
            t.arm(3, 0, 3, 4);
            t.place(1, 36, 30);
            t.place(2, 30, 30);
            t.place(3, 30, 38);
            t.ships().w8(1, sf::defence_range, 24);  // answers at once: the first shot moves the picture
            t.ships().w8(3, sf::defence_range, 3);   // answers now and then
            t.file.state.current = 2;
            t.file.state.view_x = view_x;
            t.file.state.view_y = view_y;
            Access::turn_to_face(*t.b, 2, 10, 30);
            CHECK(t.ships().u8(1, sf::weapon(0, sf::w_shots)) == 0);
            return t.file.state.combat.rng.seed();
        };
        // 1.31: after that shot the others look for the ship far away and throw no dice any more.
        CHECK((turn(20, 25) == turn(49, 50)) == !id.empty());
    }
}

TEST_CASE("battle repairs: a ship without a drive does not blow itself up (#1175)", "[tactical]") {
    for (const std::string& id : off_and("fix.combat.fast_ships_without_drive")) {
        CAPTURE(id);
        for (const int drive : {0, 2}) {
            CAPTURE(drive);
            Battle t(id);
            constexpr int kCampaignShip = 0x1E;
            t.ships().w16(1, kCampaignShip, 0);  // built by an empire
            t.ships().w8(1, sf::original_owner, t.ships().u8(1, sf::owner));
            t.ships().w8(1, sf::drive, drive);
            t.speed(1, 0);
            t.place(2, 33, 30);  // an enemy beside it: 40 percent a turn for a ship with a dead drive
            int blown = 0;
            for (int k = 0; k < 60; ++k) {
                blown += Access::self_destruct(*t.b, 1);
            }
            CHECK((blown > 0) == (drive != 0));
        }
    }
}

// ---- a battle by hand, order by order (#1518, #1609) ---------------------------------------------------------------
namespace {

// Everybody gives the orders by hand, the round begins and the first ship waits.
void all_by_hand(Battle& t) {
    RecordTable& P = t.file.state.combat.players;
    for (int p = 0; p < P.count(); ++p) {
        P.w8(p, pf::control, 0x64);
    }
    t.wait();
}

// The turn order without what stands behind its end mark; empty when the mark is lost.
std::vector<int> turn_order(const TacticalState& s) {
    std::vector<int> out;
    for (const std::int16_t entry : s.turn_list) {
        if (entry == kTurnListEnd) {
            return out;
        }
        out.push_back(entry);
    }
    return {};
}

// Stack m: fighters of ship `from` in flight to another stack.
void interceptors(Battle& t, int m, int from, int to_stack, int x, int y) {
    RecordTable& K = t.stacks();
    K.w16(m, mf::weapon, 31);
    K.w16(m, mf::owner, t.ships().u8(from, sf::owner));
    K.w16(m, mf::ship, from);
    K.w16(m, mf::target, to_stack);
    K.w8(m, mf::target_is_stack, 1);
    K.w16(m, mf::x, x);
    K.w16(m, mf::y, y);
    K.w16(m, mf::count, 4);
    K.w16(m, mf::flight, 400);
    K.w8(m, mf::speed, 20);
    K.w8(m, mf::shots, 4);
    K.w8(m, mf::state, 1);
}

// The bytes of one stack.
std::vector<std::uint8_t> stack_bytes(Battle& t, int m) {
    const auto r = t.stacks().record(m);
    return {r.begin(), r.end()};
}

}  // namespace

TEST_CASE("battle by hand: a click on a frozen ship takes no place behind the end of the turn order (#1620)",
          "[tactical]") {
    Battle t("");
    TacticalState& s = t.file.state;
    t.arm(1, 0, 3, 1);
    t.arm(3, 0, 3, 1);
    t.wait();
    REQUIRE(s.current == 1);
    t.ships().w8(3, sf::stasis_by, 2);
    s.turn_list.fill(kTurnListDone);  // as the start of a side's turn leaves it without the frozen ship
    s.turn_list[0] = 1;
    s.turn_list[1] = kTurnListEnd;
    s.turn_ptr = 0;
    CHECK(t.b->order_check({Kind::select, 3}) == TacticalRefusal::bad_target);
    CHECK(t.b->order({Kind::select, 3}) == TacticalRefusal::bad_target);
    CHECK(s.current == 1);
    CHECK(turn_order(s) == std::vector<int>{1});
    REQUIRE(t.b->order({Kind::done}) == TacticalRefusal::none);
    for (int k = 0; k < 20 && t.b->unsupported().empty(); ++k) {
        (void)t.b->step();
    }
    CHECK(t.b->unsupported().empty());  // else the program fights the battle once more by itself
}

// The original's own code with the same clicks (oracle, 2026-12-27): the ship without the device stands behind the end
// mark and takes orders; T and a click back are all right. DONE, WAIT and the last shot lead it out of its memory.
TEST_CASE("battle by hand: in the extra turn a ship without the time device can act (#1620)", "[tactical]") {
    for (const Kind way : {Kind::select, Kind::end_turn, Kind::done, Kind::wait, Kind::retreat, Kind::fire_ship}) {
        for (const bool frozen : {false, true}) {
            CAPTURE(way, frozen);
            Battle t("");
            TacticalState& s = t.file.state;
            t.special(1, 0x22);
            for (const int i : {1, 3}) {
                t.arm(i, 0, 3, 1);
            }
            t.wait();
            const int side = t.ships().u8(1, sf::owner);
            const int round = s.round;
            REQUIRE(t.b->order({Kind::done}) == TacticalRefusal::none);
            REQUIRE(t.b->order({Kind::done}) == TacticalRefusal::none);  // nobody has fired
            t.wait();
            REQUIRE(s.round == round);
            REQUIRE(turn_order(s) == std::vector<int>{1});  // the extra turn
            t.ships().w8(3, sf::stasis_by, frozen ? 2 : 0xFF);
            REQUIRE(t.b->order({Kind::select, 3}) == (frozen ? TacticalRefusal::bad_target : TacticalRefusal::none));
            CHECK(turn_order(s) == std::vector<int>{1});
            if (frozen) {
                CHECK(s.current == 1);
                continue;
            }
            CHECK(s.current == 3);
            CHECK(s.turn_ptr == 2);
            CHECK(s.turn_list[2] == 3);
            t.place(2, 36, 30);
            t.place(3, 30, 40);
            CHECK(t.b->order({Kind::fire_ship, 2}) == TacticalRefusal::none);
            CHECK(t.ships().u8(3, sf::weapon(0, sf::w_shots)) == 0);
            if (way == Kind::fire_ship) {  // spent: its last step ends its turn by itself
                int points = 0;
                do {  // just enough for one square ahead
                    t.ships().w16(3, sf::moves_left, ++points);
                    t.b->fill_grid(3);
                } while (points < 12 && t.b->order_check({Kind::move, 31, 40}) != TacticalRefusal::none);
                REQUIRE(t.b->order({Kind::move, 31, 40}) == TacticalRefusal::none);
            } else {
                REQUIRE(t.b->order({way, 1}) == TacticalRefusal::none);
            }
            REQUIRE(t.b->unsupported().empty());
            CHECK(turn_order(s) == std::vector<int>{1});
            if (way == Kind::end_turn) {
                CHECK_FALSE(t.b->waiting());
            } else {
                CHECK(s.current == 1);
                CHECK(t.b->waiting());
                CHECK(t.ships().u8(s.current, sf::owner) == side);
                REQUIRE(t.b->order({Kind::done}) == TacticalRefusal::none);
                CHECK_FALSE(t.b->waiting());  // as in the original: nobody of the list is left
            }
            for (int k = 0; k < 20; ++k) {
                (void)t.b->step();
            }
            CHECK(t.b->unsupported().empty());
        }
    }
}

TEST_CASE("battle by hand: a frozen ship takes a free place and gives it back (#1620)", "[tactical]") {
    Battle t("");
    TacticalState& s = t.file.state;
    t.arm(1, 0, 3, 1);
    t.arm(3, 0, 3, 1);
    t.wait();
    t.ships().w8(3, sf::stasis_by, 2);
    s.turn_list.fill(kTurnListDone);
    s.turn_list[1] = 1;
    s.turn_list[2] = kTurnListEnd;
    s.turn_ptr = 1;
    CHECK(t.b->order({Kind::select, 3}) == TacticalRefusal::none);
    (void)t.b->step();
    CHECK(s.current == 1);
    CHECK(turn_order(s) == std::vector<int>{-1, 1});
    CHECK(t.b->unsupported().empty());
}

TEST_CASE("battle by hand: many captures in one turn keep the turn order and its end (#1622)", "[tactical]") {
    Battle t("");
    TacticalState& s = t.file.state;
    t.wait();
    // A full battle with ship initiative: 198 ships, the first five are done and the sixth has its turn. Ship 2 is
    // taken again and again, which changes the list like any other capture.
    s.initiative = 1;
    s.turn_list.fill(kTurnListDone);
    std::vector<int> to_move;
    for (int k = 5; k < 198; ++k) {
        s.turn_list[static_cast<std::size_t>(k)] = static_cast<std::int16_t>(1000 + k);
        to_move.push_back(1000 + k);
    }
    s.turn_list[198] = kTurnListEnd;
    s.turn_ptr = 5;
    const std::uint32_t faults = t.b->faults();
    for (int taken = 1; taken <= 40; ++taken) {
        CAPTURE(taken);
        Access::take(*t.b, 2);
        const std::vector<int> order = turn_order(s);
        REQUIRE(order.size() == static_cast<std::size_t>(std::min(198 + taken, kTacticalTurnList - 1)));
        REQUIRE(s.turn_list.at(static_cast<std::size_t>(s.turn_ptr)) == 1005);  // still the same ship's turn
        std::vector<int> left;
        std::copy_if(order.begin(), order.end(), std::back_inserter(left), [](int e) { return e >= 0; });
        REQUIRE(left == to_move);
        REQUIRE(order.front() == kTurnListDone);
    }
    CHECK(t.b->faults() == faults);
    // Nobody is done yet and there is no room at all: the list stays as it is.
    for (int k = 0; k < kTacticalTurnList - 1; ++k) {
        s.turn_list[static_cast<std::size_t>(k)] = static_cast<std::int16_t>(1000 + k);
    }
    s.turn_list.back() = kTurnListEnd;
    const auto full = s.turn_list;
    const int place = s.turn_ptr;
    Access::take(*t.b, 2);
    CHECK(s.turn_list == full);
    CHECK(s.turn_ptr == place);
}

TEST_CASE("battle by hand: a captured ship is no choice for an empire that cannot use it (#1624)", "[tactical]") {
    for (const std::string& id : off_and("fix.combat.captured_ship_rests")) {
        for (const bool keeps : {false, true}) {
            CAPTURE(id, keeps);
            Battle t(id);
            TacticalState& s = t.file.state;
            t.arm(1, 0, 3, 1);
            t.arm(2, 0, 3, 1);
            t.arm(3, 0, 3, 1);
            t.wait();
            s.combat.players.w8(t.ships().u8(1, sf::owner), 0x8B8, keeps ? 1 : 0);
            Access::take(*t.b, 2);
            REQUIRE(t.ships().u8(2, sf::owner) == t.ships().u8(1, sf::owner));
            REQUIRE(t.ships().u8(2, sf::departed) == (keeps ? 0 : 1));
            const bool allowed = keeps || id.empty();
            CHECK(t.b->order({Kind::select, 2}) == (allowed ? TacticalRefusal::none : TacticalRefusal::bad_target));
            CHECK((s.current == 2) == allowed);
        }
    }
}

TEST_CASE("battle by hand: WAIT does not let a ship board twice (#1625)", "[tactical]") {
    for (const std::string& id : off_and("fix.combat.board_once")) {
        for (const Kind kind : {Kind::raid, Kind::capture}) {
            CAPTURE(id, kind);
            Battle t(id);
            t.arm(1, 0, 3, 1);
            t.arm(3, 0, 3, 1);
            t.place(2, 33, 30);
            t.speed(2, 0);
            t.ships().w8(2, sf::marines, 200);
            t.ships().w16(2, sf::drive_hp, 0);
            t.wait();
            REQUIRE(t.file.state.current == 1);
            const auto board = [&] { return t.b->order({kind, 2, 1}); };
            REQUIRE(t.b->order({Kind::board_mode}) == TacticalRefusal::none);
            REQUIRE(board() == TacticalRefusal::none);
            CHECK(t.b->order({Kind::board_mode}) == TacticalRefusal::board_already);  // the button knows it in 1.31
            REQUIRE(t.b->order({Kind::wait}) == TacticalRefusal::none);
            REQUIRE(t.file.state.current == 3);
            REQUIRE(t.b->order({Kind::board_mode}) == TacticalRefusal::none);
            REQUIRE(t.b->order({Kind::wait}) == TacticalRefusal::none);
            REQUIRE(t.file.state.current == 1);
            REQUIRE(t.file.state.boarding == 1);
            const int marines = t.ships().u8(1, sf::marines);
            const std::uint32_t seed = t.file.state.combat.rng.seed();
            CHECK(board() == (id.empty() ? TacticalRefusal::none : TacticalRefusal::board_already));
            CHECK((t.file.state.combat.rng.seed() == seed) == !id.empty());
            CHECK((t.ships().u8(1, sf::marines) == marines || id.empty()));
            CHECK(t.file.state.boarding == 0);
        }
    }
}

TEST_CASE("battle by hand: with ship initiative the end of the turn counts for the last ship (#1626)", "[tactical]") {
    for (const std::string& id : off_and("fix.combat.last_ship_ends_turn")) {
        CAPTURE(id);
        Battle t(id);
        TacticalState& s = t.file.state;
        s.initiative = 1;
        for (const int i : {1, 2, 3}) {
            t.arm(i, 0, 3, 1);
        }
        all_by_hand(t);
        REQUIRE(t.b->order({Kind::done}) == TacticalRefusal::none);
        REQUIRE(t.b->order({Kind::done}) == TacticalRefusal::none);
        const int last = s.current;
        const int round = s.round;
        REQUIRE(t.b->waiting());
        REQUIRE(t.b->order({Kind::wait}) == TacticalRefusal::none);
        CHECK(t.b->waiting());  // WAIT still comes back to it
        CHECK(s.current == last);
        REQUIRE(t.b->order({Kind::end_turn}) == TacticalRefusal::none);
        CHECK(t.b->waiting() == id.empty());
        for (int k = 0; k < 20 && !t.b->waiting(); ++k) {
            (void)t.b->step();
        }
        CHECK(s.round == round + (id.empty() ? 0 : 1));
        CHECK(t.b->unsupported().empty());
    }
}

TEST_CASE("battle by hand: with SCAN or BOARD lit nobody fires at missiles (#1628)", "[tactical]") {
    for (const std::string& id : off_and("fix.combat.modes_hold_fire")) {
        for (const Kind mode : {Kind::scan_mode, Kind::board_mode}) {
            CAPTURE(id, mode);
            Battle t(id);
            t.arm(1, 0, 3, 1);
            t.arm(3, 0, 3, 1);
            t.wait();
            REQUIRE(t.file.state.current == 1);
            t.missiles(2, 1, 60);
            REQUIRE(t.b->order({mode}) == TacticalRefusal::none);
            CHECK(t.b->order({Kind::fire_stack, 0}) ==
                  (id.empty() ? TacticalRefusal::none : TacticalRefusal::wrong_mode));
            CHECK(t.ships().u8(1, sf::weapon(0, sf::w_shots)) == (id.empty() ? 0 : 1));
            if (!id.empty()) {
                REQUIRE(t.b->order({mode}) == TacticalRefusal::none);  // off again
                CHECK(t.b->order({Kind::fire_stack, 0}) == TacticalRefusal::none);
                CHECK(t.ships().u8(1, sf::weapon(0, sf::w_shots)) == 0);
            }
        }
    }
}

TEST_CASE("battle by hand: fighters after missiles follow no ship of the same number (#1630)", "[tactical]") {
    for (const std::string& id : off_and("fix.combat.fighters_own_target")) {
        CAPTURE(id);
        for (const int way : {0, 1, 2, 3}) {  // turning, flying, turning to leave, hiding again
            CAPTURE(way);
            Battle t(id);
            t.arm(1, 0, 3, 1);
            t.wait();
            t.missiles(2, 3, 200);
            for (int k = 0; k < kCombatStackRecord; ++k) {  // the missiles are stack 1, far from ship 1
                t.stacks().w8(1, k, t.stacks().u8(0, k));
            }
            t.stacks().w16(0, mf::weapon, 0);
            interceptors(t, 4, 3, 1, 900, 900);
            const std::vector<std::uint8_t> before = stack_bytes(t, 4);
            if (way == 0) {
                Access::turn_to_face(*t.b, 1, 30, 60);
            } else if (way == 1) {
                t.b->fill_grid(1);
                Access::move_ship(*t.b, 1, 34, 30);
            } else if (way == 2) {
                t.place(1, 30, 30, t.ships().u8(1, sf::owner) == t.file.state.combat.attacker_player ? 0 : 8);
                t.ships().w8(1, sf::retreating, 1);
                Access::turn_start(*t.b, 1);
            } else {
                t.ships().w8(1, sf::cloak_state, 7);
                t.stacks().w16(1, mf::flight, 0);  // the missiles do not fly at the end of this turn
                REQUIRE(t.b->order({Kind::end_turn}) == TacticalRefusal::none);
                (void)t.b->step();
                REQUIRE(t.ships().u8(1, sf::cloak_state) == 4);
            }
            REQUIRE(t.b->unsupported().empty());
            CHECK((stack_bytes(t, 4) == before) == !id.empty());
        }
    }
}

TEST_CASE("battle by hand: no fighters start at missiles the volley has shot down (#1631)", "[tactical]") {
    for (const std::string& id : off_and("fix.combat.fighters_own_target")) {
        CAPTURE(id);
        int all_down = 0;
        int one_left = 0;
        for (std::uint32_t seed = 1; seed <= 60; ++seed) {
            Battle t(id);
            t.arm(1, 0, 3, 1);
            t.arm(1, 1, 3, 1);
            t.arm(1, 2, 31, 1, 2);
            t.wait();
            t.ships().w16(1, sf::beam_attack, seed % 2 == 0 ? 200 : 0);  // surely both, or one of them now and then
            t.missiles(2, 1, 60, 2);
            t.file.state.combat.rng.set_seed(seed * 7919U);
            const int ammo = t.ships().i16(1, sf::weapon(2, sf::w_ammo));
            REQUIRE(t.b->order({Kind::fire_stack, 0}) == TacticalRefusal::none);
            const RecordTable& K = t.stacks();
            const bool launched = t.ships().i16(1, sf::weapon(2, sf::w_ammo)) != ammo;
            CHECK(t.ships().u8(1, sf::weapon(0, sf::w_shots)) == 0);
            CHECK(t.ships().u8(1, sf::weapon(1, sf::w_shots)) == 0);
            bool missiles = false;
            for (int m = 0; m < kTacticalStacks; ++m) {
                missiles = missiles || K.i16(m, mf::weapon) == 14;
                const bool itself =
                    K.i16(m, mf::weapon) > 0 && K.u8(m, mf::target_is_stack) != 0 && K.i16(m, mf::target) == m;
                CHECK((!itself || id.empty()));
                all_down += itself ? 1 : 0;
            }
            if (!id.empty()) {
                // The fighters may shoot down the last missile themselves on their first steps.
                CHECK((launched || t.ships().u8(1, sf::weapon(2, sf::w_shots)) == 1));
                CHECK((launched || !missiles));
                all_down += launched ? 0 : 1;
            }
            one_left += launched && missiles ? 1 : 0;
        }
        CHECK(all_down > 0);
        CHECK(one_left > 0);
    }
}

// Found by the random battles: fighters that have struck in this turn and are sent home stand at their point of aim,
// which 1.31 puts right of the ship's middle. The original's loop never ends there (oracle, 2026-12-27); a guard in
// both modes.
TEST_CASE("battle by hand: fighters that wait beside their ship do not stop the battle (#1670)", "[tactical]") {
    for (const std::string& id : off_and("fix.combat.fighter_aim_point")) {
        for (const int state : {0, 1}) {  // struck in this turn already, or not
            CAPTURE(id, state);
            Battle t(id);
            t.wait();
            t.missiles(1, 1, 14, 4);  // half the hit radius of a ship of class 3
            RecordTable& K = t.stacks();
            K.w16(0, mf::weapon, 31);
            K.w8(0, mf::speed, 20);
            K.w8(0, mf::shots, 3);
            K.w8(0, mf::state, state);
            Access::move_stacks(*t.b, t.ships().u8(1, sf::owner));
            CHECK(t.b->unsupported().empty());
            CHECK((K.i16(0, mf::weapon) == 31) == (state == 0));  // home, or still beside it until the next turn
        }
    }
}

TEST_CASE("battle by hand: the missile warning of a turn is only a trial (#1632)", "[tactical]") {
    // Missiles follow ship 1, fighters of ship 3 follow the missiles.
    const auto turned = [](const std::string& id, int dx, int steps) {
        auto t = std::make_unique<Battle>(id);
        t->arm(1, 0, 3, 1);
        t->wait();
        REQUIRE(t->file.state.current == 1);
        t->file.state.impact_test = 1;
        t->speed(1, 40);
        t->missiles(2, 1, dx);
        const int y = t->stacks().i16(0, mf::y);
        interceptors(*t, 2, 3, 0, t->stacks().i16(0, mf::x) + 200, y);
        REQUIRE(t->b->order({Kind::turn, 30 + steps, 60}) == TacticalRefusal::none);
        return t;
    };
    // Nothing hits: the same as without the warning, every stack and the random state.
    const auto with = turned("fix.combat.turn_missile_warning", 700, 0);
    const auto without = turned("", 700, 0);
    CHECK(with->file.state.step_word == 0);
    CHECK(with->ships().u8(1, 0x23) == without->ships().u8(1, 0x23));
    CHECK(with->stacks().bytes() == without->stacks().bytes());
    CHECK(with->file.state.combat.rng.seed() == without->file.state.combat.rng.seed());
    // The very first step would hit: the ship does not turn, and nobody has flown or fought.
    Battle still("fix.combat.turn_missile_warning");
    still.arm(1, 0, 3, 1);
    still.wait();
    still.file.state.impact_test = 1;
    still.missiles(2, 1, 32);
    interceptors(still, 2, 3, 0, still.stacks().i16(0, mf::x) + 30, still.stacks().i16(0, mf::y));
    const auto stacks = still.stacks().bytes();
    const std::uint32_t seed = still.file.state.combat.rng.seed();
    REQUIRE(still.b->order({Kind::turn, 30, 60}) == TacticalRefusal::none);
    REQUIRE(still.file.state.step_word == 1);
    REQUIRE(still.ships().u8(1, 0x23) == 0);
    CHECK(still.stacks().bytes() == stacks);
    CHECK(still.file.state.combat.rng.seed() == seed);
}

TEST_CASE("battle by hand: the trial of a flight moves the fighters behind the missiles only with 1.31 (#1630)",
          "[tactical]") {
    for (const std::string& id : off_and("fix.combat.fighters_own_target")) {
        CAPTURE(id);
        const auto flown = [&](int warning) {
            Battle t(id);
            t.arm(1, 0, 3, 1);
            t.wait();
            t.file.state.impact_test = warning;
            t.speed(1, 40);
            t.missiles(2, 1, 700);
            interceptors(t, 2, 3, 0, t.stacks().i16(0, mf::x) + 300, t.stacks().i16(0, mf::y));
            t.b->fill_grid(1);
            REQUIRE(t.b->order({Kind::move, 34, 30}) == TacticalRefusal::none);
            REQUIRE(t.ships().u8(1, sf::grid_x) == 34);
            return stack_bytes(t, 2);
        };
        CHECK((flown(1) == flown(0)) == !id.empty());
    }
}

// Torpedoes with more and more loss fly side by side, square by square and over several rounds (#3035).
TEST_CASE("weapon mods: a higher torpedo loss never makes a torpedo stronger or lets it fly farther (#3035)",
          "[tactical][weapon-mods]") {
    Battle t("");
    auto& k = t.stacks();
    auto& combat = Access::combat(*t.b);
    // What it would do at a hit after each square; the end of the list = it is gone.
    const auto fly = [&](int loss) {
        t.rules.torpedo_loss[0] = loss;
        t.missiles(1, 2, 600, 1);
        constexpr int kHalfMore = 0x4000;
        k.w16(0, mf::weapon, 20);
        k.w16(0, mf::mods, kHalfMore);
        k.w8(0, mf::shots, 0);
        const int owner = k.i16(0, mf::owner);
        t.file.state.combat.set_ordnance(owner, 100);
        REQUIRE(combat.missile_start_damage(20, kHalfMore, owner) == 180);
        const int speed = combat.missile_speed(20, kHalfMore, owner);
        k.w8(0, mf::speed, speed);
        k.w16(0, mf::flight, speed * 20);
        std::vector<int> left;
        for (int square = 0; square < 60; ++square) {
            if (k.i16(0, mf::flight) == 0) {  // the next round, as move_stacks() and round_begin() do it
                k.w8(0, mf::shots, k.u8(0, mf::shots) + 1);
                k.w16(0, mf::flight, speed * 20);
            }
            Access::stack_step(*t.b, 0, k.i16(0, mf::x) - 1000, k.i16(0, mf::y), 20);
            if (k.i16(0, mf::weapon) == 0) {
                break;
            }
            left.push_back(combat.missile_damage_per_hit(0));
            k.w16(0, mf::count, 1);
        }
        return left;
    };
    std::vector<int> before = fly(4);
    for (const int loss : {5, 6, 20}) {
        CAPTURE(loss);
        const std::vector<int> now = fly(loss);
        CHECK(now.size() <= before.size());
        for (std::size_t square = 0; square < std::min(now.size(), before.size()); ++square) {
            CAPTURE(square);
            CHECK(now[square] <= before[square]);
        }
        before = now;
    }
    CHECK(fly(5).size() == 35);  // the original's: nothing is left after 36 squares
}

TEST_CASE("weapon mods: the forecast of a modded torpedo is the most it can do, the computer takes the middle (#3035)",
          "[tactical][weapon-mods]") {
    Battle t("");
    const int launch = t.b->shot_forecast(1, 20, 0, -1, false).high;
    REQUIRE(launch > 30);
    // In the first range band the near end is the first square, and the last square costs nothing.
    t.rules.torpedo_loss[0] = 100;
    for (const int squares : {1, 2, 3, 4, 5}) {
        CAPTURE(squares);
        t.place(2, t.ships().u8(1, sf::grid_x) + squares, t.ships().u8(1, sf::grid_y));
        CHECK(t.b->shot_forecast(1, 20, 0, 2, false).high == launch);
    }
    t.place(2, t.ships().u8(1, sf::grid_x) + 12, t.ships().u8(1, sf::grid_y));
    t.rules.torpedo_loss[0] = 6;
    const int farther = t.b->shot_forecast(1, 20, 0, 2, false).high;
    CHECK(farther < launch);
    CHECK(farther > launch - 12);
    // The computer player: two squares on the way in the first band, one of them counts.
    t.ships().w16(2, sf::missile_defence, 0);
    t.arm(1, 0, 20, 1, 0);
    t.file.state.combat.set_ordnance(t.ships().u8(1, sf::owner), 100);
    t.rules.torpedo_loss[0] = 5;
    const int standard = Access::expected_slot(*t.b, 1, 2, 1);
    t.rules.torpedo_loss[0] = 30;
    CHECK(standard - Access::expected_slot(*t.b, 1, 2, 1) == 25);
}
