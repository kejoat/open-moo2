// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The planet slot of a tactical battle and the bombardment with Tactical Combat on (docs/re/combat.md 7a and 7h, issue
// #187) on small synthetic states. The parity with the original is in battles_played_test.cpp and
// tactical_setup_played_test.cpp (data-gated).
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <memory>
#include <utility>
#include <vector>

#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/sim/tactical_campaign.hpp"
#include "openmoo2/sim/turn.hpp"
#include "tactical_cases.inc"

namespace openmoo2::sim {

class TacticalTestAccess {
public:
    static void lose_defences(TacticalBattle& tb, int n) { tb.lose_defences(n); }
    static std::pair<int, int> planet_damage(TacticalBattle& tb, int dmg, int flags) {
        return tb.planet_damage(dmg, 0, flags);
    }
};

}  // namespace openmoo2::sim

using namespace openmoo2;
using namespace openmoo2::sim;

namespace {

constexpr int kColony = 0, kPlanet = 5, kStar = 2;
constexpr int kBuildings = 0x136;
constexpr int kMissileBase = 0x1A, kBeamBattery = 0x1B, kTorpedoBase = 0x2A, kFighterBase = 0x2F;
constexpr int kBomb = 21, kBio = 25, kBeam = 3, kMissile = 14;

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

    TacticalBattle battle() { return {state, rules().combat, rules().tactical, pictures, TacticalOptions{}}; }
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

BombRecord bombard(EconomyState& s, const std::vector<int>& fleet) {
    TacticalCampaign tc;
    tc.combat = &rules().combat;
    tc.tactical = &rules().tactical;
    tc.design = &rules().design;
    tc.setup = &rules().tactical_setup;
    tc.num_stars = 6;
    tc.num_players = 2;
    BombRecord rec{};
    rec[0] = 0;
    rec[1] = kColony;
    CHECK(tactical_bombardment(s, fleet, rec, tc, TacticalCampaignEnv{}).empty());
    return rec;
}

}  // namespace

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
