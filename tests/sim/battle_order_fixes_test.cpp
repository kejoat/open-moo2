// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Two rules of battles the owner chose for the Remake (#730, #737; docs/re/original-bugs.md M65, M72): ship initiative
// that counts the whole beam attack, and weapons that can be switched off against missiles as well. Every test shows
// the original's rule without the switch and the new one with it.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <memory>
#include <string>
#include <tuple>
#include <vector>

#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/sim/rule_fixes.hpp"
#include "openmoo2/sim/tactical.hpp"
#include "openmoo2/sim/tactical_moves.hpp"
#include "tactical_cases.inc"
#include "tactical_test_access.hpp"

using namespace openmoo2;
using namespace openmoo2::sim;
using Order = TacticalOrder::Kind;
using Access = TacticalTestAccess;

namespace {

constexpr int kMe = 1, kFoe = 2, kOther = 3;
constexpr int kBeam = 3, kArea = 0x0D, kMissile = 14, kDefenceMount = 4;
const char* const kOff = "fix.combat.point_defence_off";
const char* const kFraction = "fix.combat.initiative_fraction";

template <class T>
T classic_rules() {
    const auto file =
        content::load_rule_set(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules", content::kClassicRuleSet);
    REQUIRE(file.has_value());
    const auto rules = T::from_rule_file(*file);
    REQUIRE(rules.has_value());
    return *rules;
}

// Three sturdy ships; kMe is played by a person. `id` is the switch in use, empty: the original's rules.
class Field {
public:
    explicit Field(const std::string& id) : combat_(classic_rules<CombatRules>()) {
        static const auto tactical = classic_rules<TacticalRules>();
        auto parsed = parse_tactical_state(tactical_cases::kBattles[0].state);
        REQUIRE(parsed.has_value());
        file_ = std::move(*parsed);
        TacticalState& s = file_.state;
        REQUIRE(s.combat.count == 4);
        s.initiative = s.fast_forward = s.super_fast = s.impact_test = s.ai_retreat = 0;
        s.effects = 1;
        for (int i = 1; i < s.combat.count; ++i) {
            for (int k = 0; k < 8; ++k) {
                weapon(i, k, 0, 0);
            }
            for (int k = 0; k < 5; ++k) {
                ships().w8(i, sf::specials + k, 0);
            }
            for (const int field : {sf::removed, sf::departed, sf::retreating, sf::flag_48, sf::cloak_state}) {
                ships().w8(i, field, 0);
            }
            for (const int field : {sf::stasis_by, sf::black_hole_by, sf::tractor_target}) {
                ships().w8(i, field, 0xFF);
            }
            ships().w16(i, sf::leader, -1);
            ships().w16(i, sf::structure_max, 20000);
            ships().w16(i, sf::structure_damage, 0);
            ships().w16(i, sf::shield_hp, 0);
        }
        for (int m = 0; m < kTacticalStacks; ++m) {
            stacks().w16(m, mf::weapon, 0);
        }
        const std::vector<std::string> on{id};
        apply_rule_fixes(combat_, on);
        battle_ = std::make_unique<TacticalBattle>(s, combat_, tactical, file_.pictures, tactical_options_from(on));
        put(kMe, 30, 30);
        put(kFoe, 60, 30);
        put(kOther, 5, 60);
    }
    TacticalBattle& battle() { return *battle_; }
    TacticalState& state() { return file_.state; }
    RecordTable& ships() { return file_.state.combat.ships; }
    RecordTable& stacks() { return file_.state.combat.stacks; }
    void put(int i, int x, int y) {
        ships().w8(i, sf::grid_x, x);
        ships().w8(i, sf::grid_y, y);
    }
    void weapon(int i, int slot, int id, int units, int mods = 0) {
        RecordTable& S = ships();
        S.w16(i, sf::weapon(slot, sf::w_id), id);
        S.w16(i, sf::weapon(slot, sf::w_mods), mods);
        S.w16(i, sf::weapon(slot, sf::w_ammo), 20);
        S.w8(i, sf::weapon(slot, sf::w_arc), 15);
        S.w8(i, sf::weapon(slot, sf::w_state), 1);
        S.w8(i, sf::weapon(slot, sf::w_fired), 0);
        S.w8(i, sf::weapon(slot, sf::w_count), units);
        S.w8(i, sf::weapon(slot, sf::w_shots), units);
        S.w16(i, sf::weapon_unit_hp + 2 * slot, 10);
        S.w16(i, sf::weapon_hp + 2 * slot, 10 * units);
    }
    int state_of(int slot) { return ships().i8(kMe, sf::weapon(slot, sf::w_state)); }
    int shots(int slot) { return ships().u8(kMe, sf::weapon(slot, sf::w_shots)); }
    // Ten missiles arrive at kMe; the shots its slots have left tell who fired.
    void missiles_arrive() {
        RecordTable& K = stacks();
        K.w16(0, mf::weapon, kMissile);
        K.w16(0, mf::owner, ships().u8(kFoe, sf::owner));
        K.w16(0, mf::ship, kFoe);
        K.w16(0, mf::target, kMe);
        K.w8(0, mf::target_is_stack, 0);
        K.w16(0, mf::x, ships().u8(kMe, sf::grid_x) * 20 + 40);
        K.w16(0, mf::y, ships().u8(kMe, sf::grid_y) * 20 + 30);
        K.w16(0, mf::count, 10);
        K.w16(0, mf::partial, 0);
        K.w16(0, mf::mods, 0);
        K.w16(0, mf::flight, 200);
        K.w8(0, mf::speed, 12);
        K.w8(0, mf::shots, 0);
        K.w8(0, mf::state, 1);
        Access::point_defence(battle(), kMe, 0, 0);
    }
    // A person gives the orders of kMe's side; goes on until a ship of it waits.
    void wait() {
        TacticalState& s = state();
        s.combat.players.w8(ships().u8(kMe, sf::owner), pf::control, 0x64);
        s.auto_attacker = s.auto_defender = 0;
        for (int k = 0; k < 400; ++k) {
            REQUIRE(battle_->unsupported().empty());
            if (battle_->step() == TacticalBattle::Step::waiting) {
                if (s.current == kMe) {
                    return;
                }
                REQUIRE(give_order(*battle_, {Order::done}) == TacticalRefusal::none);
            }
        }
        FAIL("the ship never waits");
    }

private:
    TacticalFile file_;
    CombatRules combat_;
    std::unique_ptr<TacticalBattle> battle_;
};

}  // namespace

TEST_CASE("battle order: ship initiative counts the whole beam attack (#730)", "[tactical]") {
    // Values of the original read in its own code (0x42e66, routine oracle, 2026-12-25).
    struct Case {
        int speed, attack, original;
    };
    for (const Case& c : {Case{10, 50, 15}, Case{10, 59, 15}, Case{10, 60, 16}, Case{9, 69, 15}, Case{11, 49, 15},
                          Case{0, -9, 0}, Case{0, -10, -1}, Case{0, -60, -6}}) {
        for (const bool fixed : {false, true}) {
            CAPTURE(c.speed, c.attack, fixed);
            Field f(fixed ? kFraction : "");
            f.ships().w16(kMe, sf::speed, c.speed);
            f.ships().w16(kMe, sf::beam_attack, c.attack);
            CHECK(f.battle().combat().initiative(kMe) == (fixed ? 10 * c.speed + c.attack : c.original));
        }
    }
}

TEST_CASE("battle order: the better attack acts first, equal ships as in the original (#730)", "[tactical]") {
    const auto order_of = [](const std::string& id, int first, int second, int third, bool both_sides) {
        Field f(id);
        f.state().initiative = both_sides ? 1 : 0;
        const std::vector<int> attack{first, second, third};
        for (int i = kMe; i <= kOther; ++i) {
            f.weapon(i, 0, kBeam, 1);
            f.ships().w8(i, sf::base_speed, 10);
            f.ships().w8(i, sf::drive, 2);
            f.ships().w16(i, sf::drive_max, 20);
            f.ships().w16(i, sf::drive_hp, 20);
        }
        for (int p = 0; p < f.state().combat.players.count(); ++p) {
            f.state().combat.players.w8(p, pf::fast_ships, 0);
        }
        Access::round_begins(f.battle());  // works the values out; then those of this test
        for (int i = kMe; i <= kOther; ++i) {
            f.ships().w16(i, sf::speed, 10);
            f.ships().w16(i, sf::beam_attack, attack[static_cast<std::size_t>(i - kMe)]);
        }
        (void)Access::side_begins(f.battle());
        std::vector<int> out;
        for (const int ship : f.state().turn_list) {
            if (ship == -10) {
                break;
            }
            if (ship > 0) {
                out.push_back(ship);
            }
        }
        return out;
    };
    CHECK(order_of("", 50, 55, 59, true) == order_of("", 50, 50, 50, true));  // 1.31 sees no difference
    CHECK(order_of(kFraction, 50, 55, 59, true) == std::vector<int>{kOther, kFoe, kMe});
    CHECK(order_of(kFraction, 59, 50, 55, true) == std::vector<int>{kMe, kOther, kFoe});
    CHECK(order_of(kFraction, 50, 50, 50, true) == order_of("", 50, 50, 50, true));    // equal: unchanged
    CHECK(order_of(kFraction, 50, 55, 59, false) == order_of("", 50, 55, 59, false));  // no ship initiative: no sort
}
