// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The repairs of faults of damage and special weapons (#744 to #765, docs/re/original-bugs.md 2.6) on invented battles.
// Every test shows what the original does without the switch and the repaired rule with it.
#include "openmoo2/sim/damage_fixes.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/sim/tactical.hpp"
#include "openmoo2/sim/tactical_moves.hpp"
#include "tactical_cases.inc"
#include "tactical_test_access.hpp"

using namespace openmoo2;
using namespace openmoo2::sim;
using Order = TacticalOrder::Kind;
using Refusal = TacticalRefusal;
using Access = TacticalTestAccess;

namespace {

constexpr int kMe = 1, kFoe = 2, kOther = 3;  // records: kFoe is on the other side
constexpr int kShuttles = 0x1C;
constexpr int kBeam = 3, kStrongBeam = 9, kFighters = 0x1F, kFreeze = 0x20, kTrap = 0x25, kStrongest = 0x26;

template <class T>
T classic_rules() {
    const auto file =
        content::load_rule_set(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules", content::kClassicRuleSet);
    REQUIRE(file.has_value());
    const auto rules = T::from_rule_file(*file);
    REQUIRE(rules.has_value());
    return *rules;
}

// Three ships without weapons and devices in open space; `id` is the switch in use (empty: the original's rules).
class Arena {
public:
    explicit Arena(const std::string& id) : combat_(classic_rules<CombatRules>()) {
        static const auto tactical = classic_rules<TacticalRules>();
        auto parsed = parse_tactical_state(tactical_cases::kBattles[0].state);
        REQUIRE(parsed.has_value());
        file_ = std::move(*parsed);
        file_.pictures = {{{240, 8}, {240, 8}, {160, 10}, {240, 12}, {240, 20}}};
        TacticalState& s = file_.state;
        REQUIRE(s.combat.count == 4);
        s.initiative = s.fast_forward = s.super_fast = s.impact_test = s.ai_retreat = 0;
        s.effects = 1;
        for (int i = 1; i < s.combat.count; ++i) {
            strip(i);
        }
        for (int m = 0; m < kTacticalStacks; ++m) {
            stacks().w16(m, mf::weapon, 0);
        }
        const std::vector<std::string> on{id};
        combat_.fixes = damage_fixes_from(on);
        battle_ = std::make_unique<TacticalBattle>(s, combat_, tactical, file_.pictures, tactical_options_from(on));
        put(kMe, 30, 30);
        put(kFoe, 60, 30);
        put(kOther, 5, 60);
    }
    TacticalBattle& battle() { return *battle_; }
    Combat& combat() { return battle_->combat(); }
    TacticalState& state() { return file_.state; }
    RecordTable& ships() { return file_.state.combat.ships; }
    RecordTable& stacks() { return file_.state.combat.stacks; }
    void put(int i, int x, int y) {
        ships().w8(i, sf::grid_x, x);
        ships().w8(i, sf::grid_y, y);
    }
    void speed(int i, int v) {
        ships().w8(i, sf::base_speed, v);
        for (const int field : {sf::speed, sf::moves_left}) {
            ships().w16(i, field, v);
        }
    }
    void weapon(int i, int slot, int id, int units) {
        RecordTable& S = ships();
        S.w16(i, sf::weapon(slot, sf::w_id), id);
        S.w16(i, sf::weapon(slot, sf::w_mods), 0);
        S.w16(i, sf::weapon(slot, sf::w_ammo), id == kFighters ? 1 : 100);
        S.w8(i, sf::weapon(slot, sf::w_arc), 15);
        S.w8(i, sf::weapon(slot, sf::w_state), 1);
        S.w8(i, sf::weapon(slot, sf::w_fired), 0);
        for (const int field : {sf::w_count, sf::w_shots}) {
            S.w8(i, sf::weapon(slot, field), units);
        }
        S.w16(i, sf::weapon_unit_hp + 2 * slot, 10);
        S.w16(i, sf::weapon_hp + 2 * slot, 10 * units);
        S.w16(i, 0xCE + 2 * slot, 10 * units);  // full points
    }
    // Device number `bit`, the only one of the ship unless `slot` counts on.
    void device(int i, int bit, int points = 10, int slot = 0) {
        RecordTable& S = ships();
        S.w8(i, sf::specials + bit / 8, S.u8(i, sf::specials + bit / 8) | 1 << (bit % 8));
        S.w16(i, sf::special_hp + 2 * slot, points);
        S.w16(i, 0xEE + 2 * slot, points);
    }
    // A stack of `units` from ship `from` to ship `to`.
    void stack(int id, int from, int to, int units) {
        RecordTable& K = stacks();
        K.w16(0, mf::weapon, id);
        K.w16(0, mf::owner, ships().u8(from, sf::owner));
        K.w16(0, mf::ship, from);
        K.w16(0, mf::target, to);
        K.w16(0, mf::count, units);
        K.w16(0, mf::x, ships().u8(to, sf::grid_x) * 20);
        K.w16(0, mf::y, ships().u8(to, sf::grid_y) * 20);
        for (const int field : {mf::partial, mf::mods}) {
            K.w16(0, field, 0);
        }
        K.w16(0, mf::flight, 2000);
        K.w8(0, mf::target_is_stack, 0);
        K.w8(0, mf::speed, 12);
        K.w8(0, mf::shots, 4);
        K.w8(0, mf::state, 1);
    }
    // A person plays the side of kMe; goes on until kMe waits for its orders.
    void my_turn() {
        TacticalState& s = state();
        s.combat.players.w8(ships().u8(kMe, sf::owner), pf::control, 0x64);
        s.auto_attacker = s.auto_defender = 0;
        for (int k = 0; k < 500; ++k) {
            const auto step = battle_->step();
            REQUIRE(battle_->unsupported().empty());
            if (step == TacticalBattle::Step::waiting) {
                if (s.current == kMe) {
                    return;
                }
                REQUIRE(give_order(*battle_, {Order::done}) == Refusal::none);
            }
        }
        FAIL("the ship never waits");
    }
    // Hits ship i until `done`; hull and drive hold.
    template <class F>
    void hit_until(int i, F done) {
        for (int k = 0; k < 5000 && !done(); ++k) {
            (void)combat().ship_damage(i, 6, 0, 0, 0, 0, 0, 0);
            ships().w16(i, sf::structure_damage, 0);
            ships().w16(i, sf::drive_hp, 100);
        }
        REQUIRE(done());
    }

private:
    void strip(int i) {
        RecordTable& S = ships();
        for (int k = 0; k < 8; ++k) {
            weapon(i, k, 0, 0);
            S.w16(i, sf::special_hp + 2 * k, 0);
            S.w16(i, 0xEE + 2 * k, 0);
            S.w8(i, 0xB8 + k, 1);
        }
        for (int k = 0; k < 5; ++k) {
            S.w8(i, sf::specials + k, 0);
            S.w8(i, sf::damaged_specials + k, 0);
        }
        for (const int field : {sf::cloak_state, sf::cloak_state + 1, sf::removed, sf::departed, sf::flag_48,
                                sf::flag_49, sf::retreating, sf::vortex_turns, sf::shield_type, 0x23}) {
            S.w8(i, field, 0);
        }
        for (const int field : {sf::stasis_by, sf::black_hole_by, sf::tractor_target}) {
            S.w8(i, field, 0xFF);
        }
        for (const int field :
             {sf::structure_damage, sf::armour, sf::shield_hp, sf::shield_hp_max, sf::shield_max, sf::shield_facing,
              sf::shield_facing + 2, sf::shield_facing + 4, sf::shield_facing + 6, sf::computer_hp, sf::computer_max}) {
            S.w16(i, field, 0);
        }
        S.w16(i, sf::leader, -1);
        S.w16(i, sf::structure_max, 500);
        S.w8(i, sf::hull_class, 3);
        S.w8(i, sf::drive, 2);
        S.w16(i, sf::drive_max, 100);
        S.w16(i, sf::drive_hp, 100);
        S.w8(i, sf::marines, 20);
        speed(i, 12);
    }

    TacticalFile file_;
    CombatRules combat_;
    std::unique_ptr<TacticalBattle> battle_;
};

// Runs `check(arena id, repaired)` with the original's rules and with the switch.
template <class F>
void both(const std::string& id, F check) {
    for (const bool repaired : {false, true}) {
        CAPTURE(id, repaired);
        check(repaired ? id : std::string{}, repaired);
    }
}

}  // namespace

TEST_CASE("damage repairs: a repaired weapon, device and shield work again in a played battle (#749, #750, #751)",
          "[tactical]") {
    both("fix.combat.repaired_parts_work", [](const std::string& id, bool repaired) {
        int weapons = 0;
        int devices = 0;
        int shields = 0;
        // Both sides fight by themselves; nothing is set by hand after the start.
        for (std::uint32_t seed = 1; seed <= 25; ++seed) {
            Arena a(id);
            TacticalState& s = a.state();
            s.combat.rng.set_seed(seed * 7919);
            s.auto_attacker = s.auto_defender = 1;
            RecordTable& S = a.ships();
            // Two ships with strong guns against one that repairs its hull faster than they break it, not its systems.
            a.weapon(kMe, 0, kStrongBeam, 25);
            a.weapon(kOther, 0, kStrongBeam, 25);
            a.device(kFoe, 3, 4);
            a.device(kFoe, 29, 4, 1);
            a.weapon(kFoe, 0, kBeam, 6);
            a.weapon(kFoe, 1, kBeam, 6);
            S.w16(kFoe, sf::structure_max, 3000);
            S.w8(kFoe, sf::shield_type, 1);
            S.w16(kFoe, sf::shield_hp, 6);
            S.w16(kFoe, sf::shield_hp_max, 6);
            S.w16(kFoe, sf::shield_max, a.combat().shield_strength(kFoe));
            a.put(kFoe, 38, 30);
            a.put(kOther, 30, 36);
            for (int k = 0; k < 400; ++k) {
                if (a.battle().step() == TacticalBattle::Step::round_over && a.battle().round_result() != 0) {
                    break;
                }
                REQUIRE(a.battle().unsupported().empty());
                for (int slot = 0; slot < 2; ++slot) {
                    const int points = S.i16(kFoe, sf::weapon_hp + 2 * slot);
                    weapons += S.u8(kFoe, sf::weapon(slot, sf::w_count)) != (points + 9) / 10 ? 1 : 0;
                }
                const bool marked = (S.u8(kFoe, sf::damaged_specials + 3) & 0x20) != 0;  // device 29
                devices += marked && S.i16(kFoe, sf::special_hp + 2) == 4 ? 1 : 0;
                shields += S.i16(kFoe, sf::shield_hp) > 0 && S.i16(kFoe, sf::shield_max) == 0 ? 1 : 0;
            }
        }
        CAPTURE(weapons, devices, shields);
        CHECK((weapons == 0) == repaired);
        CHECK((devices == 0) == repaired);
        CHECK((shields == 0) == repaired);
    });
}

TEST_CASE("damage repairs: a ship is seen once its hiding device breaks (#752)", "[tactical]") {
    both("fix.combat.broken_cloak", [](const std::string& id, bool repaired) {
        for (const auto& [device, state] : {std::pair{6, 1}, std::pair{23, 4}}) {
            CAPTURE(device);
            Arena a(id);
            RecordTable& S = a.ships();
            a.device(kFoe, device);
            S.w8(kFoe, sf::cloak_state, state);
            S.w8(kFoe, sf::cloak_state + 1, 10);
            a.hit_until(kFoe, [&] { return a.combat().has_special(kFoe, device) == 0; });
            CHECK(S.u8(kFoe, sf::cloak_state) == (repaired ? 0 : state));
            // The next turn does not hide it either.
            Access::turn_begins(a.battle(), kFoe);
            CHECK((S.u8(kFoe, sf::cloak_state) == 0) == repaired);
        }
    });
}

TEST_CASE("damage repairs: a repaired hiding device hides the ship again (#752, #749)", "[tactical]") {
    Arena a("fix.combat.broken_cloak");
    CombatRules rules = classic_rules<CombatRules>();
    rules.fixes =
        damage_fixes_from(std::vector<std::string>{"fix.combat.broken_cloak", "fix.combat.repaired_parts_work"});
    Combat c(a.state().combat, rules);
    a.device(kFoe, 6);
    a.ships().w8(kFoe, sf::damaged_specials, 1 << 6);
    c.parts_repaired(kFoe, c.weapon_points(kFoe));
    CHECK(c.has_special(kFoe, 6) != 0);
    CHECK(a.ships().u8(kFoe, sf::cloak_state) == 2);  // as after a shot
}

TEST_CASE("damage repairs: nobody boards or blasts a fully hidden ship (#753)", "[tactical]") {
    both("fix.combat.hidden_ship_untouchable", [](const std::string& id, bool repaired) {
        Arena a(id);
        a.device(kFoe, 23);
        a.ships().w8(kFoe, sf::cloak_state, 4);
        a.ships().w8(kFoe, sf::cloak_state + 1, 10);
        a.put(kFoe, 34, 30);
        a.ships().w16(kFoe, sf::structure_max, 30000);
        Access::blast(a.battle(), kMe, 0, 20);
        CHECK((a.ships().i16(kFoe, sf::structure_damage) == 0) == repaired);

        a.speed(kFoe, 0);
        a.my_turn();
        REQUIRE(give_order(a.battle(), {Order::board_mode}) == Refusal::none);
        CHECK(a.battle().order_check({Order::capture, kFoe, 5}) == (repaired ? Refusal::board_hidden : Refusal::none));
    });
}

TEST_CASE("damage repairs: a frozen ship is out of the battle (#754)", "[tactical]") {
    both("fix.combat.frozen_ship_out", [](const std::string& id, bool repaired) {
        Arena a(id);
        const int me = a.ships().u8(kMe, sf::owner);
        const int foe = a.ships().u8(kFoe, sf::owner);
        a.device(kFoe, 37);
        a.device(kFoe, 38, 10, 1);
        a.weapon(kMe, 0, kFreeze, 1);
        CHECK(Access::retreat_blocked(a.battle(), me) == 1);
        CHECK(a.combat().fleet_defence_bonus(foe, 1).second == 70);
        a.ships().w8(kFoe, sf::stasis_by, kMe);
        CHECK(Access::retreat_blocked(a.battle(), me) == (repaired ? 0 : 1));
        CHECK(a.combat().fleet_defence_bonus(foe, 1).second == (repaired ? 0 : 70));

        a.put(kFoe, 34, 30);
        a.speed(kFoe, 0);
        a.my_turn();
        REQUIRE(give_order(a.battle(), {Order::board_mode}) == Refusal::none);
        CHECK(a.battle().order_check({Order::capture, kFoe, 5}) == (repaired ? Refusal::board_frozen : Refusal::none));
    });
}

TEST_CASE("damage repairs: one of two holding weapons still holds one ship (#755)", "[tactical]") {
    both("fix.combat.frozen_ship_out", [](const std::string& id, bool repaired) {
        for (const int weapon : {kFreeze, kTrap}) {
            CAPTURE(weapon);
            const int field = weapon == kFreeze ? sf::stasis_by : sf::black_hole_by;
            Arena a(id);
            a.weapon(kMe, 0, weapon, 1);
            a.weapon(kMe, 1, weapon, 1);
            for (const int victim : {kFoe, kOther}) {
                a.ships().w8(victim, field, kMe);
                a.ships().w8(victim, sf::vortex_turns, weapon == kTrap ? 3 : 0);
            }
            const auto units = [&] {
                return a.ships().u8(kMe, sf::weapon(0, sf::w_count)) + a.ships().u8(kMe, sf::weapon(1, sf::w_count));
            };
            const auto held = [&] {
                return (a.ships().u8(kFoe, field) == kMe ? 1 : 0) + (a.ships().u8(kOther, field) == kMe ? 1 : 0);
            };
            a.hit_until(kMe, [&] { return units() == 1; });
            CHECK(held() == (repaired ? 1 : 0));
            a.hit_until(kMe, [&] { return units() == 0; });
            CHECK(held() == 0);
        }
    });
}

TEST_CASE("damage repairs: a shot uses one trap or one strongest weapon (#757)", "[tactical]") {
    both("opt.combat.one_shot_each", [](const std::string& id, bool repaired) {
        for (const int weapon : {kTrap, kStrongest}) {
            CAPTURE(weapon);
            Arena a(id);
            a.ships().w16(kFoe, sf::structure_max, 30000);
            a.put(kFoe, 34, 30);
            a.weapon(kMe, 0, weapon, 3);
            Access::fire_ship(a.battle(), kMe, kFoe);
            CHECK(a.ships().u8(kMe, sf::weapon(0, sf::w_shots)) == (repaired ? 2 : 0));
        }
        // The two left over take another ship.
        Arena a(id);
        a.put(kFoe, 34, 30);
        a.put(kOther, 30, 34);
        a.ships().w8(kOther, sf::owner, a.ships().u8(kFoe, sf::owner));
        a.weapon(kMe, 0, kTrap, 2);
        Access::fire_ship(a.battle(), kMe, kFoe);
        Access::fire_ship(a.battle(), kMe, kOther);
        CHECK(a.ships().u8(kFoe, sf::black_hole_by) == kMe);
        CHECK((a.ships().u8(kOther, sf::black_hole_by) == kMe) == repaired);
    });
}

TEST_CASE("damage repairs: the missile field takes half of a salvo (#758)", "[tactical]") {
    both("fix.combat.missile_field_share", [](const std::string& id, bool repaired) {
        Arena a(id);
        int left = 0;
        constexpr int kSalvos = 1000;
        for (int k = 0; k < kSalvos; ++k) {
            a.stack(14, kMe, kFoe, 10);
            a.combat().thin_out_stack(0);
            left += a.stacks().i16(0, mf::count);
        }
        const int stopped = 100 - left * 100 / (kSalvos * 10);  // percent
        CAPTURE(stopped);
        CHECK(stopped >= (repaired ? 47 : 30));
        CHECK(stopped <= (repaired ? 53 : 38));
    });
}

TEST_CASE("damage repairs: a fighter beam keeps to the maximum of its weapon (#761)", "[tactical]") {
    int most[2] = {0, 0};
    both("fix.combat.fighter_beam_maximum", [&](const std::string& id, bool repaired) {
        Arena a(id);
        a.state().combat.fighter_beam_weapon.fill(kBeam);
        a.ships().w16(kFoe, sf::beam_defence, -200);  // always a full hit
        for (int k = 0; k < 200; ++k) {
            a.stack(kFighters, kMe, kFoe, 1);
            most[repaired ? 1 : 0] = std::max(most[repaired ? 1 : 0], a.combat().fighter_beam(0, 0, 0).first);
        }
    });
    CHECK(most[1] > 0);
    CHECK(most[0] == most[1] + 1);
}

TEST_CASE("damage repairs: bays keep every fighter that comes home (#762)", "[tactical]") {
    both("fix.combat.fighters_reload", [](const std::string& id, bool repaired) {
        Arena a(id);
        RecordTable& S = a.ships();
        a.weapon(kMe, 0, kFighters, 3);
        S.w16(kMe, sf::weapon(0, sf::w_ammo), 0);
        a.stack(kFighters, kMe, kMe, 11);
        a.combat().fighters_home(0);
        a.stacks().w16(0, mf::weapon, 0);
        CHECK(S.u8(kMe, sf::weapon(0, sf::w_count)) == (repaired ? 3 : 2));
        // What the screens tell (#1152): 1.31 has two full bays, the repair eleven of twelve.
        const HangarLoad bays = hangar_load(a.state().combat, kMe, 0);
        CHECK(bays.aboard == (repaired ? 11 : 8));
        CHECK(bays.full() == !repaired);
        // The next start: eleven instead of eight.
        Access::turn_begins(a.battle(), kMe);
        Access::fire_ship(a.battle(), kMe, kFoe);
        CHECK(hangar_load(a.state().combat, kMe, 0).full());  // nothing is left to remember
        int out = 0;
        for (int m = 0; m < kTacticalStacks; ++m) {
            out += a.stacks().i16(m, mf::weapon) == kFighters ? a.stacks().i16(m, mf::count) : 0;
        }
        CHECK(out == (repaired ? 11 : 8));
    });
}

TEST_CASE("damage repairs: the computer counts only the fighters that are aboard (#1245)", "[tactical]") {
    // Three bays of which one is full: as strong as a ship with one bay.
    const auto strength = [](int bays, int aboard) {
        Arena a("fix.combat.fighters_reload");
        a.weapon(kMe, 0, kFighters, bays);
        a.state().combat.fighters_aboard[{kMe, 0}] = aboard;
        return Access::stack_strength(a.battle(), a.ships().u8(kMe, sf::owner));
    };
    CHECK(strength(3, 4) == strength(1, 4));
    CHECK(strength(3, 12) != strength(1, 4));
}

TEST_CASE("damage repairs: fighters stay with their side when their carrier is taken (#763)", "[tactical]") {
    both("fix.combat.captured_carrier_fighters", [](const std::string& id, bool repaired) {
        const auto taken = [&](Arena& a) {
            REQUIRE(a.ships().u8(kOther, sf::owner) == a.ships().u8(kMe, sf::owner));
            a.stack(kFighters, kMe, 0, 8);                                 // their target is lost
            a.stacks().w16(0, mf::x, a.ships().u8(kMe, sf::grid_x) * 20);  // near their carrier
            a.stacks().w16(0, mf::y, a.ships().u8(kMe, sf::grid_y) * 20);
            a.ships().w8(kMe, sf::owner, a.ships().u8(kFoe, sf::owner));
        };
        {
            Arena a(id);
            taken(a);
            Access::new_target(a.battle(), 0);
            // Not their old ship, although it is nearer: a stack that flies to its launcher lands there.
            CHECK(a.stacks().i16(0, mf::target) == (repaired ? kFoe : kOther));
        }
        {
            Arena a(id);
            taken(a);
            a.ships().w8(kFoe, sf::removed, 5);
            Access::new_target(a.battle(), 0);
            CHECK((a.stacks().i16(0, mf::weapon) == 0) == repaired);  // nobody left to fight
        }
    });
}

TEST_CASE("damage repairs: nobody shoots at loyal fighters of the own side (#763)", "[tactical]") {
    both("fix.combat.captured_carrier_fighters", [](const std::string& id, bool repaired) {
        Arena a(id);
        a.stack(kFighters, kMe, kFoe, 8);
        a.ships().w8(kMe, sf::owner,
                     a.ships().u8(kFoe, sf::owner));  // taken; the fighters belong to the side of kOther
        a.put(kFoe, 30, 40);
        a.put(kOther, 34, 40);
        a.stacks().w16(0, mf::x, 32 * 20);
        a.stacks().w16(0, mf::y, 41 * 20);
        a.weapon(kFoe, 0, kBeam, 10);
        a.weapon(kOther, 0, kBeam, 10);
        a.state().combat.fighter_beam_weapon.fill(kStrongBeam);  // else they are no danger, and nobody shoots at them
        CHECK(Access::stack_aimed_at(a.battle(), kOther) == (repaired ? -1 : 0));
        CHECK(Access::stack_aimed_at(a.battle(), kFoe) == (repaired ? 0 : -1));
    });
}

TEST_CASE("damage repairs: a beam at loyal fighters meets the defence of their own side (#763)", "[tactical]") {
    both("fix.combat.captured_carrier_fighters", [](const std::string& id, bool repaired) {
        Arena a(id);
        const int me = a.ships().u8(kMe, sf::owner);
        const int foe = a.ships().u8(kFoe, sf::owner);
        a.stack(kFighters, kMe, kFoe, 8);
        a.ships().w8(kMe, sf::owner, foe);  // taken
        int asked = -1;
        a.combat().hooks.missile_defence = [&](int, int owner, int) {
            asked = owner;
            return 0;
        };
        (void)a.combat().beam_aim(kFoe, 0, kBeam, 0, 1);
        CHECK(asked == (repaired ? me : foe));
    });
}

TEST_CASE("damage repairs: boarding fighters of a taken carrier still board for their side (#763)", "[tactical]") {
    both("fix.combat.captured_carrier_fighters", [](const std::string& id, bool repaired) {
        for (const bool taken : {false, true}) {
            CAPTURE(taken);
            Arena a(id);
            const int me = a.ships().u8(kMe, sf::owner);
            const int foe = a.ships().u8(kFoe, sf::owner);
            a.stack(kShuttles, kMe, kFoe, 8);
            a.ships().w8(kFoe, sf::marines, 1);
            if (taken) {
                a.ships().w8(kMe, sf::owner, foe);
            }
            Access::strike(a.battle(), 0, kFoe);
            CHECK(a.ships().u8(kFoe, sf::owner) == (repaired || !taken ? me : foe));
        }
    });
}

TEST_CASE("damage repairs: fighters on their way home do not load the bays of a taken carrier (#763)", "[tactical]") {
    both("fix.combat.captured_carrier_fighters", [](const std::string& id, bool repaired) {
        Arena a(id);
        a.weapon(kMe, 0, kFighters, 2);
        a.ships().w16(kMe, sf::weapon(0, sf::w_ammo), 0);
        a.stack(kFighters, kMe, kMe, 8);
        a.ships().w8(kMe, sf::owner, a.ships().u8(kFoe, sf::owner));
        a.combat().fighters_home(0);
        CHECK(a.ships().i16(kMe, sf::weapon(0, sf::w_ammo)) == (repaired ? 0 : 1));
    });
}

TEST_CASE("damage repairs: a device that was broken before the battle stays so (#749)", "[tactical]") {
    both("fix.combat.repaired_parts_work", [](const std::string& id, bool repaired) {
        Arena a(id);
        RecordTable& S = a.ships();
        // Devices 5, 8 and 29; 5 was broken in an earlier battle, so the set-up gave points to 8 and 29 only.
        a.device(kFoe, 5, 0, 7);
        a.device(kFoe, 8, 4, 0);
        a.device(kFoe, 29, 4, 1);
        S.w8(kFoe, sf::damaged_specials, 1 << 5);
        CombatRules rules = classic_rules<CombatRules>();
        rules.fixes = damage_fixes_from(std::vector<std::string>{id});
        Combat c(a.state().combat, rules);
        // A repair of anything else does not bring it back.
        c.parts_repaired(kFoe, c.weapon_points(kFoe));
        CHECK(c.has_special(kFoe, 5) == 0);
        // The device that loses its points is the one that breaks. 1.31 takes the one before it.
        for (int k = 0; k < 5000 && S.i16(kFoe, sf::special_hp) > 0; ++k) {
            (void)c.ship_damage(kFoe, 6, 0, 0, 0, 0, 0, 0);
            S.w16(kFoe, sf::structure_damage, 0);
            S.w16(kFoe, sf::drive_hp, 100);
            S.w16(kFoe, sf::special_hp + 2, 100);  // the other one holds
        }
        for (int k = 0; k < 5000 && (S.u8(kFoe, sf::damaged_specials + 1) & 1) == 0; ++k) {  // breaks below 0
            (void)c.ship_damage(kFoe, 6, 0, 0, 0, 0, 0, 0);
            S.w16(kFoe, sf::structure_damage, 0);
            S.w16(kFoe, sf::drive_hp, 100);
            S.w16(kFoe, sf::special_hp, 1);
            S.w16(kFoe, sf::special_hp + 2, 100);
        }
        CHECK((c.has_special(kFoe, 8) == 0) == repaired);
        CHECK(c.has_special(kFoe, 29) != 0);
        if (repaired) {
            S.w16(kFoe, sf::special_hp, 4);
            c.parts_repaired(kFoe, c.weapon_points(kFoe));
            CHECK(c.has_special(kFoe, 8) != 0);
            CHECK(c.has_special(kFoe, 5) == 0);
        }
    });
}

TEST_CASE("damage repairs: a bombardment uses every planet breaker, also with one shot each (#757)", "[tactical]") {
    both("opt.combat.one_shot_each", [](const std::string& id, bool) {
        Arena a(id);
        a.weapon(kMe, 0, kStrongest, 3);
        a.ships().w8(kFoe, sf::removed, 5);
        a.ships().w8(kOther, sf::removed, 5);
        Access::bombard(a.battle());
        CHECK(a.ships().u8(kMe, sf::weapon(0, sf::w_shots)) == 0);
    });
}

TEST_CASE("damage repairs: fighters strike alike from the left and the right (#764)", "[tactical]") {
    both("fix.combat.fighter_aim_point", [](const std::string& id, bool repaired) {
        Arena a(id);
        a.stack(kFighters, kMe, kFoe, 4);
        const int left = Access::steps_to_hit(a.battle(), 0, kFoe, -200, 4);
        const int right = Access::steps_to_hit(a.battle(), 0, kFoe, 200, 4);
        CAPTURE(left, right);
        CHECK((left == right) == repaired);
        CHECK(right < 100);
    });
}

TEST_CASE("damage repairs: defensive fire at the place where the ship is (#765)", "[tactical]") {
    long done[2] = {0, 0};
    both("fix.combat.defence_range_at_moment", [&](const std::string& id, bool repaired) {
        for (std::uint32_t seed = 1; seed <= 60; ++seed) {
            Arena a(id);
            a.state().combat.rng.set_seed(seed * 104729);
            a.weapon(kMe, 0, kBeam, 10);
            a.ships().w8(kMe, sf::defence_range, 1);
            a.put(kFoe, 70, 30);  // comes from far away and flies close past the armed ship
            a.speed(kFoe, 100);
            a.ships().w16(kFoe, sf::structure_max, 30000);
            a.state().current = kFoe;
            a.battle().fill_grid(kFoe);
            Access::move_ship(a.battle(), kFoe, 34, 30);
            CHECK(a.ships().u8(kFoe, sf::grid_x) == 34);
            done[repaired ? 1 : 0] += a.ships().i16(kFoe, sf::structure_damage);
        }
    });
    CAPTURE(done[0], done[1]);
    CHECK(done[1] > 2 * done[0]);
}

TEST_CASE("damage repairs: missiles that reach a flying ship meet it where it is (#1828)", "[tactical]") {
    std::vector<int> hit[2];
    both("fix.combat.defence_range_at_moment", [&](const std::string& id, bool repaired) {
        Arena a(id);
        RecordTable& S = a.ships();
        a.speed(kMe, 40);
        S.w8(kMe, sf::shield_type, 1);
        for (const int field : {sf::shield_max, sf::shield_hp, sf::shield_hp_max}) {
            S.w16(kMe, field, 5000);
        }
        for (int side = 0; side < 4; ++side) {
            S.w16(kMe, sf::shield_facing + 2 * side, 5000);
        }
        S.w16(kMe, sf::missile_defence, 0);
        S.w16(kMe, sf::structure_max, 30000);
        a.put(kFoe, 70, 60);
        a.stack(14, kFoe, kMe, 9);  // missiles close behind, twice as fast as the ship
        a.stacks().w16(0, mf::x, 30 * 20 - 100);
        a.stacks().w8(0, mf::speed, 80);
        a.state().current = kMe;
        a.battle().fill_grid(kMe);
        Access::move_ship(a.battle(), kMe, 55, 30);
        REQUIRE(S.u8(kMe, sf::grid_x) == 55);
        REQUIRE(a.stacks().u8(0, mf::state) != 1);  // they arrived in flight
        CAPTURE(int{S.i16(kMe, sf::armour)}, int{S.i16(kMe, sf::structure_damage)}, int{S.i16(kMe, sf::shield_hp)},
                int{a.stacks().u8(0, mf::state)}, int{a.stacks().i16(0, mf::x)}, int{a.stacks().i16(0, mf::count)},
                int{S.i16(kMe, sf::shield_facing)}, int{S.i16(kMe, sf::shield_facing + 2)},
                int{S.i16(kMe, sf::shield_facing + 4)}, int{S.i16(kMe, sf::shield_facing + 6)},
                a.battle().unsupported());
        for (int side = 0; side < 4; ++side) {
            if (S.i16(kMe, sf::shield_facing + 2 * side) < 5000) {
                hit[repaired ? 1 : 0].push_back(side);
            }
        }
    });
    REQUIRE_FALSE(hit[0].empty());
    REQUIRE_FALSE(hit[1].empty());
    CHECK(hit[0] != hit[1]);  // behind, not where it took off
}

TEST_CASE("damage repairs: the weapon that strikes all round stays quiet in flight (#1828)", "[tactical]") {
    constexpr int kAllRound = 0x0D;
    both("fix.combat.defence_range_at_moment", [&](const std::string& id, bool) {
        for (int behind = 40; behind <= 200; behind += 2) {
            CAPTURE(behind);
            Arena a(id);
            a.speed(kMe, 40);
            a.weapon(kMe, 0, kAllRound, 1);
            a.put(kFoe, 70, 60);
            a.stack(14, kFoe, kMe, 9);
            a.stacks().w16(0, mf::x, 30 * 20 - behind);
            a.stacks().w8(0, mf::speed, 80);
            a.state().current = kMe;
            a.battle().fill_grid(kMe);
            Access::move_ship(a.battle(), kMe, 55, 30);
            CHECK(a.ships().u8(kMe, sf::weapon(0, sf::w_shots)) == 1);
        }
    });
}

TEST_CASE("damage repairs: the speed of the animations does not change a battle (#744, #745, #748)", "[tactical]") {
    both("fix.combat.screen_independent_rules", [](const std::string& id, bool repaired) {
        int different = 0;
        for (std::uint32_t seed = 1; seed <= 12; ++seed) {
            std::vector<std::uint8_t> ends[2];
            std::uint32_t numbers[2] = {0, 0};
            for (const int fast : {0, 1}) {
                Arena a(id);
                TacticalState& s = a.state();
                s.super_fast = fast;
                s.combat.rng.set_seed(seed * 6101);
                s.auto_attacker = s.auto_defender = 1;
                for (int i = 1; i < s.combat.count; ++i) {
                    a.weapon(i, 0, kBeam, 6);
                    a.weapon(i, 1, 14, 2);
                    a.weapon(i, 2, 0x22, 1);  // turns its target
                    a.device(i, 0x21);        // jumps
                    a.ships().w16(i, sf::structure_max, 300);
                }
                (void)a.battle().play(12);
                REQUIRE(a.battle().unsupported().empty());
                const auto bytes = a.ships().bytes();
                ends[fast].assign(bytes.begin(), bytes.end());
                numbers[fast] = s.combat.rng.seed();
            }
            different += ends[0] != ends[1] || numbers[0] != numbers[1] ? 1 : 0;
        }
        CAPTURE(different);
        CHECK((different == 0) == repaired);
    });
}

TEST_CASE("tactical: area weapons work in the super-fast mode as well (#743)", "[tactical]") {
    Arena a("");
    a.state().fast_forward = 1;
    a.put(kFoe, 34, 30);
    a.weapon(kMe, 0, 0x2C, 10);
    Access::fire_ship(a.battle(), kMe, kFoe);
    CHECK(a.ships().i16(kFoe, sf::structure_damage) > 0);
}

TEST_CASE("damage repairs: fighters that come home fill every bay there is, in two slots too (#1990)", "[tactical]") {
    both("fix.combat.fighters_reload", [](const std::string& id, bool repaired) {
        // One bay and three bays of the same fighter, or three and three of which one slot lost two.
        for (const int second : {12, 4}) {
            CAPTURE(second);
            Arena a(id);
            RecordTable& S = a.ships();
            a.weapon(kMe, 0, kFighters, 1);
            a.weapon(kMe, 1, kFighters, 3);
            for (int slot = 0; slot < 2; ++slot) {
                S.w16(kMe, sf::weapon(slot, sf::w_ammo), 0);
            }
            for (const int home : {12, second}) {
                a.stack(kFighters, kMe, kMe, home);
                a.combat().fighters_home(0);
                a.stacks().w16(0, mf::weapon, 0);
            }
            if (!repaired) {
                CHECK(S.u8(kMe, sf::weapon(1, sf::w_count)) == 2);  // 1.31: the slot shrinks
                continue;
            }
            CHECK(hangar_load(a.state().combat, kMe, 0).aboard == 4);
            CHECK(hangar_load(a.state().combat, kMe, 1).aboard == 12);
            // Full slots take no more and keep their shots.
            S.w8(kMe, sf::weapon(1, sf::w_shots), 3);
            a.stack(kFighters, kMe, kMe, 4);
            a.combat().fighters_home(0);
            CHECK(hangar_load(a.state().combat, kMe, 1).aboard == 12);
            CHECK(S.u8(kMe, sf::weapon(1, sf::w_shots)) == 3);
        }
    });
}

TEST_CASE("damage repairs: the box after a raid names the device that broke (#1991)", "[tactical]") {
    both("fix.combat.repaired_parts_work", [](const std::string& id, bool repaired) {
        Arena a(id);
        RecordTable& S = a.ships();
        // Devices 5, 8 and 29; 5 was broken in an earlier battle, so the set-up gave points to 8 and 29 only.
        a.device(kFoe, 5, 0, 7);
        a.device(kFoe, 8, 1, 0);
        a.device(kFoe, 29, 1, 1);
        S.w8(kFoe, sf::damaged_specials, 1 << 5);
        CombatRules rules = classic_rules<CombatRules>();
        rules.fixes = damage_fixes_from(std::vector<std::string>{id});
        Combat c(a.state().combat, rules);
        std::vector<int> named;
        c.hooks.raid_report = [&named](const RaidReport& r) {
            for (const auto& device : r.specials) {
                if (device.hits > 0) {
                    named.push_back(device.id);
                }
            }
        };
        const auto marked = [&S](int device) {
            return (S.u8(kFoe, sf::damaged_specials + device / 8) >> (device % 8) & 1) != 0;
        };
        for (int k = 0; k < 2000 && named.empty(); ++k) {
            S.w16(kFoe, sf::structure_damage, 0);
            S.w16(kFoe, sf::drive_hp, 100);
            S.w8(kFoe, sf::marines, 20);
            (void)c.resolve_raid(kMe, kFoe, 5);
        }
        REQUIRE_FALSE(named.empty());
        for (const int device : named) {
            CHECK(marked(device));
            if (repaired) {
                CHECK(device != 5);
            }
        }
    });
}

namespace {
constexpr int kHeavyMissile = 0x11, kFourfold = 0x200;  // 30 points a missile, 120 with the modification
constexpr int kMostInRange = 273;                       // of them: 32,760 damage, one more passes 32,767

// Ship i carries `units` of one weapon and nothing else, 99 in a slot.
void carry(Arena& a, int i, int weapon, int units, int mods) {
    for (int slot = 0; slot < 8; ++slot) {
        const int here = std::min(units, 99);
        a.weapon(i, slot, here > 0 ? weapon : 0, here);
        a.ships().w16(i, sf::weapon(slot, sf::w_mods), mods);
        units -= here;
    }
    REQUIRE(units == 0);
}

// kMe against kFoe, two large ships in the open; the third one is gone.
void large_ships(Arena& a) {
    for (const int i : {kMe, kFoe}) {
        a.ships().w8(i, sf::hull_class, 5);
        a.ships().w16(i, sf::structure_max, 4500);
        a.ships().w16(i, sf::armour, 4500);
        a.ships().w16(i, sf::missile_defence, 0);
        carry(a, i, kHeavyMissile, 50, kFourfold);
    }
    a.ships().w8(kOther, sf::removed, 5);
    a.state().combat.ordnance.fill(100);
}

const std::string kStrongVolleys = "fix.combat.strong_volleys";
}  // namespace

TEST_CASE("damage repairs: the worth of a target grows with its volley and the shooter's (#2034)", "[tactical]") {
    both(kStrongVolleys, [](const std::string& id, bool repaired) {
        for (const int strong : {kMe, kFoe}) {
            CAPTURE(strong);
            Arena a(id);
            large_ships(a);
            const auto worth = [&](int units) {
                carry(a, strong, kHeavyMissile, units, kFourfold);
                return a.battle().target_value(kMe, kFoe, 0);
            };
            const int in_range = worth(kMostInRange);
            const int one_more = worth(kMostInRange + 1);
            const int twice = worth(2 * kMostInRange + 1);
            CAPTURE(in_range, one_more, twice);
            CHECK(in_range > 0);
            CHECK((one_more > in_range && one_more - in_range < in_range / 100) == repaired);  // 1.31: a jump
            CHECK((twice > in_range) == repaired);                                             // 1.31: next to nothing
        }
        // Both volleys: the product passes 32 bits as well.
        Arena a(id);
        large_ships(a);
        carry(a, kMe, kHeavyMissile, 420, kFourfold);
        carry(a, kFoe, kHeavyMissile, 420, kFourfold);
        const std::int64_t volley = 420 * 120;
        const std::int64_t whole = volley * volley * 3 / a.battle().total_hits(kFoe) + volley * 5;
        CHECK((a.battle().target_value(kMe, kFoe, 0) == whole) == repaired);
    });
}

TEST_CASE("damage repairs: a computer player gives up against a ship that destroys it at once (#2034)", "[tactical]") {
    both(kStrongVolleys, [](const std::string& id, bool repaired) {
        Arena a(id);
        large_ships(a);
        const int side = a.ships().u8(kFoe, sf::owner);
        a.state().combat.players.w8(side, pf::control, 3);
        a.state().ai_retreat = 1;
        carry(a, kFoe, kHeavyMissile, 5, kFourfold);
        carry(a, kMe, kHeavyMissile, kMostInRange, kFourfold);
        CHECK(a.battle().retreat_check(side) == 1);
        carry(a, kMe, kHeavyMissile, kMostInRange + 1, kFourfold);
        CHECK(a.battle().retreat_check(side) == (repaired ? 1 : 0));
    });
}

TEST_CASE("damage repairs: missiles on their way, the wanted distance and shots at missiles (#2034)", "[tactical]") {
    both(kStrongVolleys, [](const std::string& id, bool repaired) {
        Arena a(id);
        large_ships(a);
        // Three full stacks fly at a ship: it is as good as destroyed, as with two.
        for (int m = 0; m < 3; ++m) {
            a.stack(kHeavyMissile, kMe, kFoe, 99);
            a.stacks().w16(0, mf::mods, kFourfold);
            for (int field = 0; m > 0 && field < kCombatStackRecord; ++field) {
                a.stacks().w8(m, field, a.stacks().u8(0, field));
            }
            if (m > 0) {
                CHECK(Access::overkill(a.battle(), kFoe) == (m == 1 || repaired ? 1 : 0));
            }
        }
        for (int m = 0; m < 3; ++m) {
            a.stacks().w16(m, mf::weapon, 0);
        }
        // Shuttles have to come close, also when there are many. The side wants to fight close by, so they count twice.
        a.state().side_mode.fill(0);
        for (const int bays : {60, 84}) {
            carry(a, kMe, kShuttles, bays, 0);
            CHECK(a.battle().role(kMe, kFoe) == (bays == 60 || repaired ? 0 : 2));
        }
        // Six hundred strong beams see the missiles that come as well as three hundred do.
        a.ships().w16(kMe, sf::beam_attack, 500);
        a.stack(kHeavyMissile, kFoe, kMe, 50);
        for (const int beams : {300, 600}) {
            carry(a, kMe, 0x0B, beams, 0);
            CHECK((Access::stack_aimed_at(a.battle(), kMe) == 0) == (beams == 300 || repaired));
        }
    });
}

TEST_CASE("damage repairs: the strength of a side's missiles and its plan count in full (#2034)", "[tactical]") {
    both(kStrongVolleys, [](const std::string& id, bool repaired) {
        Arena a(id);
        large_ships(a);
        carry(a, kFoe, 0, 0, 0);
        const int side = a.ships().u8(kMe, sf::owner);
        const auto strength = [&](int slots) {
            for (int slot = 0; slot < 8; ++slot) {
                a.weapon(kMe, slot, slot < slots ? kHeavyMissile : 0, slot < slots ? 255 : 0);
            }
            return Access::stack_strength(a.battle(), side).first;
        };
        const int one = strength(1);
        CHECK(one > 0);
        CHECK(strength(4) == 4 * one);
        REQUIRE(8 * one > 32767);
        CHECK((strength(8) == 8 * one) == repaired);
        // The side fought from afar and has the stronger missiles by far: it stays with that.
        a.state().side_mode.fill(2);
        (void)strength(4);
        const int plan = a.battle().side_mode(side);
        CHECK(plan >= 2);
        const int slots = 32767 / one + 1;  // the first sum that is below zero in 1.31
        REQUIRE(strength(slots) != 0);
        CHECK((a.battle().side_mode(side) == plan) == repaired);
    });
}

TEST_CASE("damage repairs: up to 32,767 damage nothing changes with full volleys (#2034)", "[tactical]") {
    Arena before("");
    Arena after(kStrongVolleys);
    large_ships(before);
    large_ships(after);
    const auto all = [](Arena& a) {
        const int side = a.ships().u8(kFoe, sf::owner);
        a.state().combat.players.w8(side, pf::control, 3);
        a.state().ai_retreat = 1;
        std::vector<int> out;
        for (const int units : {1, 7, 60, 150, kMostInRange}) {
            for (const int strong : {kMe, kFoe}) {
                carry(a, strong, kHeavyMissile, units, kFourfold);
                for (const int with_range : {0, 1}) {
                    out.push_back(a.battle().target_value(kMe, kFoe, with_range));
                    out.push_back(a.battle().target_value(kFoe, kMe, with_range));
                }
                out.push_back(a.battle().role(kMe, kFoe));
                out.push_back(a.battle().retreat_check(side));
                out.push_back(a.battle().side_mode(side));
            }
        }
        return out;
    };
    CHECK(all(before) == all(after));
}

namespace {
const std::string kKeepTarget = "fix.combat.keep_target";

// kMe between two equal large ships of the other side; each of the three carries `units` missiles, 99 in a slot.
void two_large_enemies(Arena& a, int units) {
    large_ships(a);
    const RecordTable& S = a.ships();
    for (int field = 0; field < S.record_size(); ++field) {
        a.ships().w8(kOther, field, S.u8(kFoe, field));
    }
    a.put(kMe, 40, 30);
    a.put(kFoe, 46, 28);
    a.put(kOther, 46, 32);
    for (const int i : {kMe, kFoe, kOther}) {
        carry(a, i, kHeavyMissile, units, kFourfold);
    }
    a.state().side_mode.fill(3);
}
}  // namespace

TEST_CASE("damage repairs: a very strong ship stays with the target it has (#2299)", "[tactical]") {
    both(kKeepTarget, [](const std::string& id, bool repaired) {
        // Two enemies of nearly the same worth, first below the limit of 60,000, then above it.
        for (const int units : {60, 90}) {
            Arena a(id);
            two_large_enemies(a, units);
            carry(a, kOther, kHeavyMissile, units - 1, kFourfold);
            const bool strong = units == 90;
            CAPTURE(units);
            for (const int target : {kFoe, kOther}) {
                REQUIRE((a.battle().target_value(kMe, target, 1) > 60000) == strong);
                CHECK((a.battle().fire_target(kMe, target) == target) == (!strong || repaired));
            }
            CHECK(a.battle().fire_target(kMe, -1) == kFoe);  // without a target before: the one that is worth more
        }
    });
}

TEST_CASE("damage repairs: a target worth less than 60,000 is kept against one worth more (#2299)", "[tactical]") {
    both(kKeepTarget, [](const std::string& id, bool repaired) {
        Arena a(id);
        two_large_enemies(a, 90);
        carry(a, kOther, kHeavyMissile, 45, kFourfold);
        const int less = a.battle().target_value(kMe, kOther, 1), more = a.battle().target_value(kMe, kFoe, 1);
        CAPTURE(less, more);
        REQUIRE((6000 < less && less < 60000 && more > 60000 && more < 10 * less));
        CHECK(a.battle().fire_target(kMe, kOther) == (repaired ? kOther : kFoe));
        // An enemy that is worth more than ten times as much wins all the same.
        carry(a, kOther, kHeavyMissile, 1, kFourfold);
        REQUIRE(more > 10 * a.battle().target_value(kMe, kOther, 1));
        CHECK(a.battle().fire_target(kMe, kOther) == kFoe);
    });
}

TEST_CASE("damage repairs: the worth of a kept target never turns negative (#2299)", "[tactical]") {
    both(kKeepTarget, [](const std::string& id, bool repaired) {
        Arena a(id);
        two_large_enemies(a, 270);
        for (const int field : {sf::armour, sf::drive_hp, sf::computer_hp, sf::shield_hp}) {
            a.ships().w16(kFoe, field, 0);
        }
        for (int k = 0; k < 8; ++k) {
            a.ships().w16(kFoe, sf::weapon_hp + 2 * k, 0);
            a.ships().w16(kFoe, sf::special_hp + 2 * k, 0);
        }
        a.ships().w16(kFoe, sf::structure_damage, 4490);  // ten points left: ten times its worth passes 31 bits
        REQUIRE(a.battle().target_value(kMe, kFoe, 1) > 0x7FFFFFFF / 10);
        CHECK(a.battle().fire_target(kMe, kFoe) == (repaired ? kFoe : kOther));
    });
}

TEST_CASE("damage repairs: the target of a whole fleet counts five times in full (#2299)", "[tactical]") {
    both(kKeepTarget, [](const std::string& id, bool repaired) {
        Arena a(id);
        two_large_enemies(a, 90);
        carry(a, kOther, kHeavyMissile, 89, kFourfold);
        a.state().fleet_aim = kOther;
        CHECK(a.battle().fire_target(kMe, -1) == (repaired ? kOther : kFoe));
    });
}

TEST_CASE("damage repairs: in its turn a very strong ship fires every weapon at one enemy (#2299)", "[tactical]") {
    both(kKeepTarget, [](const std::string& id, bool repaired) {
        Arena a(id);
        two_large_enemies(a, 270);
        a.ships().w16(kMe, sf::moves_left, 0);
        a.state().current = kMe;
        a.battle().ai_ship_turn();
        REQUIRE(a.battle().unsupported().empty());
        std::set<int> targets;  // of the stacks its three weapons have launched
        for (int k = 0; k < kTacticalStacks; ++k) {
            if (a.stacks().i16(k, mf::weapon) > 0 && a.stacks().i16(k, mf::ship) == kMe) {
                targets.insert(a.stacks().i16(k, mf::target));
            }
        }
        CHECK(targets == (repaired ? std::set<int>{kFoe} : std::set<int>{kFoe, kOther}));
    });
}
