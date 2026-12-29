// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The planet slot of a tactical battle, the bombardment with Tactical Combat on (docs/re/combat.md 7a and 7h, issue
// #187) and the safety tests of the sphere weapons (docs/re/tactical-ai.md 3 and 14) on small synthetic states. The
// parity with the original is in battles_played_test.cpp and tactical_setup_played_test.cpp (data-gated).
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <format>
#include <memory>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/sim/rule_options.hpp"
#include "openmoo2/sim/tactical_campaign.hpp"
#include "openmoo2/sim/turn.hpp"
#include "tactical_cases.inc"
#include "tactical_test_access.hpp"

using namespace openmoo2;
using namespace openmoo2::sim;

namespace {

constexpr int kColony = 0, kPlanet = 5, kStar = 2;
constexpr int kBuildings = 0x136;
constexpr int kMissileBase = 0x1A, kBeamBattery = 0x1B, kTorpedoBase = 0x2A, kFighterBase = 0x2F;
constexpr int kBomb = 21, kBio = 25, kBeam = 3, kMissile = 14;

// The classic turn rules from data/rules, loaded once.
const TurnRules& rules() {
    static const TurnRules r = [] {
        const auto file = content::load_rule_set(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules",
                                                 content::kClassicRuleSet);
        REQUIRE(file.has_value());
        auto t = TurnRules::from_rule_file(*file);
        REQUIRE(t.has_value());
        return *t;
    }();
    return r;
}

// An invented battle at a colony with the given defence buildings; the planet slot has a beam and a missile weapon.
struct ColonyBattle {
    TacticalState state;
    EffectPictures pictures;
    TacticalOptions options;

    explicit ColonyBattle(const std::vector<int>& buildings) {
        const auto file = parse_tactical_state(tactical_cases::kBattles[0].state);
        REQUIRE(file.has_value());
        state = file->state;
        pictures = file->pictures;
        CombatState& c = state.combat;
        c.colony_slot = kColony;
        c.ships.w8(0, sf::owner, c.defender_player);
        c.ships.w8(0, sf::shield_type, 0);
        for (const int at : {sf::shield_facing, sf::shield_facing + 2, sf::structure_damage, sf::structure_max}) {
            c.ships.w16(0, at, 0);
        }
        for (int k = 0; k < 5; ++k) {
            c.ships.w8(0, sf::specials + k, 0);
        }
        for (int k = 0; k < 0x31; ++k) {
            c.colony_tab.w8(kColony, kBuildings + k, 0);
        }
        for (const int b : buildings) {
            c.colony_tab.w8(kColony, kBuildings + b, 1);
        }
        for (int k = 0; k < 8; ++k) {
            c.ships.w16(0, sf::weapon(k, sf::w_id), 0);
            c.ships.w8(0, sf::weapon(k, sf::w_count), 0);
        }
        c.ships.w16(0, sf::weapon(0, sf::w_id), kBeam);
        c.ships.w8(0, sf::weapon(0, sf::w_count), 4);
        c.ships.w16(0, sf::weapon(1, sf::w_id), kMissile);
        c.ships.w8(0, sf::weapon(1, sf::w_count), 6);
    }

    TacticalBattle battle() { return {state, rules().combat, rules().tactical, pictures, options}; }
    [[nodiscard]] int weapon(int k) const { return state.combat.ships.u16(0, sf::weapon(k, sf::w_id)); }
    [[nodiscard]] int building(int b) const { return state.combat.colony_tab.u8(kColony, kBuildings + b); }
};

// Empire 1 owns colony 0 on planet 5 at star 2; empire 0 has a warship with bombs or biological weapons there.
EconomyState world(int weapon) {
    EconomyState s;
    s.rng.set_seed(0x2468ACE1U);
    s.num_players = 2;
    for (int i = 0; i < kShipSlotCount; ++i) {
        s.ships.w8(i, 0x64, 5);
        s.ships.w16(i, 0x74, 0xFFFF);
    }
    for (int c = 0; c < kColonySlotCount; ++c) {
        s.colonies.w8(c, 0, 0xFF);
    }
    s.stars.w16(kStar, 0x4A, kPlanet);
    s.planets.w16(kPlanet, 0, kColony);
    s.planets.w8(kPlanet, 2, kStar);
    s.planets.w8(kPlanet, 5, 2);  // medium
    s.planets.w8(kPlanet, 0xB, 2);
    s.colonies.w8(kColony, 0, 1);
    s.colonies.w16(kColony, 2, kPlanet);
    s.colonies.w8(kColony, 0xA, 3);
    s.ships.w8(0, 0x10, 2);
    s.ships.w8(0, 0x13, 1);
    s.ships.w8(0, 0x16, 1);  // without an armour type the ship has no structure and cannot fire
    s.ships.w8(0, 0x60, 10);
    s.ships.w8(0, 0x63, 0);
    s.ships.w8(0, 0x64, 0);
    s.ships.w16(0, 0x65, kStar);
    s.ships.w16(0, 0x1C, weapon);
    s.ships.w8(0, 0x1E, 6);
    s.ships.w8(0, 0x1F, 6);
    s.ships.w8(0, 0x20, 0xF);
    s.ships.w8(0, 0x23, 10);
    s.num_ships = 1;
    s.num_colonies = 1;
    return s;
}

// Bombards the colony with the given ships and returns what was destroyed.
BombRecord bombard(EconomyState& s, const std::vector<int>& fleet, const TacticalOptions& options = {},
                   const CombatRules& combat = rules().combat, int colony = kColony) {
    TacticalCampaign tc;
    tc.options = options;
    tc.combat = &combat;
    tc.tactical = &rules().tactical;
    tc.design = &rules().design;
    tc.setup = &rules().tactical_setup;
    tc.num_stars = 6;
    tc.num_players = 2;
    BombRecord rec{};
    rec[0] = 0;
    set_bombed_colony(rec, colony);
    CHECK(tactical_bombardment(s, fleet, rec, tc, TacticalCampaignEnv{}).empty());
    return rec;
}

}  // namespace

TEST_CASE("tactical planet: ten loads of bombs are ten volleys, and fighters bomb once, with the repair (#835)",
          "[sim][tactical][fixes]") {
    CombatRules fixed = rules().combat;
    fixed.fix_bombing_loads = true;
    // Hits of 40 bombardments by one ship with six pieces of a weapon and `loads` loads.
    const auto hits = [](const CombatRules& combat, int weapon, int loads) {
        int sum = 0;
        for (std::uint32_t seed = 1; seed <= 40; ++seed) {
            EconomyState s = world(weapon);
            s.rng.set_seed(seed * 7919U);
            s.ships.w8(0, 0x23, loads);
            const BombRecord rec = bombard(s, {0}, {}, combat);
            sum += rec[3] | rec[4] << 8;
        }
        return sum;
    };
    int bomb = 0;
    for (int w = 1; w < kDesignWeapons && bomb == 0; ++w) {
        bomb = rules().combat.weapon(w).kind == 3 && (rules().combat.weapon(w).flags & 0x80) == 0 ? w : 0;
    }
    REQUIRE(bomb > 0);
    const int five = hits(rules().combat, bomb, 10);
    const int ten = hits(fixed, bomb, 10);
    CHECK(five > 0);
    CHECK(ten > five * 9 / 5);
    CHECK(ten < five * 11 / 5);
    CHECK(hits(fixed, bomb, 5) > five * 9 / 10);  // five loads are five volleys
    constexpr int kBomber = 0x1D;
    CHECK(hits(rules().combat, kBomber, 1) == 0);
    CHECK(hits(fixed, kBomber, 1) > 0);
    CHECK(hits(fixed, kBeam, 0) == hits(rules().combat, kBeam, 0));  // weapons without loads do not change
}

TEST_CASE("tactical planet: lost defences take their weapons with them", "[sim][tactical]") {
    SECTION("one of two") {
        ColonyBattle b({kMissileBase, kBeamBattery});
        TacticalBattle tb = b.battle();
        TacticalTestAccess::lose_defences(tb, 1);
        CHECK(b.building(kMissileBase) + b.building(kBeamBattery) == 1);
        CHECK(b.weapon(0) == (b.building(kBeamBattery) != 0 ? kBeam : 0));
        CHECK(b.weapon(1) == (b.building(kMissileBase) != 0 ? kMissile : 0));
    }
    SECTION("more than there are") {
        ColonyBattle b({kMissileBase, kBeamBattery, kTorpedoBase, kFighterBase});
        TacticalBattle tb = b.battle();
        TacticalTestAccess::lose_defences(tb, 9);
        CHECK(tb.colony_defences() == 0);
        CHECK(b.weapon(0) == 0);
        CHECK(b.weapon(1) == 0);
    }
    SECTION("none left: no draw") {
        ColonyBattle b({});
        const std::uint32_t seed = b.state.combat.rng.seed();
        TacticalBattle tb = b.battle();
        TacticalTestAccess::lose_defences(tb, 3);
        CHECK(b.state.combat.rng.seed() == seed);
        CHECK(b.weapon(0) == kBeam);
    }
}

TEST_CASE("tactical planet: bomb hits strike the colony during the battle", "[sim][tactical]") {
    ColonyBattle b({});
    b.state.effects = 1;
    const int shield = rules().tactical.planet_shield.at(1);
    b.state.combat.ships.w8(0, sf::shield_type, 0x17);
    b.state.combat.ships.w16(0, sf::shield_facing, shield);
    b.state.combat.ships.w16(0, sf::shield_facing + 2, shield);
    SECTION("the hits go out, the rest stays, a lost planetary shield falls") {
        TacticalBattle tb = b.battle();
        int called = 0;
        tb.on_colony_hits([&called](TacticalState&, BombRecord& rec) {
            ++called;
            CHECK(rec[1] == kColony);
            CHECK(rec[2] == 1);
            CHECK(rec[3] == 2);
            rec[0xE + 0x17] = 1;  // the shield building went down
            rec[0x45] = 2;        // both hits used
        });
        (void)TacticalTestAccess::planet_damage(tb, 250 + shield, 0);
        CHECK(called == 1);
        CHECK(b.state.combat.ships.i16(0, sf::structure_max) == 50);
        CHECK(b.state.combat.ships.u8(0, sf::shield_type) == 0);
        CHECK(b.state.combat.ships.i16(0, sf::shield_facing) == 0);
        CHECK(b.state.combat.ships.i16(0, sf::shield_facing + 2) == 0);
        CHECK(tb.unsupported().empty());
    }
    SECTION("with the effects off they are only counted") {
        b.state.effects = 0;
        TacticalBattle tb = b.battle();
        (void)TacticalTestAccess::planet_damage(tb, 250 + shield, 0);
        CHECK(b.state.combat.ships.i16(0, sf::structure_max) == 250);
        CHECK(b.state.bomb_flag == 1);
        CHECK(tb.unsupported().empty());
    }
    SECTION("nobody to apply them: the battle stops instead of losing the hits") {
        TacticalBattle tb = b.battle();
        (void)TacticalTestAccess::planet_damage(tb, 250 + shield, 0);
        CHECK_FALSE(tb.unsupported().empty());
    }
}

// The estimate of weapon 38 at a planet with the strongest shield is below zero (Q15). 1.31 makes a very large worth of
// it, so the ship fires; fix.combat.strong_volleys must not take the target away.
TEST_CASE("tactical planet: the strongest weapon fires at the strongest planetary shield (#2034)", "[sim][tactical]") {
    constexpr int kStrongest = 0x26, kShip = 1;
    for (const int units : {1, 2, 13}) {
        CAPTURE(units);
        std::vector<int> worth;
        for (const bool full : {false, true}) {
            CAPTURE(full);
            ColonyBattle b({kMissileBase, kBeamBattery});
            CombatRules combat = rules().combat;
            combat.fixes.strong_volleys = full;
            RecordTable& S = b.state.combat.ships;
            S.w8(0, sf::shield_type, 0x17);
            S.w8(0, sf::removed, 0);
            S.w8(0, sf::departed, 0);
            S.w16(0, sf::weapon(0, sf::w_id), 0xB);  // strong enough to make the worth very small or very large
            S.w8(0, sf::weapon(0, sf::w_count), 99);
            for (int i = 1; i < b.state.combat.count; ++i) {  // only this ship and the planet are left
                S.w8(i, sf::removed, i == kShip ? 0 : 5);
            }
            S.w8(kShip, sf::owner, b.state.combat.attacker_player);
            for (int k = 0; k < 8; ++k) {
                S.w16(kShip, sf::weapon(k, sf::w_id), k == 0 ? kStrongest : 0);
            }
            for (const auto& [field, value] :
                 {std::pair{sf::w_count, units}, {sf::w_shots, units}, {sf::w_arc, 15}, {sf::w_state, 1}}) {
                S.w8(kShip, sf::weapon(0, field), value);
            }
            S.w16(kShip, sf::weapon(0, sf::w_ammo), -1);
            S.w16(kShip, sf::weapon(0, sf::w_mods), 0);
            TacticalBattle tb(b.state, combat, rules().tactical, b.pictures, b.options);
            CHECK(tb.expected_slot_damage(kShip, 0, 0, 0, 1) < 0);
            worth.push_back(tb.target_value(kShip, 0, 1));
            CHECK(worth.back() > 0);
            CHECK(tb.fire_target(kShip, -1) == 0);
        }
        CHECK(worth.front() == worth.back());
    }
}

TEST_CASE("tactical bombardment: ten volleys give bomb or biological hits", "[sim][tactical]") {
    SECTION("bombs") {
        EconomyState s = world(kBomb);
        const BombRecord rec = bombard(s, {0});
        // 6 bombs, 10 volleys, 3..12 damage each: between 1 and 7 hits of 100
        CHECK(rec[2] == 1);
        CHECK(rec[3] >= 1);
        CHECK(rec[3] <= 7);
        CHECK(rec[5] == 0);
        CHECK(s.colonies.u8(kColony, 0xA) == 3);  // the caller applies the hits
        EconomyState again = world(kBomb);
        CHECK(bombard(again, {0}) == rec);
    }
    SECTION("biological weapons") {
        EconomyState s = world(kBio);
        const BombRecord rec = bombard(s, {0});
        CHECK(rec[2] == 0);
        CHECK(rec[5] == 1);
        CHECK(rec[6] >= 1);  // 60 shots of 10 per cent
    }
    // 200 ships with 4 x 99 pieces and ten loads: 5 volleys, about 39,600 hits (#1790).
    SECTION("more biological hits than 16 bits hold") {
        for (const bool remake : {false, true}) {
            CombatRules combat = rules().combat;
            combat.whole_numbers = remake;
            EconomyState s = world(kBio);
            std::vector<int> fleet;
            for (int i = 0; i < 200; ++i) {
                for (int k = 0; k < kShipRecord; ++k) {
                    s.ships.w8(i, k, s.ships.u8(0, k));
                }
                for (int slot = 0; slot < 4; ++slot) {
                    for (int k = 0; k < 8; ++k) {
                        s.ships.w8(i, 0x1C + 8 * slot + k, s.ships.u8(0, 0x1C + k));
                    }
                    s.ships.w8(i, 0x1E + 8 * slot, 99);
                    s.ships.w8(i, 0x1F + 8 * slot, 99);
                }
                fleet.push_back(i);
            }
            s.num_ships = 200;
            const BombRecord rec = bombard(s, fleet, {}, combat);
            const int hits = static_cast<std::int16_t>(rec[6] | rec[7] << 8);
            INFO("remake " << remake << ", hits " << hits);
            CHECK((hits == 0x7FFF) == remake);
            CHECK((hits < 0) == !remake);
        }
    }
    SECTION("defences still standing fall, also when the hits are only an estimate") {
        EconomyState s = world(kBomb);
        s.colonies.w8(kColony, kBuildings + kBeamBattery, 1);
        (void)bombard(s, {0});
        CHECK(s.colonies.u8(kColony, kBuildings + kBeamBattery) == 0);
    }
    SECTION("nobody in orbit") {
        EconomyState s = world(kBomb);
        const std::uint32_t seed = s.rng.seed();
        CHECK(bombard(s, {})[2] == 0);
        CHECK(s.rng.seed() == seed);
    }
}

// 0x42781 runs with the effects off, so every weapon hits at once and in every direction. The switches for battles must
// not change that: a stack that only flew the steps of its launch never reached a large planet (#987).
TEST_CASE("tactical bombardment: the switches for battles let every weapon hit (#987)", "[sim][tactical]") {
    // Missiles, torpedoes, fighters, beams, bombs of both kinds and the special weapon that reaches a planet.
    constexpr std::array<int, 17> kWeapons{14, 15, 16, 17, 18, 19, 20, 28, 29, 30, 31, kBeam, kBomb, kBio, 38, 6, 4};
    using Ids = std::vector<std::string>;
    const auto hits = [](int weapon, int size, int hull, int arc, const Ids& on) {
        EconomyState s = world(weapon);
        s.planets.w8(kPlanet, 5, size);
        s.ships.w8(0, 0x10, hull);
        s.ships.w8(0, 0x20, arc);
        const BombRecord rec = bombard(s, {0}, tactical_options_from(on));
        return std::tuple{rec[3] | rec[4] << 8, rec[6] | rec[7] << 8, s.rng.seed()};
    };
    Ids every;  // all switches for battles
    for (const RuleOptionDef& option : rule_option_registry()) {
        const std::string id{option.id};
        if (id.starts_with("fix.combat.") || id.starts_with("opt.combat.")) {
            every.push_back(id);
        }
    }
    REQUIRE(every.size() > 10);
    for (const Ids& on : {Ids{"fix.combat.screen_independent_rules"}, every}) {
        CAPTURE(on.size());
        int struck = 0;
        std::string wrong;
        for (const int weapon : kWeapons) {
            for (int size = 0; size < 5; ++size) {
                for (int hull = 0; hull < 6; ++hull) {
                    const auto plain = hits(weapon, size, hull, 0xF, {});
                    const auto with = hits(weapon, size, hull, 0xF, on);
                    struck += std::get<0>(plain) > 0 ? 1 : 0;
                    if (plain != with) {
                        wrong += std::format("weapon {}, planet size {}, hull class {}: {} hits instead of {}\n",
                                             weapon, size, hull, std::get<0>(with), std::get<0>(plain));
                    }
                }
            }
        }
        for (const int arc : {1, 2, 4, 8}) {
            const auto plain = hits(kBeam, 2, 3, arc, {});
            const auto with = hits(kBeam, 2, 3, arc, on);
            CHECK(plain == hits(kBeam, 2, 3, 0xF, {}));  // the direction does not count
            if (plain != with) {
                wrong += std::format("beam with arc {}: {} hits instead of {}\n", arc, std::get<0>(with),
                                     std::get<0>(plain));
            }
        }
        CHECK(struck > 0);
        CHECK(wrong == "");
        // Weapon 40 loses strength on its way. 1.31 forgets to say that it has flown none, so it does nothing here; the
        // switch repairs that (D33), and it is as strong at every planet.
        for (int size = 0; size < 5; ++size) {
            for (int hull = 0; hull < 6; ++hull) {
                CAPTURE(size, hull);
                CHECK(std::get<0>(hits(40, size, hull, 0xF, {})) == 0);
                CHECK(std::get<0>(hits(40, size, hull, 0xF, on)) == std::get<0>(hits(40, 0, 5, 0xF, on)));
            }
        }
        CHECK(std::get<0>(hits(40, 0, 5, 0xF, on)) > 0);
    }
}

// Three ships of the invented battle: ship 1 with the sphere weapon, 2 its friend, 3 an enemy, far apart; no stacks.
struct SphereBattle : ColonyBattle {
    SphereBattle() : ColonyBattle({}) {
        RecordTable& S = state.combat.ships;
        state.combat.count = 4;
        const int own = state.combat.attacker_player;
        const int foe = state.combat.defender_player;
        place(1, own, 10, 10);
        place(2, own, 10, 60);
        place(3, foe, 60, 10);
        for (int k = 0; k < 8; ++k) {
            S.w16(1, sf::weapon(k, sf::w_id), 0);
        }
        for (int k = 0; k < kTacticalStacks; ++k) {
            state.combat.stacks.w16(k, mf::weapon, 0);
        }
    }
    void place(int i, int owner, int x, int y) {
        RecordTable& S = state.combat.ships;
        S.w8(i, sf::owner, owner);
        S.w8(i, sf::hull_class, 1);
        S.w8(i, sf::removed, 0);
        S.w8(i, sf::stasis_by, 0xFF);
        S.w16(i, sf::shield_hp, 0);
        S.w8(i, sf::grid_x, x);
        S.w8(i, sf::grid_y, y);
    }
    void stack(int k, int weapon, int owner, int target, int count, int x, int y) {
        RecordTable& K = state.combat.stacks;
        K.w16(k, mf::weapon, weapon);
        K.w16(k, mf::owner, owner);
        K.w16(k, mf::ship, 3);
        K.w16(k, mf::target, target);
        K.w8(k, mf::target_is_stack, 0);
        K.w16(k, mf::count, count);
        K.w16(k, mf::x, x);
        K.w16(k, mf::y, y);
    }
};

TEST_CASE("tactical battle: a sphere weapon is fired only when it hurts the enemy at least as much", "[sim]") {
    SphereBattle b;
    const int own = b.state.combat.attacker_player;
    const int foe = b.state.combat.defender_player;
    const auto safe = [&b] {
        auto tb = b.battle();
        return TacticalTestAccess::sphere_safe(tb, 1);
    };
    CHECK(safe());  // nobody near: nothing to lose
    b.place(2, own, 12, 10);
    CHECK_FALSE(safe());
    b.place(3, foe, 8, 10);
    CHECK(safe());  // an enemy next to it weighs 15, a friend 10
    b.state.combat.ships.w8(3, sf::stasis_by, 2);
    CHECK_FALSE(safe());  // a held ship does not count
    b.state.combat.ships.w8(3, sf::stasis_by, 0xFF);
    b.place(3, foe, 60, 10);
    b.stack(0, kMissile, foe, 1, 19, 200, 200);
    CHECK_FALSE(safe());  // 19 missiles against a friend twice within range 1 (20)
    b.stack(0, kMissile, foe, 1, 20, 200, 200);
    CHECK(safe());
    b.stack(0, kMissile, foe, 1, 20, 1200, 200);
    CHECK_FALSE(safe());  // too far away
}

TEST_CASE("tactical battle: the computer keeps the sphere weapon while missiles come at the ship", "[sim]") {
    SphereBattle b;
    const int own = b.state.combat.attacker_player;
    const int foe = b.state.combat.defender_player;
    const auto incoming = [&b] {
        auto tb = b.battle();
        return TacticalTestAccess::stacks_incoming(tb, 1);
    };
    CHECK_FALSE(incoming());
    b.stack(3, kMissile, foe, 2, 10, 800, 200);
    CHECK_FALSE(incoming());  // at another ship
    b.stack(3, kMissile, foe, 1, 10, 800, 200);
    CHECK(incoming());
    b.stack(3, kMissile, own, 1, 10, 800, 200);
    CHECK_FALSE(incoming());  // an own stack
}

TEST_CASE("tactical battle: the sphere weapon defends a ship only where it stands", "[sim]") {
    SphereBattle b;
    const int foe = b.state.combat.defender_player;
    RecordTable& S = b.state.combat.ships;
    b.state.effects = 0;
    S.w16(1, sf::weapon(0, sf::w_id), 13);
    S.w8(1, sf::weapon(0, sf::w_count), 8);
    S.w8(1, sf::weapon(0, sf::w_shots), 8);
    S.w8(1, sf::weapon(0, sf::w_arc), 0xF);
    S.w16(1, sf::weapon(0, sf::w_ammo), -1);
    S.w8(1, sf::weapon(0, sf::w_state), 1);
    b.stack(0, kMissile, foe, 1, 40, 210, 200);
    auto away = b;
    {
        auto tb = away.battle();
        TacticalTestAccess::point_defence(tb, 1, 20, 0);
        CHECK(tb.unsupported().empty());
        CHECK(away.state.combat.ships.u8(1, sf::weapon(0, sf::w_shots)) == 8);
    }
    auto tb = b.battle();
    TacticalTestAccess::point_defence(tb, 1, 0, 0);
    CHECK(tb.unsupported().empty());
    CHECK(S.u8(1, sf::weapon(0, sf::w_shots)) == 0);
}

// Q17: the beam animation takes the units hit off a stack; without it (effects off) the original's beams kill nobody.
TEST_CASE("tactical battle: beams kill units of a stack only with the effects on", "[sim]") {
    constexpr int kDefenceBeam = 4;  // modifier bit of a defence mount
    const auto units_left = [](int effects, int units, bool fix) {
        SphereBattle b;
        RecordTable& S = b.state.combat.ships;
        b.options.screen_independent_rules = fix;
        b.state.effects = effects;
        b.state.fast_forward = 0;
        S.w16(1, sf::beam_attack, 500);  // every shot hits
        for (int k = 0; k < 2; ++k) {
            S.w16(1, sf::weapon(k, sf::w_id), kBeam);
            S.w16(1, sf::weapon(k, sf::w_mods), kDefenceBeam);
            S.w8(1, sf::weapon(k, sf::w_count), 3);
            S.w8(1, sf::weapon(k, sf::w_shots), 3);
            S.w8(1, sf::weapon(k, sf::w_arc), 0xF);
            S.w16(1, sf::weapon(k, sf::w_ammo), -1);
            S.w8(1, sf::weapon(k, sf::w_state), 1);
        }
        b.stack(0, kMissile, b.state.combat.defender_player, 1, units, 210, 200);
        auto tb = b.battle();
        TacticalTestAccess::point_defence(tb, 1, 0, 0);
        CHECK(tb.unsupported().empty());
        return b.state.combat.stacks.i16(0, mf::count);
    };
    CHECK(units_left(0, 100, false) == 100);
    const int left = units_left(1, 100, false);
    CHECK(left < 100);
    CHECK(left > 0);
    CHECK(units_left(0, 100, true) == left);
    CHECK(units_left(1, 1, false) == 0);
}

// When a volley or a blast moves the view, the whole screen is made again, also with the rules that do not depend on
// the screen: without that word the pictures would keep the ships of the old view.
TEST_CASE("tactical battle: a moved view tells that the screen is made again (#252)", "[sim][tactical]") {
    for (const bool fix : {false, true}) {
        for (const int fast : {0, 1}) {
            CAPTURE(fix, fast);
            SphereBattle b;
            b.options.screen_independent_rules = fix;
            b.state.effects = 1;
            b.state.fast_forward = fast;
            auto tb = b.battle();
            std::vector<TacticalEvent::Kind> told;
            tb.on_event([&](const TacticalEvent& e, const TacticalState&) { told.push_back(e.kind); });
            TacticalTestAccess::snap_view(tb, 60, 10);
            const std::vector<TacticalEvent::Kind> made{TacticalEvent::Kind::panel};
            CHECK(told == (fast == 0 ? made : std::vector<TacticalEvent::Kind>{}));
        }
    }
}

// The bombs' pictures come after the slot's shots, their damage done; nothing of the battle depends on them.
TEST_CASE("tactical planet: dropped bombs are told with their damage (#252)", "[sim][tactical]") {
    for (const int weapon : {kBomb, kBio, kBeam}) {
        CAPTURE(weapon);
        std::vector<TacticalState> ends;
        for (const bool watched : {false, true}) {
            ColonyBattle b({});
            b.state.effects = 1;
            CombatState& c = b.state.combat;
            RecordTable& S = c.ships;
            c.colony_tab.w8(kColony, 0xA, 5);
            S.w8(1, sf::owner, c.attacker_player);
            for (int k = 0; k < 8; ++k) {
                S.w16(1, sf::weapon(k, sf::w_id), 0);
            }
            S.w16(1, sf::weapon(0, sf::w_id), weapon);
            S.w8(1, sf::weapon(0, sf::w_count), 3);
            S.w8(1, sf::weapon(0, sf::w_state), 1);
            S.w8(1, sf::weapon(0, sf::w_shots), 3);
            S.w16(1, sf::weapon(0, sf::w_ammo), 5);
            S.w8(1, sf::weapon(0, sf::w_arc), 0xF);
            S.w8(1, sf::weapon(0, sf::w_fired), 1);
            S.w8(1, sf::grid_x, S.u8(0, sf::grid_x) + 1);
            S.w8(1, sf::grid_y, S.u8(0, sf::grid_y));
            b.state.current = 1;
            TacticalBattle tb = b.battle();
            tb.on_colony_hits([](TacticalState&, BombRecord&) {});
            std::vector<TacticalEvent> told;
            if (watched) {
                tb.on_event([&](const TacticalEvent& e, const TacticalState&) {
                    if (e.kind == TacticalEvent::Kind::bombs) {
                        told.push_back(e);
                    }
                });
            }
            (void)TacticalTestAccess::fire_ship(tb, 1, 0);
            if (watched) {
                REQUIRE(told.size() == (weapon == kBeam ? 0U : 1U));
                if (!told.empty()) {
                    CHECK(told[0].ship == 1);
                    CHECK(told[0].target == 0);
                    CHECK(told[0].weapon == weapon);
                    CHECK((told[0].damage > 0 || weapon == kBio));  // a biological load may kill nobody
                    CHECK(told[0].roll == (weapon == kBio ? 1 : 0));
                    CHECK_FALSE(told[0].at_stack);
                }
            }
            ends.push_back(b.state);
        }
        CHECK(compare_tactical_states(ends[0], ends[1]).empty());
    }
}

TEST_CASE("tactical planet: a bombardment ship by ship of a colony above 255 hits that one (#1382)",
          "[sim][tactical]") {
    constexpr int kFar = 300;
    EconomyState near = world(kBomb);
    EconomyState away = world(kBomb);
    away.colonies = RecordTable(near.colonies.record_size(), 400);
    for (int k = 0; k < near.colonies.record_size(); ++k) {
        away.colonies.w8(kFar, k, near.colonies.u8(kColony, k));
    }
    for (int c = 0; c < away.colonies.count(); ++c) {
        if (c != kFar) {
            away.colonies.w8(c, 0, 0xFF);
        }
    }
    away.planets.w16(kPlanet, 0, kFar);
    away.num_colonies = kFar + 1;
    const BombRecord a = bombard(near, {0});
    const BombRecord b = bombard(away, {0}, {}, rules().combat, kFar);
    CHECK((a[3] | a[4] << 8) > 0);
    CHECK(std::equal(a.begin() + 2, a.begin() + kOldBombRecord, b.begin() + 2));
    CHECK(bombed_colony(b) == kFar);
    CHECK(near.rng.seed() == away.rng.seed());
}
